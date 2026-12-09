/*
 * The console: the display and the keyboard, as NCONS terminals.  Each
 * terminal is a page of the display adapter's text memory, with a VT102
 * emulator drawing on it (../i286at/vt.c).  Alt-F1 to Alt-F4 choose
 * which one is shown and gets the keystrokes (../i286at/kbd.c).  Minor
 * 0 is /dev/console.  Minors 1 to 3 are /dev/ttyv1 to /dev/ttyv3, just
 * as the PDP-11's console driver also drives its extra DL-11s.  The
 * adapter is an EGA or a VGA, colour or monochrome, which the BIOS left
 * in its 80 by 25 text mode.
 *
 * Most of an EGA's registers can only be written: reading one gives
 * nonsense.  So the start code asks the BIOS which adapter there is
 * (mch_start.s), and only a VGA's registers are read back.  The CRT
 * controller's start address and cursor location can be read on both.
 *
 * The kernel prints on the first screen and on the first serial port
 * (../i286at/com.c), without interrupts, so that a message gets out
 * whatever state the kernel is in.  A machine with no screen is used
 * through a serial port.  Making /dev/console that port's device node
 * makes the port the console.  The tests do this.
 *
 * A screen draws what is written to it at once, without interrupts.
 * cnstart empties the output queue into the emulator at the priority
 * level it was called at, which is the writing process's own level.
 * So nothing else waits while the screen is drawn.
 */
#include "param.h"
#include "conf.h"
#include "user.h"
#include "proc.h"
#include "ioctl.h"
#include "tty.h"
#include "systm.h"
#include "kernel.h"
#include "../i286at/vt.h"
#include "com.h"

#define	NCONS		4
#define	PAGE		2048	/* cells from one screen to the next.
				   The memory has room for eight */

#define	MONO_CRTC	0x3B4	/* the CRT controller with a monochrome
				   monitor; memory at B0000 */
#define	COLOR_CRTC	0x3D4	/* with a colour one; memory at B8000 */

/* The CRT controller's registers. */
#define	CRTC_START	0x0C	/* the first cell shown, high byte first */
#define	CRTC_CURSOR	0x0E	/* the cursor's cell, high byte first */
#define	CRTC_MODE	0x17	/* the mode control register ... */
#define	SYNC_ON		0x80	/*   and the bit that sends the sync */
#define	CRTC_STATUS	6	/* input status 1, from the CRT controller's
				   port.  Reading it readies ATTR for an
				   index */

/* The VGA's sequencer, and its clocking mode register. */
#define	SEQ		0x3C4
#define	SEQ_CLOCK	0x01
#define	PICTURE_OFF	0x20

/* The attribute controller's index register.  With the PALETTE_ON bit
   clear, the screen shows only the border colour, which is black. */
#define	ATTR		0x3C0
#define	PALETTE_ON	0x20

/* The bell: channel 2 of the timer drives the speaker. */
#define	TIMER2		0x42
#define	TIMER_MODE	0x43
#define	TIMER_RATE	1193182L
#define	TIMER_SQWAVE2	0xB6	/* channel 2, both bytes, mode 3 */
#define	SPEAKER		0x61	/* the speaker's gate and enable bits */
#define	BELL_HZ		800

struct	tty cons[NCONS];
static	struct vt vt[NCONS];
int	ncons;			/* NCONS, or 0 if there is no display.
				   pstat reads it */
static	int shown;		/* the screen being displayed */
static	int crtc;		/* the CRT controller's index register */
static	char ringing;
static	int offafter;		/* seconds without a key before the display
				   goes off, 0 for never: machdep.screen_off */
static	int idle;		/* seconds since the last key */
static	char isoff;		/* the display is off */
static	char ticking;		/* cnidle is due to run */
int	cnstart(), ttrstrt();
extern	char *panicstr;
extern	u_short crtcport;	/* from the BIOS (mch_start.s) */
extern	u_short isvga;		/* the BIOS says the display is a VGA */

static
crtcset(reg, val)
	int reg, val;
{
	outb(crtc, reg);
	outb(crtc + 1, val);
}

static
crtcget(reg)
	int reg;
{
	outb(crtc, reg);
	return (inb(crtc + 1));
}

/*
 * If screen unit is the one shown, move the hardware cursor to that
 * screen's cursor position.  After a character is written in the last
 * column, the cursor shows in that column.  A hidden cursor is put
 * below the last row, in the part of the page that is not shown.  This
 * works on an EGA as well as a VGA.
 */
static
cncursor(unit)
	int unit;
{
	register struct vt *vp = &vt[unit];
	register u_int pos;
	int s;

	if (unit != shown)
		return;
	pos = unit * PAGE;
	if (vp->v_flags & VT_TCEM)
		pos += vp->v_y * VT_COLS + vp->v_x;
	else
		pos += VT_ROWS * VT_COLS;
	s = intsoff();
	crtcset(CRTC_CURSOR, pos >> 8);
	crtcset(CRTC_CURSOR + 1, pos);
	intson(s);
}

/*
 * Find the display and give each screen its page.  The first screen
 * keeps what the BIOS and the boot program wrote, and its cursor stays
 * where they left it.  The other screens are cleared.
 */
cninit()
{
	register int i;
	register u_short __far *mem;
	u_int pos;
	int mono, s;

#if NCOM > 0
	comcninit();
#endif
	mono = crtcport == MONO_CRTC;
	crtc = mono ? MONO_CRTC : COLOR_CRTC;
	mem = (u_short __far *)UADDR(gdtalloc(mono ? 0xB0000L : 0xB8000L,
	    0x7FFF), 0);
	/* a display is there if its memory keeps what is written */
	i = mem[NCONS * PAGE - 1];
	mem[NCONS * PAGE - 1] = 0xA55A;
	if (mem[NCONS * PAGE - 1] != 0xA55A)
		return;
	mem[NCONS * PAGE - 1] = i;

	s = intsoff();
	pos = crtcget(CRTC_CURSOR) << 8;
	pos |= crtcget(CRTC_CURSOR + 1);
	crtcset(CRTC_START, 0);
	crtcset(CRTC_START + 1, 0);
	intson(s);
	for (i = 0; i < NCONS; i++) {
		vtinit(&vt[i], mem + i * PAGE, mono);
		if (i)
			vtreset(&vt[i]);
	}
	if (pos < VT_ROWS * VT_COLS) {
		vt[0].v_x = pos % VT_COLS;
		vt[0].v_y = pos / VT_COLS;
	}
	ncons = NCONS;
	cncursor(0);
	kbdinit();
}

/*ARGSUSED*/
cnopen(dev, flag)
	dev_t dev;
{
	register struct tty *tp;
	register int unit = minor(dev);

	if (unit >= ncons)
		return (ENXIO);
	tp = &cons[unit];
	tp->t_oproc = cnstart;
	if ((tp->t_state & TS_ISOPEN) == 0) {
		ttychars(tp);
		tp->t_state = TS_ISOPEN | TS_CARR_ON;
		tp->t_flags = ANYP | ECHO | CRMOD;
		tp->t_ispeed = tp->t_ospeed = B9600;
		tp->t_winsize.ws_row = VT_ROWS;
		tp->t_winsize.ws_col = VT_COLS;
	} else if (tp->t_state & TS_XCLUDE && u.u_uid != 0)
		return (EBUSY);
	return ((*linesw[tp->t_line].l_open)(dev, tp));
}

/*ARGSUSED*/
cnclose(dev, flag)
	dev_t dev;
{
	register struct tty *tp = &cons[minor(dev)];

	(*linesw[tp->t_line].l_close)(tp, flag);
	ttyclose(tp);
	return (0);
}

/*ARGSUSED*/
cnread(dev, uio, flag)
	dev_t dev;
	struct uio *uio;
	int flag;
{
	register struct tty *tp = &cons[minor(dev)];

	return ((*linesw[tp->t_line].l_read)(tp, uio, flag));
}

/*ARGSUSED*/
cnwrite(dev, uio, flag)
	dev_t dev;
	struct uio *uio;
	int flag;
{
	register struct tty *tp = &cons[minor(dev)];

	return ((*linesw[tp->t_line].l_write)(tp, uio, flag));
}

/*ARGSUSED*/
cnioctl(dev, cmd, addr, flag)
	dev_t dev;
	register u_int cmd;
	caddr_t addr;
{
	register struct tty *tp = &cons[minor(dev)];
	register int error;

	error = (*linesw[tp->t_line].l_ioctl)(tp, cmd, addr, flag);
	if (error >= 0)
		return (error);
	error = ttioctl(tp, cmd, addr, flag);
	if (error < 0)
		error = ENOTTY;
	return (error);
}

/*
 * Draw what is in the output queue.  The priority level is lowered
 * while drawing, so an interrupt's echo can call cnstart again for the
 * same screen.  TS_BUSY makes that second call return at once.  What it
 * would have drawn is in the queue, and this call draws it.
 */
cnstart(tp)
	register struct tty *tp;
{
	register int s, n;
	int unit = tp - cons;
	char buf[64];

	s = spltty();
	if (tp->t_state & (TS_TIMEOUT | TS_BUSY | TS_TTSTOP))
		goto out;
	tp->t_state |= TS_BUSY;
	while (tp->t_outq.c_cc && (tp->t_state & TS_TTSTOP) == 0) {
		n = q_to_b(&tp->t_outq, buf, sizeof (buf));
		splx(s);
		vtwrite(&vt[unit], (u_char *)buf, n);
		s = spltty();
	}
	tp->t_state &= ~TS_BUSY;
	cncursor(unit);
	ttyowake(tp);
out:
	splx(s);
}

/*
 * Print a kernel message character on the first screen and on COM1.
 * A message turns the display on.  During a panic, the first screen is
 * switched onto the display.
 */
cnputc(c)
	char c;
{
	if (ncons) {
		cnwake();
		if (panicstr && shown != 0)
			cnswitch(0);
		vtkputc(&vt[0], c & 0377);
		cncursor(0);
	}
#if NCOM > 0
	comcnputc(c);
#endif
}

/*
 * Show screen unit, and send keystrokes to it.
 */
cnswitch(unit)
	register int unit;
{
	register u_int start = unit * PAGE;
	int s;

	if (unit >= ncons || unit == shown)
		return;
	shown = unit;
	s = intsoff();
	crtcset(CRTC_START, start >> 8);
	crtcset(CRTC_START + 1, start);
	intson(s);
	cncursor(unit);
}

/*
 * Pass characters typed on the keyboard to the screen shown.  Called
 * from the keyboard interrupt.
 */
cninput(cp, n)
	register char *cp;
	register int n;
{
	register struct tty *tp = &cons[shown];

	if (ncons == 0 || (tp->t_state & TS_ISOPEN) == 0)
		return;
	while (--n >= 0)
		(*linesw[tp->t_line].l_rint)(*cp++ & 0377, tp);
}

/* Return the modes of the screen shown.  They change what keys send. */
cnkbdflags()
{
	return (vt[shown].v_flags);
}

/*
 * Scroll Lock: stop the shown screen's output if it is running, and
 * restart it if it is stopped.  This is done by feeding in the stop or
 * start character, as if it were typed.
 */
cnhold()
{
	register struct tty *tp = &cons[shown];
	char c;

	c = tp->t_state & TS_TTSTOP ? tp->t_startc : tp->t_stopc;
	if ((c & 0377) != 0377)		/* 0377 means none is set */
		cninput(&c, 1);
}

/*
 * Pass a screen's answer to a terminal query back as input, as if it
 * were typed on that screen.
 */
vtreply(vp, s)
	struct vt *vp;
	register char *s;
{
	register struct tty *tp = &cons[vp - vt];
	int x;

	x = spltty();
	if (tp->t_state & TS_ISOPEN)
		while (*s)
			(*linesw[tp->t_line].l_rint)(*s++ & 0377, tp);
	splx(x);
}

static
bellstop()
{
	outb(SPEAKER, inb(SPEAKER) & ~3);
	ringing = 0;
}

/*ARGSUSED*/
vtbell(vp)
	struct vt *vp;
{
	register u_int count = TIMER_RATE / BELL_HZ;
	int s;

	if (ringing)
		return;
	ringing = 1;
	s = intsoff();
	outb(TIMER_MODE, TIMER_SQWAVE2);
	outb(TIMER2, count);
	outb(TIMER2, count >> 8);
	outb(SPEAKER, inb(SPEAKER) | 3);
	intson(s);
	timeout(bellstop, (caddr_t)0, hz / 8);
}

/*
 * Turn the display off.  On a VGA, the picture and the sync go off.  A
 * monitor that knows the VESA power saving signals sleeps without
 * sync.  An older one shows black.  On an EGA, the registers that hold
 * those bits cannot be read, so only the picture goes off, through the
 * attribute controller.
 */
static
cnoff()
{
	int s;

	s = intsoff();
	if (isvga) {
		outb(SEQ, SEQ_CLOCK);
		outb(SEQ + 1, inb(SEQ + 1) | PICTURE_OFF);
		crtcset(CRTC_MODE, crtcget(CRTC_MODE) & ~SYNC_ON);
	} else {
		(void) inb(crtc + CRTC_STATUS);
		outb(ATTR, 0);
	}
	intson(s);
	isoff = 1;
}

/* Turn the display on again. */
static
cnon()
{
	int s;

	s = intsoff();
	if (isvga) {
		crtcset(CRTC_MODE, crtcget(CRTC_MODE) | SYNC_ON);
		outb(SEQ, SEQ_CLOCK);
		outb(SEQ + 1, inb(SEQ + 1) & ~PICTURE_OFF);
	} else {
		(void) inb(crtc + CRTC_STATUS);
		outb(ATTR, PALETTE_ON);
	}
	intson(s);
	isoff = 0;
}

/*
 * A key was pressed or released, or the kernel printed.  Turn the
 * display on, and count the idle time again from now.
 */
cnwake()
{
	idle = 0;
	if (isoff)
		cnon();
}

/*
 * Once a second while machdep.screen_off is set: turn the display off
 * when no key has been pressed for that many seconds.  This counts
 * seconds, not the time of day, so setting the clock does not turn it
 * off.
 */
static
cnidle()
{
	int s;

	s = spltty();
	if (offafter == 0)
		ticking = 0;
	else {
		if (!isoff && ++idle >= offafter)
			cnoff();
		timeout(cnidle, (caddr_t)0, hz);
	}
	splx(s);
}

/*
 * machdep.screen_off: the seconds without a key before the display goes
 * off, 0 for never.  Setting it turns the display on and counts again
 * from now.  It can be set with no display, and does nothing then.
 */
cnsysctl(oldp, oldlenp, newp, newlen)
	void __far *oldp;
	size_t *oldlenp;
	void __far *newp;
	size_t newlen;
{
	int v, e, s;

	v = offafter;
	if (e = sysctl_int(oldp, oldlenp, newp, newlen, &v))
		return (e);
	if (!newp)
		return (0);
	if (v < 0)
		return (EINVAL);
	s = spltty();
	offafter = v;
	if (ncons) {
		cnwake();
		if (offafter && !ticking) {
			ticking = 1;
			timeout(cnidle, (caddr_t)0, hz);
		}
	}
	splx(s);
	return (0);
}

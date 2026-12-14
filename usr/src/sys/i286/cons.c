/*
 * The console: the display and the keyboard, as NCONS terminals.  Each
 * terminal is a page of the display adapter's text memory, with a VT102
 * emulator drawing on it (../i286at/vt.c).  Alt-F1 to Alt-F4 choose
 * which terminal is shown and gets the keystrokes (../i286at/kbd.c).  Minor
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
 * makes the port the console.  The tests make the console a serial
 * port this way.
 *
 * The mouse's pointer and the text it selects are shown on the screen
 * shown by exchanging their cells' colours (CONS_MOUSE, console.h).  The
 * pointer and the selection are taken off before anything is drawn on
 * that screen and put back after, and what is drawn ends the selection.
 * moused(8) reads the mouse and makes these ioctls, on minor CTL,
 * /dev/consolectl.  That device is no terminal: holding it open leaves
 * the screens as they are, and /dev/consolectl still reaches the screens
 * when /dev/console is a serial port.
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
#include "console.h"
#include "com.h"

#define	NCONS		4
#define	CTL		127	/* the minor of /dev/consolectl */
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
extern	int TTYHOG;

/* A cell with its foreground and background colours exchanged. */
#define	REVERSE(w)	((w) & 0x88FF | (w) >> 4 & 0x0700 | ((w) & 0x0700) << 4)

#define	NCELLS		(VT_ROWS * VT_COLS)

static	short mpointer = -1;	/* the mouse's pointer: a cell of the screen
				   shown, or -1 for none */
static	short mfrom, mto = -1;	/* the selection's first and last cells;
				   mto < mfrom for none */
static	char marked;		/* they are drawn */
static	int cnmarks(), cnmouse();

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

	if (unit == CTL && ncons)
		return (0);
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

	if (minor(dev) == CTL)
		return (0);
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

	if (minor(dev) == CTL)
		return (ENODEV);
	return ((*linesw[tp->t_line].l_read)(tp, uio, flag));
}

/*ARGSUSED*/
cnwrite(dev, uio, flag)
	dev_t dev;
	struct uio *uio;
	int flag;
{
	register struct tty *tp = &cons[minor(dev)];

	if (minor(dev) == CTL)
		return (ENODEV);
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

	if (minor(dev) == CTL) {
		if (cmd != CONS_MOUSE && cmd != CONS_ROW && cmd != CONS_PASTE)
			return (ENOTTY);
		if (!suser())
			return (u.u_error);
		return (cnmouse(cmd, addr));
	}
	error = (*linesw[tp->t_line].l_ioctl)(tp, cmd, addr, flag);
	if (error >= 0)
		return (error);
	error = ttioctl(tp, cmd, addr, flag);
	if (error < 0)
		error = ENOTTY;
	return (error);
}

/*
 * Show the mouse's pointer and selection on the screen shown (on 1),
 * or take them off before the screen is drawn on (on 0).  The pointer
 * inside the selection shows in the usual colours.
 */
static
cnmarks(on)
	int on;
{
	register u_short __far *p, __far *end;

	if (ncons == 0 || on == marked)
		return;
	marked = on;
	if (mto >= mfrom) {
		end = vt[shown].v_cells + mto;
		for (p = vt[shown].v_cells + mfrom; p <= end; p++)
			*p = REVERSE(*p);
	}
	if (mpointer >= 0) {
		p = vt[shown].v_cells + mpointer;
		*p = REVERSE(*p);
	}
}

/*
 * The mouse's ioctls (console.h).  A paste is typed only while the
 * input queues have room for it, as if typed slowly, and cp_len says
 * how much of the paste was typed.  A screen that is not open takes the
 * whole paste, as typing there does.
 */
static
cnmouse(cmd, addr)
	u_int cmd;
	caddr_t addr;
{
	register struct consmouse *cm;
	register struct tty *tp;
	register int i;
	struct consrow *cr;
	struct conspaste *cp;
	u_short __far *p;
	int s;

	if (ncons == 0)
		return (ENXIO);
	s = spltty();
	switch (cmd) {
	case CONS_MOUSE:
		cm = (struct consmouse *)addr;
		cnmarks(0);
		if (cm->cm_set & CM_POINTER) {
			i = cm->cm_pointer;
			mpointer = i >= 0 && i < NCELLS ? i : -1;
			cnwake();
		}
		if (cm->cm_set & CM_SELECT) {
			mfrom = cm->cm_from;
			mto = cm->cm_to;
			if (mfrom < 0 || mto >= NCELLS)
				mto = -1;
		}
		if ((cons[shown].t_state & TS_BUSY) == 0)
			cnmarks(1);
		i = vt[shown].v_flags;
		cm->cm_flags = (i & VT_MOUSE ? CM_REPORT : 0) |
		    (i & VT_MDRAG ? CM_REPORT | CM_DRAG : 0) |
		    (kbdshift() ? CM_SHIFT : 0);
		break;
	case CONS_ROW:
		cr = (struct consrow *)addr;
		if (cr->cr_row < 0 || cr->cr_row >= VT_ROWS) {
			splx(s);
			return (EINVAL);
		}
		p = vt[shown].v_cells + cr->cr_row * VT_COLS;
		for (i = 0; i < VT_COLS; i++)
			cr->cr_text[i] = *p++;
		break;
	case CONS_PASTE:
		cp = (struct conspaste *)addr;
		tp = &cons[shown];
		if (cp->cp_len < 0 || cp->cp_len > sizeof (cp->cp_text)) {
			splx(s);
			return (EINVAL);
		}
		if (tp->t_state & TS_ISOPEN)
			for (i = 0; i < cp->cp_len; i++) {
				if (tp->t_rawq.c_cc + tp->t_canq.c_cc >=
				    TTYHOG - 8)
					break;
				(*linesw[tp->t_line].l_rint)
				    (cp->cp_text[i] & 0377, tp);
			}
		else
			i = cp->cp_len;
		cp->cp_len = i;
		break;
	}
	splx(s);
	return (0);
}

/* select: /dev/consolectl is always ready, for nothing. */
cnselect(dev, rw)
	dev_t dev;
	int rw;
{
	if (minor(dev) == CTL)
		return (1);
	return (ttselect(dev, rw));
}

/*
 * Draw what is in the output queue.  The priority level is lowered
 * while drawing, so an interrupt's echo can call cnstart again for the
 * same screen.  TS_BUSY makes that second call return at once.  What the
 * second call would have drawn is in the queue, and the first call draws
 * it.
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
	if (unit == shown && tp->t_outq.c_cc) {
		cnmarks(0);
		mto = -1;
	}
	while (tp->t_outq.c_cc && (tp->t_state & TS_TTSTOP) == 0) {
		n = q_to_b(&tp->t_outq, buf, sizeof (buf));
		splx(s);
		vtwrite(&vt[unit], (u_char *)buf, n);
		s = spltty();
	}
	tp->t_state &= ~TS_BUSY;
	if (unit == shown)
		cnmarks(1);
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
		if (shown == 0) {
			cnmarks(0);
			mto = -1;
		}
		vtkputc(&vt[0], c & 0377);
		if (shown == 0 && (cons[0].t_state & TS_BUSY) == 0)
			cnmarks(1);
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
	cnmarks(0);
	mto = -1;
	shown = unit;
	s = intsoff();
	crtcset(CRTC_START, start >> 8);
	crtcset(CRTC_START + 1, start);
	intson(s);
	cncursor(unit);
	if ((cons[unit].t_state & TS_BUSY) == 0)
		cnmarks(1);
}

/*
 * Pass characters typed on the keyboard to the screen shown.  Called
 * from the keyboard interrupt.  Typing hides the mouse's pointer until
 * the mouse moves, as in FreeBSD's syscons (sckbdevent); the selection
 * stays.
 */
cninput(cp, n)
	register char *cp;
	register int n;
{
	register struct tty *tp = &cons[shown];
	int on;

	if (ncons == 0)
		return;
	if (mpointer >= 0) {
		on = marked;
		cnmarks(0);
		mpointer = -1;
		if (on)
			cnmarks(1);
	}
	if ((tp->t_state & TS_ISOPEN) == 0)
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
 * seconds, not the time of day, so setting the clock does not turn the
 * display off.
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
 * from now.  machdep.screen_off can be set with no display, and then
 * does nothing.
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

/*
 * The console: the display and the keyboard, as NCONS terminals.  Each
 * terminal is a page of the display adapter's text memory, with a VT102
 * emulator drawing on it (../i286at/vt.c).  Alt-F1 to Alt-F4 choose
 * which terminal is shown and gets the keystrokes (../i286at/kbd.c).  Minor
 * 0 is /dev/console.  Minors 1 to 3 are /dev/ttyv1 to /dev/ttyv3, just
 * as the PDP-11's console driver also drives its extra DL-11s.  The
 * adapter is an MDA, a Hercules card, a CGA, an EGA or a VGA, which the
 * BIOS left in its 80 by 25 text mode.
 *
 * Most of an EGA's registers can only be written: reading one gives
 * nonsense.  So the start code asks the BIOS which adapter there is
 * (mch_start.s), and only a VGA's registers are read back.  The CRT
 * controller's cursor location can be read on every adapter.  The
 * oldest adapters' start address cannot, and the driver only writes it.
 *
 * A CGA, an EGA and a VGA have memory for every screen.  Each screen
 * then has its own page there, and the CRT controller's start address
 * chooses the page that is shown.  An MDA has memory for one screen.
 * The screen shown is then in the adapter's memory, and each other
 * screen in a page of ordinary memory.  Showing another screen copies
 * the one shown to its page, and the other from its page to the
 * adapter.  Linux and FreeBSD keep every screen in ordinary memory and
 * copy on every adapter.  This driver copies only where it must,
 * because a copy has to wait for drawing to end (cnswitch).
 *
 * The kernel prints on the first screen and on the first serial port
 * (../i286at/com.c), without interrupts, so that a message gets out
 * whatever state the kernel is in.
 *
 * With no display, or if -h was typed at /boot's prompt, /dev/console is
 * COM1 and not the first screen.  consdev is then COM1's device, and the
 * routines here pass what is done to /dev/console on to that device's
 * driver, as in 4.4BSD.  /dev/console and /dev/tty00 are then one
 * terminal, which stays open until both are closed (cnshared).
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
#include "inode.h"
#include "file.h"
#include "ioctl.h"
#include "tty.h"
#include "systm.h"
#include "kernel.h"
#include "map.h"
#include "reboot.h"
#include "../i286at/vt.h"
#include "console.h"
#include "com.h"

#define	NCONS		4
#define	CTL		127	/* the minor of /dev/consolectl */
#define	PAGE		2048	/* cells from one screen's page to the
				   next */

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

/*
 * The mode register of an MDA, a Hercules card or a CGA, from the CRT
 * controller's port, and its bit that shows the picture.  The register
 * cannot be read.  The BIOS keeps what it last wrote there (crtmode).
 * MODE_TEXT is what every BIOS writes for 80 by 25 text.
 */
#define	CRTC_MODEREG	4
#define	MODE_PICTURE	0x08
#define	MODE_TEXT	0x29	/* 80 columns, the picture, blinking */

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

#if NCOM > 0
int	comopen();
#endif

struct	tty cons[NCONS];
static	struct vt vt[NCONS];
dev_t	consdev;		/* what /dev/console is: COM1's device, or 0,
				   its own, for the first screen */
int	ncons;			/* how many screens there are: NCONS, or 0
				   if there is no display.  pstat reads it */
static	int shown;		/* the screen being displayed */
static	char paged;		/* the adapter's memory has a page for each
				   screen */
static	u_short __far *pages;	/* if not: a page of ordinary memory for
				   each screen, where it is kept while it
				   is not shown */
static	int later = -1;		/* the screen to show when drawing ends */
static	char kdraw;		/* cnputc is drawing */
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
extern	u_short crtmode;	/* and what it wrote to the mode register */
extern	u_short adapter;	/* the BIOS says the display adapter is: */
#define	A_OLD		0	/* an MDA, a Hercules card or a CGA */
#define	A_EGA		1
#define	A_VGA		2
extern	int TTYHOG;

/* A cell with its foreground and background colours exchanged. */
#define	REVERSE(w)	((w) & 0x88FF | (w) >> 4 & 0x0700 | ((w) & 0x0700) << 4)

#define	NCELLS		(VT_ROWS * VT_COLS)

static	short mpointer = -1;	/* the mouse's pointer: a cell of the screen
				   shown, or -1 for none */
static	short mfrom, mto = -1;	/* the selection's first and last cells;
				   mto < mfrom for none */
static	char marked;		/* they are drawn */
static	int cnmarks(), cnmouse(), cnlater();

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
	pos = paged ? unit * PAGE : 0;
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
 * Whether the adapter's memory has a page for each screen.  A page is
 * there if it keeps what is written to it while something else is
 * written to every page below it.  An MDA's 4K is one page, which
 * answers at every page's address.  Linux's mdacon tells 4K of memory
 * from 8K the same way (mda_detect).  The cell written is the last of
 * each page, which is never shown.
 */
static
cnpaged(mem)
	register u_short __far *mem;
{
	register int n, i;
	u_short was[NCONS];

	mem += PAGE - 1;
	for (n = 0; n < NCONS; n++)
		was[n] = mem[n * PAGE];
	for (n = 1; n < NCONS; n++) {
		mem[n * PAGE] = 0xA55A;
		for (i = 0; i < n; i++)
			mem[i * PAGE] = 0x5AA5;
		if (mem[n * PAGE] != 0xA55A)
			break;
	}
	for (i = 0; i < NCONS; i++)
		mem[i * PAGE] = was[i];
	return (n == NCONS);
}

/*
 * Find the display and give each screen its page.  The first screen
 * keeps what the BIOS and the boot program wrote, and its cursor stays
 * where they left it.  The other screens are cleared.  An adapter with
 * memory for one screen has only the first screen until cnattach.
 */
static
cndisplay()
{
	register int i;
	register u_short __far *mem;
	u_int pos;
	int mono, s;

	mono = crtcport == MONO_CRTC;
	crtc = mono ? MONO_CRTC : COLOR_CRTC;
	mem = (u_short __far *)UADDR(gdtalloc(mono ? 0xB0000L : 0xB8000L,
	    0x7FFF), 0);
	/* a display is there if its memory keeps what is written */
	i = mem[PAGE - 1];
	mem[PAGE - 1] = 0xA55A;
	if (mem[PAGE - 1] != 0xA55A)
		return;
	mem[PAGE - 1] = i;
	paged = cnpaged(mem);

	s = intsoff();
	pos = crtcget(CRTC_CURSOR) << 8;
	pos |= crtcget(CRTC_CURSOR + 1);
	crtcset(CRTC_START, 0);
	crtcset(CRTC_START + 1, 0);
	intson(s);
	vtinit(&vt[0], mem, mono);
	if (pos < VT_ROWS * VT_COLS) {
		vt[0].v_x = pos % VT_COLS;
		vt[0].v_y = pos / VT_COLS;
	}
	ncons = 1;
	if (paged) {
		for (i = 1; i < NCONS; i++) {
			vtinit(&vt[i], mem + i * PAGE, mono);
			vtreset(&vt[i]);
		}
		ncons = NCONS;
	}
	cncursor(0);
	kbdinit();
}

/*
 * Find what the console can be, and choose.
 */
cninit()
{
#if NCOM > 0
	int maj, com1;

	com1 = comcninit();
#endif
	cndisplay();
#if NCOM > 0
	if (com1 && (ncons == 0 || boothowto & RB_SERIAL)) {
		/* locate the major number */
		for (maj = 0; cdevsw[maj].d_open != comopen; maj++)
			;
		consdev = makedev(maj, 0);
	}
#endif
}

/*
 * Is dev /dev/console, when that is COM1?  COM1's driver is then called
 * with dev as it is.  The driver looks only at the minor number, which is
 * 0 for both, and the process's terminal must be the device it opened,
 * for vhangup to find.
 */
#define	SERIAL(dev)	(consdev && minor(dev) == 0)
#define	COM1		cdevsw[major(consdev)]

/*
 * /dev/console and COM1's own device are one terminal when the console is
 * COM1.  The kernel calls a driver's close routine at the last close of a
 * device, and knows nothing of the other.  Is the other one of the two
 * open, when dev is closed?
 */
cnshared(dev)
	dev_t dev;
{
	register struct file *fp;
	register struct inode *ip;

	if (consdev == 0)
		return (0);
	dev = dev == consdev ? 0 : consdev;
	for (fp = file; fp < fileNFILE; fp++)
		if (fp->f_count && fp->f_type == DTYPE_INODE &&
		    (ip = (struct inode *)fp->f_data) &&
		    ip->i_rdev == dev && (ip->i_mode & IFMT) == IFCHR)
			return (1);
	return (0);
}

/*ARGSUSED*/
cnopen(dev, flag)
	dev_t dev;
{
	register struct tty *tp;
	register int unit = minor(dev);

	if (SERIAL(dev))
		return ((*COM1.d_open)(dev, flag));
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

	if (SERIAL(dev))
		return ((*COM1.d_close)(dev, flag));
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

	if (SERIAL(dev))
		return ((*COM1.d_read)(dev, uio, flag));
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

	if (SERIAL(dev))
		return ((*COM1.d_write)(dev, uio, flag));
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

	if (SERIAL(dev))
		return ((*COM1.d_ioctl)(dev, cmd, addr, flag));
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
	return (ttselect(SERIAL(dev) ? consdev : dev, rw));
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
	cnlater();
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
		kdraw++;
		vtkputc(&vt[0], c & 0377);
		if (--kdraw == 0)
			cnlater();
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
 *
 * Where the screens are pages of the adapter's memory, the CRT
 * controller's start address chooses the page.  Otherwise the screen
 * shown is copied from the adapter's memory to its page of ordinary
 * memory, and screen unit from its page to the adapter.  Each of the
 * two screens is then somewhere else, so neither may be in the middle
 * of being drawn: the drawing has worked out where its cells are.
 * cnswitch is called from the keyboard's interrupt, which can come
 * while cnstart or cnputc draws.  If either screen is being drawn, the
 * switch waits in `later`, and cnlater makes it when the drawing ends.
 * A panic's switch does not wait: the drawing it interrupted never
 * ends.
 */
cnswitch(unit)
	register int unit;
{
	register u_short __far *mem;
	u_int start;
	int s;

	if (unit >= ncons || unit == shown)
		return;
	if (!paged && !panicstr && (kdraw ||
	    (cons[shown].t_state | cons[unit].t_state) & TS_BUSY)) {
		later = unit;
		return;
	}
	cnmarks(0);
	mto = -1;
	if (paged) {
		start = unit * PAGE;
		s = intsoff();
		crtcset(CRTC_START, start >> 8);
		crtcset(CRTC_START + 1, start);
		intson(s);
	} else {
		mem = vt[shown].v_cells;
		bcopy(mem, pages + shown * PAGE, NCELLS * sizeof (u_short));
		vt[shown].v_cells = pages + shown * PAGE;
		bcopy(vt[unit].v_cells, mem, NCELLS * sizeof (u_short));
		vt[unit].v_cells = mem;
	}
	shown = unit;
	cncursor(unit);
	if ((cons[unit].t_state & TS_BUSY) == 0)
		cnmarks(1);
}

/*
 * Drawing has ended: make the switch that waited for it, if one did.
 * If the other of the two screens is still being drawn, cnswitch sets
 * the switch to wait again.
 */
static
cnlater()
{
	register int s, unit;

	if (later < 0)
		return;
	s = spltty();
	if ((unit = later) >= 0) {
		later = -1;
		cnswitch(unit);
	}
	splx(s);
}

/*
 * For an adapter with memory for one screen: get the pages of ordinary
 * memory that keep the screens that are not shown, and make the other
 * three screens.  Called once memory can be had.  If there is none,
 * there is only the first screen.
 */
cnattach()
{
	register int i;
	memaddr base;

	if (ncons == 0 || paged)
		return;
	i = NCONS * PAGE * sizeof (u_short);
	if ((base = malloc(coremap, btoc(i))) == 0)
		return;
	pages = (u_short __far *)UADDR(gdtalloc(ctob(base), i - 1), 0);
	for (i = 1; i < NCONS; i++) {
		vtinit(&vt[i], pages + i * PAGE, vt[0].v_mono);
		vtreset(&vt[i]);
	}
	ncons = NCONS;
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
 * What the mode register of an MDA, a Hercules card or a CGA holds: what
 * the BIOS says it wrote there, unless that does not show the picture.
 */
#define	MODEREG		(crtmode & MODE_PICTURE ? crtmode : MODE_TEXT)

/*
 * Turn the display off.  On a VGA, the picture and the sync go off.  A
 * monitor that knows the VESA power saving signals sleeps without
 * sync.  An older one shows black.  On an EGA, the registers that hold
 * those bits cannot be read, so only the picture goes off, through the
 * attribute controller.  On an MDA, a Hercules card or a CGA, the
 * picture goes off through the mode register, as in FreeBSD
 * (vga_blank_display), which writes fixed values there: 0x21 and 0x29,
 * or 0x25 and 0x2D for a CGA, whose bit 2 takes the colour from a
 * composite monitor.  The BIOS's value keeps the colour as it was set.
 */
static
cnoff()
{
	int s;

	s = intsoff();
	if (adapter == A_VGA) {
		outb(SEQ, SEQ_CLOCK);
		outb(SEQ + 1, inb(SEQ + 1) | PICTURE_OFF);
		crtcset(CRTC_MODE, crtcget(CRTC_MODE) & ~SYNC_ON);
	} else if (adapter == A_EGA) {
		(void) inb(crtc + CRTC_STATUS);
		outb(ATTR, 0);
	} else
		outb(crtc + CRTC_MODEREG, MODEREG & ~MODE_PICTURE);
	intson(s);
	isoff = 1;
}

/* Turn the display on again. */
static
cnon()
{
	int s;

	s = intsoff();
	if (adapter == A_VGA) {
		crtcset(CRTC_MODE, crtcget(CRTC_MODE) | SYNC_ON);
		outb(SEQ, SEQ_CLOCK);
		outb(SEQ + 1, inb(SEQ + 1) & ~PICTURE_OFF);
	} else if (adapter == A_EGA) {
		(void) inb(crtc + CRTC_STATUS);
		outb(ATTR, PALETTE_ON);
	} else
		outb(crtc + CRTC_MODEREG, MODEREG);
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

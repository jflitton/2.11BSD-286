/*
 * Public Domain.
 */

#if	!defined(lint) && defined(DOSCCS)
static char sccsid[] = "@(#)moused.c	1.0 (2.11BSD) 2026/12/10";
#endif

/*
 * moused: the mouse on the console's screens.  It reads a PS/2 mouse
 * (psm(4)) or a serial one, moves a pointer on the screen shown, and
 * copies and pastes text with it, through the console's ioctls
 * (<machine/console.h>, on /dev/consolectl, cons(4)).  The left button
 * selects: dragged,
 * the text it passes over; clicked twice, a word; three times, a line.
 * The right or middle button types what was selected.  A program that
 * asks for xterm's mouse reports gets the buttons instead, except while
 * Shift is held.
 */
#include <stdio.h>
#include <errno.h>
#include <signal.h>
#include <sgtty.h>
#include <syslog.h>
#include <ctype.h>
#include <sys/types.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/time.h>
#include <machine/console.h>

#define	COLS		80
#define	ROWS		25
#define	XCOUNTS		8	/* the mouse's counts to a column */
#define	YCOUNTS		16	/*   and to a row */
#define	CLICKMS		500	/* the most time between clicks of one
				   double or triple click, as FreeBSD's */

/* buttons */
#define	B_LEFT		1
#define	B_RIGHT		2
#define	B_MIDDLE	4

/* selections */
#define	S_CHAR		1
#define	S_WORD		2
#define	S_LINE		3

#define	PS2		0
#define	MICROSOFT	1
#define	MOUSESYSTEMS	2
char	*types[] = { "ps2", "microsoft", "mousesystems", 0 };

int	type = -1;
int	debug;
int	mfd, cfd;		/* the mouse, and the console */
char	*port, *console = "/dev/consolectl";

int	px = COLS / 2, py = ROWS / 2;	/* the pointer */
int	ax = 10, ay = 10;	/* -a: the counts multiplied by, in tenths */
int	fx, fy;			/* the counts not yet a whole cell, times
				   ax and ay */
int	buttons;		/* the buttons down */
int	flags;			/* the console's, from the last CONS_MOUSE */

int	selecting;		/* the left button is selecting */
int	selmode;		/* S_CHAR, S_WORD or S_LINE */
int	anchor, extent;		/* the cells the selection runs between */
int	clicks, lastcell = -1;
long	lastclick;

char	cut[ROWS * (COLS + 1)];	/* the text copied */
int	ncut;

int	pkt[5], npkt;		/* the packet coming in */

void	quit();
char	*index();
long	now();

main(argc, argv)
	int argc;
	char **argv;
{
	extern char *optarg;
	extern int optind;
	char buf[64], name[64];
	register int c, i, n;

	while ((c = getopt(argc, argv, "a:c:dt:")) != EOF)
		switch (c) {
		case 'a':
			ax = ay = tenths(optarg);
			if ((optarg = index(optarg, ',')) != 0)
				ay = tenths(optarg + 1);
			if (ax <= 0 || ay <= 0)
				usage();
			break;
		case 'c':
			console = optarg;
			break;
		case 'd':
			debug = 1;
			break;
		case 't':
			for (type = 0; types[type]; type++)
				if (strcmp(types[type], optarg) == 0)
					break;
			if (!types[type])
				usage();
			break;
		default:
			usage();
		}
	if (argc - optind != 1)
		usage();
	port = argv[optind];
	if (*port != '/' && strlen(port) < sizeof (name) - 5) {
		sprintf(name, "/dev/%s", port);
		port = name;
	}
	if (type < 0)
		type = strncmp(port, "/dev/psm", 8) == 0 ? PS2 : MICROSOFT;

	/*
	 * A process group of its own, so that opening a serial port does
	 * not make it moused's controlling terminal.
	 */
	setpgrp(0, getpid());
	if ((mfd = open(port, O_RDONLY)) < 0) {
		perror(port);
		exit(1);
	}
	if (type != PS2)
		serial();
	if ((cfd = open(console, O_RDWR)) < 0) {
		perror(console);
		exit(1);
	}
	if (consmouse(0) < 0) {		/* no pointer until the mouse moves */
		perror(console);
		exit(1);
	}
	if (debug)
		setlinebuf(stdout);
	else {
		daemon(0, 0);
		openlog("moused", LOG_PID, LOG_DAEMON);
	}
	signal(SIGHUP, quit);
	signal(SIGINT, quit);
	signal(SIGTERM, quit);

	for (;;) {
		n = read(mfd, buf, sizeof (buf));
		if (n < 0 && errno == EINTR)
			continue;
		if (n <= 0) {
			if (debug)
				perror(port);
			else
				syslog(LOG_ERR, "%s: %m", port);
			quit(0);
		}
		for (i = 0; i < n; i++)
			byte(buf[i] & 0377);
	}
}

usage()
{
	fprintf(stderr,
	    "usage: moused [-d] [-a x[,y]] [-c console] [-t ps2|microsoft|mousesystems] port\n");
	exit(1);
}

/*
 * A factor for -a, 0.1 to 10, as tenths: "1.5" is 15.  0 if it is not
 * one.  Kept in whole numbers, since the 286 may have no 287.
 */
tenths(s)
	register char *s;
{
	register int n = 0;

	if (!isdigit(*s) && *s != '.')
		return (0);
	while (isdigit(*s) && n <= 100)
		n = n * 10 + *s++ - '0';
	n *= 10;
	if (*s == '.' && isdigit(s[1])) {
		n += s[1] - '0';
		for (s += 2; isdigit(*s); s++)
			;
	}
	if (*s && *s != ',' || n > 100)
		return (0);
	return (n);
}

/*
 * A serial mouse sends at 1200 bits a second.  A Microsoft mouse sends
 * seven bits and one stop bit, which the port reads as eight with the
 * top bit set; byte() drops it.  The port's DTR and RTS, which the
 * mouse runs on, are up while it is open.
 */
serial()
{
	struct sgttyb sg;

	if (ioctl(mfd, TIOCGETP, &sg) < 0) {
		perror(port);
		exit(1);
	}
	sg.sg_ispeed = sg.sg_ospeed = B1200;
	sg.sg_flags = RAW;
	if (ioctl(mfd, TIOCSETP, &sg) < 0) {
		perror(port);
		exit(1);
	}
	(void) ioctl(mfd, TIOCEXCL, (char *)0);
}

/* Take the pointer and the selection off the screen, and stop. */
void
quit(sig)
	int sig;
{
	struct consmouse cm;

	cm.cm_set = CM_POINTER | CM_SELECT;
	cm.cm_pointer = -1;
	cm.cm_from = 0;
	cm.cm_to = -1;
	(void) ioctl(cfd, CONS_MOUSE, &cm);
	exit(0);
}

/* The time in milliseconds. */
long
now()
{
	struct timeval tv;

	gettimeofday(&tv, (struct timezone *)0);
	return (tv.tv_sec * 1000L + tv.tv_usec / 1000);
}

/* A signed byte. */
sbyte(c)
	register int c;
{
	return (c & 0200 ? c - 0400 : c);
}

/*
 * A byte from the mouse.  Each kind of mouse marks the first byte of a
 * packet, and bytes out of step are thrown away until one comes.  The
 * packets are decoded as FreeBSD's moused decodes them (r_protocol).
 */
byte(c)
	register int c;
{
	register int b;

	switch (type) {
	case PS2:
		/* buttons and signs, across, up; bit 3 always set */
		if (npkt == 0 && (c & 010) == 0)
			return;
		pkt[npkt++] = c;
		if (npkt < 3)
			return;
		npkt = 0;
		b = (pkt[0] & 1 ? B_LEFT : 0) | (pkt[0] & 2 ? B_RIGHT : 0) |
		    (pkt[0] & 4 ? B_MIDDLE : 0);
		/* a move too large for a packet comes as the largest */
		event(pkt[1] - (pkt[0] & 020 ? 0400 : 0),
		    -(pkt[2] - (pkt[0] & 040 ? 0400 : 0)), b);
		return;

	case MICROSOFT:
		/*
		 * 1 L R Y7 Y6 X7 X6, then 0 X5-X0, then 0 Y5-Y0, down
		 * being positive.  The middle button of a Logitech mouse
		 * comes in a fourth byte after a packet, 0 M ..., when it
		 * is pressed or let go; a packet without one leaves it as
		 * it was.  Some mice set low bits in that byte too.
		 */
		c &= 0177;
		if (c & 0100) {
			pkt[0] = c;
			npkt = 1;
			return;
		}
		if (npkt == 0 || npkt > 3)
			return;
		if (npkt == 3) {
			npkt = 4;
			event(0, 0, buttons & ~B_MIDDLE | (c & 040 ? B_MIDDLE : 0));
			return;
		}
		pkt[npkt++] = c;
		if (npkt < 3)
			return;
		event(sbyte((pkt[0] & 3) << 6 | pkt[1]),
		    sbyte((pkt[0] & 014) << 4 | pkt[2]),
		    (pkt[0] & 040 ? B_LEFT : 0) | (pkt[0] & 020 ? B_RIGHT : 0) |
		    buttons & B_MIDDLE);
		return;

	case MOUSESYSTEMS:
		/*
		 * 1 0 0 0 0 L M R, a button down being 0, then across and
		 * up twice over.
		 */
		if ((c & 0370) == 0200) {
			pkt[0] = c;
			npkt = 1;
			return;
		}
		if (npkt == 0)
			return;
		pkt[npkt++] = c;
		if (npkt < 5)
			return;
		npkt = 0;
		event(sbyte(pkt[1]) + sbyte(pkt[3]),
		    -(sbyte(pkt[2]) + sbyte(pkt[4])),
		    (pkt[0] & 4 ? 0 : B_LEFT) | (pkt[0] & 2 ? 0 : B_MIDDLE) |
		    (pkt[0] & 1 ? 0 : B_RIGHT));
		return;
	}
}

/*
 * Move the pointer dx counts right and dy down, with buttons b down.
 */
event(dx, dy, b)
	int dx, dy;
	register int b;
{
	register int pressed = b & ~buttons, released = buttons & ~b;
	int moved, ox = px, oy = py;

	buttons = b;
	fx += dx * ax;
	px += fx / (XCOUNTS * 10);
	fx %= XCOUNTS * 10;
	fy += dy * ay;
	py += fy / (YCOUNTS * 10);
	fy %= YCOUNTS * 10;
	if (px < 0 || px >= COLS) {
		px = px < 0 ? 0 : COLS - 1;
		fx = 0;
	}
	if (py < 0 || py >= ROWS) {
		py = py < 0 ? 0 : ROWS - 1;
		fy = 0;
	}
	moved = px != ox || py != oy;
	if (debug)
		printf("%d,%d %d%s\n", px, py, b, flags & CM_REPORT ?
		    " report" : "");
	if (moved)
		(void) consmouse(CM_POINTER);
	else if (pressed || released)
		(void) consmouse(0);	/* the console's flags only */
	if ((flags & CM_REPORT) && !(flags & CM_SHIFT) && !selecting) {
		report(pressed, released, moved);
		return;
	}
	if (pressed & B_LEFT)
		press();
	else if (selecting && moved) {
		extent = py * COLS + px;
		showsel();
	}
	if ((released & B_LEFT) && selecting) {
		selecting = 0;
		if (selmode == S_CHAR && extent == anchor)
			clearsel();
		else
			copy();
	}
	if (pressed & (B_RIGHT | B_MIDDLE))
		paste(cut, ncut);
}

/*
 * The left button went down: a click, or the second or third of a
 * double or triple click on the same cell.
 */
press()
{
	int cell = py * COLS + px;
	long t = now();

	if (cell == lastcell && t - lastclick < CLICKMS)
		clicks = clicks % 3 + 1;
	else
		clicks = 1;
	lastclick = t;
	lastcell = cell;
	selecting = 1;
	selmode = clicks;
	anchor = extent = cell;
	if (selmode == S_CHAR)
		clearsel();
	else
		showsel();
}

/* Report the buttons to the program, as xterm does (CSI M b x y). */
report(pressed, released, moved)
	int pressed, released, moved;
{
	static int codes[] = { 0, 2, 1 };	/* left, right, middle */
	register int i;

	for (i = 0; i < 3; i++)
		if (pressed & 1 << i)
			send(codes[i]);
		else if (released & 1 << i)
			send(3);
	if ((flags & CM_DRAG) && moved && buttons && !pressed && !released)
		for (i = 0; i < 3; i++)
			if (buttons & 1 << i) {
				send(32 + codes[i]);
				break;
			}
}

send(code)
	int code;
{
	char s[6];

	s[0] = '\033';
	s[1] = '[';
	s[2] = 'M';
	s[3] = 32 + code;
	s[4] = 33 + px;
	s[5] = 33 + py;
	paste(s, 6);
}

/*
 * Are a and b in the same word, for a double click?  As in FreeBSD's
 * syscons, a word is a run of characters that are not spaces, or a run
 * of spaces.
 */
sameword(a, b)
	int a, b;
{
	return ((a == ' ') == (b == ' '));
}

/* Row r of the screen, in buf. */
row(r, buf)
	int r;
	char *buf;
{
	struct consrow cr;
	register int i;

	cr.cr_row = r;
	if (ioctl(cfd, CONS_ROW, &cr) < 0)
		for (i = 0; i < COLS; i++)
			cr.cr_text[i] = ' ';
	for (i = 0; i < COLS; i++) {
		buf[i] = cr.cr_text[i] & 0377;
		if ((buf[i] & 0377) < ' ' || (buf[i] & 0377) >= 0177)
			buf[i] = ' ';
	}
}

/* The selection's first and last cells, for its mode. */
bounds(fromp, top)
	int *fromp, *top;
{
	char buf[COLS];
	register int from, to;

	from = anchor < extent ? anchor : extent;
	to = anchor < extent ? extent : anchor;
	if (selmode == S_WORD) {
		row(from / COLS, buf);
		while (from % COLS > 0 &&
		    sameword(buf[from % COLS - 1], buf[from % COLS]))
			from--;
		row(to / COLS, buf);
		while (to % COLS < COLS - 1 &&
		    sameword(buf[to % COLS + 1], buf[to % COLS]))
			to++;
	} else if (selmode == S_LINE) {
		from -= from % COLS;
		to += COLS - 1 - to % COLS;
	}
	*fromp = from;
	*top = to;
}

/* Show the selection. */
showsel()
{
	struct consmouse cm;
	int from, to;

	cm.cm_set = CM_SELECT;
	bounds(&from, &to);
	cm.cm_from = from;
	cm.cm_to = to;
	if (ioctl(cfd, CONS_MOUSE, &cm) == 0)
		flags = cm.cm_flags;
}

/* Show no selection. */
clearsel()
{
	struct consmouse cm;

	cm.cm_set = CM_SELECT;
	cm.cm_from = 0;
	cm.cm_to = -1;
	if (ioctl(cfd, CONS_MOUSE, &cm) == 0)
		flags = cm.cm_flags;
}

/*
 * Learn the console's flags, and move the pointer if set is CM_POINTER.
 * The pointer shows only once the mouse moves: at the start, and after
 * typing, which hides it (cons.c).
 */
consmouse(set)
	int set;
{
	struct consmouse cm;

	cm.cm_set = set;
	cm.cm_pointer = py * COLS + px;
	if (ioctl(cfd, CONS_MOUSE, &cm) < 0)
		return (-1);
	flags = cm.cm_flags;
	return (0);
}

/*
 * Copy the selection.  Each row's trailing blanks are dropped, and the
 * rows are joined by carriage returns, which a paste types as Return.
 */
copy()
{
	char buf[COLS];
	int from, to, r, c0, c1;

	bounds(&from, &to);
	ncut = 0;
	for (r = from / COLS; r <= to / COLS; r++) {
		row(r, buf);
		c0 = r == from / COLS ? from % COLS : 0;
		c1 = r == to / COLS ? to % COLS : COLS - 1;
		while (c1 >= c0 && buf[c1] == ' ')
			c1--;
		for (; c0 <= c1; c0++)
			cut[ncut++] = buf[c0];
		if (r < to / COLS)
			cut[ncut++] = '\r';
	}
	if (debug)
		printf("copied %d: %.*s\n", ncut, ncut, cut);
}

/*
 * Type n bytes of s on the screen shown.  The console takes what its
 * input queue has room for; the rest waits for the program to read,
 * for a few seconds at most.
 */
paste(s, n)
	register char *s;
	register int n;
{
	struct conspaste cp;
	int tries = 0;

	while (n > 0 && tries < 50) {
		cp.cp_len = n < sizeof (cp.cp_text) ? n : sizeof (cp.cp_text);
		bcopy(s, cp.cp_text, cp.cp_len);
		if (ioctl(cfd, CONS_PASTE, &cp) < 0)
			return;
		if (cp.cp_len == 0) {
			tries++;
			usleep(100000L);
			continue;
		}
		tries = 0;
		s += cp.cp_len;
		n -= cp.cp_len;
	}
}

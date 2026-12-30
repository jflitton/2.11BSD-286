/*
 * ve: the terminal.  Output goes through termcap, so any terminal with
 * cursor addressing will do.  Input is turned into keys, including the
 * arrow keys and the like.  Most terminals send the same few ANSI
 * sequences for those, whatever termcap says, so ve knows them without
 * termcap.
 */
#include <sys/types.h>
#include <sys/time.h>
#include <sys/ioctl.h>
#include <sgtty.h>
#include <signal.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "ve.h"

int	rows, cols;
int	resized;		/* the window size changed, not yet handled */
int	intr;			/* the interrupt key was struck */

extern char	*tgetstr(), *tgoto();
extern short	ospeed;
extern char	PC;

static char	tbuf[1024], area[512];
static char	*CM, *CE, *CL, *SO, *SE, *AL, *DL, *CS, *SF, *SR, *TI, *TE;
static char	*NAL, *NDL;	/* AL and DL: n lines at once */
static char	*BE, *BD;	/* mark pasted text, and stop marking it */
static char	obuf[1024];
static int	olen;
static int	crow = -1, ccol;	/* where the terminal's cursor is */
static int	cattr;
static int	raw;
static struct sgttyb osg;
static struct tchars otc;
static struct ltchars oltc;
static int	olocal;

void
t_flush(void)
{
	if (olen)
		(void)write(1, obuf, olen);
	olen = 0;
}

static int
outc(int c)
{
	if (olen == sizeof (obuf))
		t_flush();
	obuf[olen++] = c;
	return (c);
}

static void
cap(char *s, int lines)
{
	if (s)
		tputs(s, lines, outc);
}

/*
 * Insert or delete n lines at the cursor: with many, the capability
 * that takes the number of lines, if the terminal has it and n is more
 * than one, or else with one, n times.  lines is the number of rows
 * affected, for padding.
 */
static void
nlines(char *one, char *many, int n, int lines)
{
	if (many && (n > 1 || one == 0))
		cap(tgoto(many, n, n), lines);
	else
		while (n-- > 0)
			cap(one, lines);
}

static void
winch(int sig)
{
	resized = 1;
}

/*
 * Get the window size from the system, or else from termcap.
 */
void
t_size(void)
{
	struct winsize ws;

	rows = cols = 0;
	if (ioctl(1, TIOCGWINSZ, (char *)&ws) == 0) {
		rows = ws.ws_row;
		cols = ws.ws_col;
	}
	if (rows <= 0)
		rows = tgetnum("li");
	if (cols <= 0)
		cols = tgetnum("co");
	if (rows <= 0)
		rows = 24;
	if (cols <= 0)
		cols = 80;
	if (rows > ROWMAX)
		rows = ROWMAX;
	if (cols > COLMAX)
		cols = COLMAX;
	if (rows < 2)
		rows = 2;
	if (cols < 8)
		cols = 8;
	/* the screen is kept in two segments, a byte per cell in each */
	while ((long)rows * cols > 65000L)
		rows--;
}

void
t_open(void)
{
	char *term, *p = area;

	if ((term = getenv("TERM")) == 0 || tgetent(tbuf, term) <= 0) {
		(void)write(2, "ve: unknown terminal type\n", 26);
		exit(1);
	}
	CM = tgetstr("cm", &p);
	CE = tgetstr("ce", &p);
	CL = tgetstr("cl", &p);
	SO = tgetstr("so", &p);
	SE = tgetstr("se", &p);
	AL = tgetstr("al", &p);
	DL = tgetstr("dl", &p);
	NAL = tgetstr("AL", &p);
	NDL = tgetstr("DL", &p);
	CS = tgetstr("cs", &p);
	SF = tgetstr("sf", &p);
	SR = tgetstr("sr", &p);
	TI = tgetstr("ti", &p);
	TE = tgetstr("te", &p);
	if (tgetstr("pc", &p))
		PC = p[-2];
	/*
	 * A terminal can mark the text that is pasted into it, so that
	 * ve takes it as text (t_paste).  Few termcap entries say how
	 * that is turned on, but every terminal that calls itself an
	 * xterm does it as xterm does.
	 */
	BE = tgetstr("BE", &p);
	BD = tgetstr("BD", &p);
	if (BE == 0 && strncmp(term, "xterm", 5) == 0) {
		BE = "\033[?2004h";
		BD = "\033[?2004l";
	}
	if (SF == 0)
		SF = "\n";
	if (tgetnum("sg") > 0)
		SO = SE = 0;		/* standout that takes up a column */
	if (CM == 0 || CL == 0) {
		(void)write(2, "ve: this terminal cannot move its cursor\n", 41);
		exit(1);
	}
	t_size();
	(void)signal(SIGWINCH, winch);
	(void)siginterrupt(SIGWINCH, 1);
}

/*
 * Set the terminal up for ve: each key is read as it is struck,
 * nothing is echoed, and no character is turned into a signal (except
 * ^C, below) or changed on the way.  With quiet, the terminal itself
 * is not told to give up its screen yet (t_ti).
 */
void
t_raw(int quiet)
{
	struct sgttyb sg;
	struct tchars tc;
	struct ltchars ltc;
	int local;

	if (raw)
		return;
	(void)ioctl(0, TIOCGETP, (char *)&osg);
	(void)ioctl(0, TIOCGETC, (char *)&otc);
	(void)ioctl(0, TIOCGLTC, (char *)&oltc);
	(void)ioctl(0, TIOCLGET, (char *)&olocal);
	sg = osg;
	sg.sg_flags |= CBREAK;
	sg.sg_flags &= ~(ECHO | CRMOD | XTABS);
	ospeed = sg.sg_ospeed;
	tc = otc;
	/*
	 * ^C stays the interrupt key, so it can stop a long operation.
	 * It must not throw away output on its way to the screen.
	 */
	tc.t_intrc = CTL('C');
	tc.t_quitc = tc.t_eofc = tc.t_brkc = -1;
	ltc.t_suspc = ltc.t_dsuspc = ltc.t_rprntc = ltc.t_flushc =
	    ltc.t_werasc = ltc.t_lnextc = -1;
	local = olocal | LLITOUT | LPASS8 | LNOFLSH;
	(void)ioctl(0, TIOCSETN, (char *)&sg);
	(void)ioctl(0, TIOCSETC, (char *)&tc);
	(void)ioctl(0, TIOCSLTC, (char *)&ltc);
	(void)ioctl(0, TIOCLSET, (char *)&local);
	raw = 1;
	crow = -1;
	cattr = 0;
	cap(BE, 1);
	if (!quiet)
		t_ti();
}

/*
 * Send the terminal what it needs before the editor takes over the
 * screen (termcap ti).  Some terminals save what is on the screen, to
 * bring it back afterwards.
 */
void
t_ti(void)
{
	cap(TI, 1);
	crow = -1;
}

/*
 * Put the terminal back as it was, with the cursor on the last line.
 */
void
t_cooked(void)
{
	if (!raw)
		return;
	t_attr(0);
	t_move(rows - 1, 0);
	t_clreol();
	cap(BD, 1);
	cap(TE, 1);
	t_flush();
	(void)ioctl(0, TIOCSETN, (char *)&osg);
	(void)ioctl(0, TIOCSETC, (char *)&otc);
	(void)ioctl(0, TIOCSLTC, (char *)&oltc);
	(void)ioctl(0, TIOCLSET, (char *)&olocal);
	raw = 0;
}

void
t_close(void)
{
	t_cooked();
}

/*
 * Can the editor be suspended, to go on later?  It can if the terminal
 * has a suspend key, because then the shell knows how to do it.
 */
int
t_cansusp(void)
{
	return ((oltc.t_suspc & 0377) != 0377);
}

void
t_move(int r, int c)
{
	if (r == crow && c == ccol)
		return;
	cap(tgoto(CM, c, r), 1);
	crow = r;
	ccol = c;
}

/*
 * Standout, on or off.
 */
void
t_attr(int a)
{
	if (a == cattr)
		return;
	cap(a ? SO : SE, 1);
	cattr = a;
}

/*
 * Write a character at the cursor.  After the last column, the cursor
 * may stay there or move to the next line, depending on the terminal.
 * So its position is marked unknown, and it is moved before more is
 * written.
 */
void
t_putc(int c)
{
	outc(c);
	if (++ccol >= cols)
		crow = -1;
}

void
t_puts(char *s)
{
	while (*s)
		t_putc(*s++);
}

/*
 * Clear from the cursor to the end of its line.
 */
void
t_clreol(void)
{
	register int n;

	if (CE) {
		t_attr(0);
		cap(CE, 1);
		return;
	}
	n = cols - ccol - (crow == rows - 1);
	t_attr(0);
	while (n-- > 0)
		outc(' ');
	crow = -1;
}

void
t_clear(void)
{
	cattr = -1;
	t_attr(0);
	cap(CL, rows);
	crow = -1;
}

/*
 * Ring the bell: a command could not be done.  That also stops a macro
 * that is running.
 */
void
t_bell(void)
{
	m_stop();
	outc(007);
}

/*
 * Scroll rows top to bot up n rows, or down if n is negative, and leave
 * the rows that come free blank.  Use a scrolling region if the
 * terminal has one, or else insert and delete lines.  Return 0, doing
 * nothing, if it has neither.  For more than one row, delete or insert
 * all n lines in one command where the terminal can: that is one move
 * of the region's rows, where a line at a time is n moves.  One row
 * goes as a line at a time, which is as fast and shorter.
 */
int
t_scroll(int top, int bot, int n)
{
	register int i;

	if (n == 0)
		return (1);
	t_attr(0);
	if (CS && (n > 0 || SR || NAL)) {
		cap(tgoto(CS, bot, top), 1);
		crow = -1;
		if (n > 1 && NDL) {
			t_move(top, 0);
			cap(tgoto(NDL, n, n), bot - top + 1);
		} else if (n < 0 && NAL && (n < -1 || SR == 0)) {
			t_move(top, 0);
			cap(tgoto(NAL, -n, -n), bot - top + 1);
		} else if (n > 0) {
			t_move(bot, 0);
			for (i = 0; i < n; i++)
				cap(SF, 1);
		} else {
			t_move(top, 0);
			for (i = 0; i < -n; i++)
				cap(SR, 1);
		}
		cap(tgoto(CS, rows - 1, 0), 1);
		crow = -1;
		return (1);
	}
	if ((AL == 0 && NAL == 0) || (DL == 0 && NDL == 0))
		return (0);
	if (n > 0) {
		t_move(top, 0);
		nlines(DL, NDL, n, rows - top);
		t_move(bot - n + 1, 0);
		nlines(AL, NAL, n, rows - bot + n);
	} else {
		n = -n;
		t_move(bot - n + 1, 0);
		nlines(DL, NDL, n, rows - bot + n);
		t_move(top, 0);
		nlines(AL, NAL, n, rows - top);
	}
	crow = -1;
	return (1);
}

/*
 * Keys.  Stuffed keys are read first: they are the keys of the change
 * that . repeats.  Then come the keys of a macro that is running
 * (macro.c), and then what is typed at the terminal.  While a command
 * is being typed, its keys are recorded so that it can be repeated.
 */
short	redo[REDOMAX];
int	nredo;
static short	rec[REDOMAX];
static int	nrec, recording, recover;
static short	stuffbuf[REDOMAX];
static int	nstuff, stuffpos;
static int	ungot = -1;
static int	pstuffed;	/* the text being pasted is a repeated change's */
static int	frommac;	/* the last key read was a macro's */
static int	typed = 1;	/* the last key was typed at the terminal */
static int	quoted;		/* the last key was ^V, to quote the next */
static unsigned char ibuf[64];
static int	icnt, ipos;

void
rec_start(void)
{
	nrec = recover = 0;
	recording = 1;
}

/*
 * The command is over.  If keep, make it the one that . repeats.
 */
void
rec_end(int keep)
{
	recording = 0;
	if (keep && !recover && nrec) {
		memcpy((char *)redo, (char *)rec, nrec * sizeof (short));
		nredo = nrec;
	}
}

void
stuff(short *keys, int n)
{
	if (n > REDOMAX)
		n = REDOMAX;
	memcpy((char *)stuffbuf, (char *)keys, n * sizeof (short));
	nstuff = n;
	stuffpos = 0;
}

int
stuffed(void)
{
	return (stuffpos < nstuff);
}

void
ungetkey(int k)
{
	ungot = k;
}

/*
 * Return whether the next key is already here: one that was given back,
 * one of a change being repeated or of a macro, or one that was read
 * from the terminal along with the keys before it.  This takes no
 * system call.
 */
int
t_ahead(void)
{
	return (ungot >= 0 || stuffpos < nstuff || m_running() || ipos < icnt);
}

/*
 * Return whether the last key was typed at the terminal.
 */
int
t_typed(void)
{
	return (typed);
}

/*
 * Return whether there is typed input not yet read, or something else
 * to handle before reading more.
 */
int
t_pending(void)
{
	fd_set r;
	struct timeval tv;

	if (ipos < icnt || ungot >= 0 || stuffpos < nstuff || m_running() ||
	    gone || resized)
		return (1);
	t_flush();
	FD_ZERO(&r);
	FD_SET(0, &r);
	tv.tv_sec = 0;
	tv.tv_usec = 0;
	return (select(1, &r, (fd_set *)0, (fd_set *)0, &tv) != 0);
}

/*
 * Read a byte from the terminal.  Return -1 if none came because the
 * window size changed, and ^C if the interrupt signal came.  If wait
 * is 0, return a byte that is already there or comes within a fifth of
 * a second, or else -1.  If the terminal goes away, the editor ends.
 *
 * When the key being read is a macro's, return the macro's next byte
 * instead, or -1 if the macro has ended.
 */
static int
rdchar(int wait)
{
	fd_set r;
	struct timeval tv;

	if (frommac)
		return (m_byte());
	if (ipos < icnt)
		return (ibuf[ipos++]);
	t_flush();
	if (!wait) {
		FD_ZERO(&r);
		FD_SET(0, &r);
		tv.tv_sec = 0;
		tv.tv_usec = 200000L;
		if (select(1, &r, (fd_set *)0, (fd_set *)0, &tv) <= 0)
			return (-1);
	}
	icnt = read(0, (char *)ibuf, sizeof (ibuf));
	ipos = 0;
	if (icnt == 0 && !wait)
		return (-1);		/* EOF: the next read reports it */
	if (icnt <= 0) {
		if (icnt < 0 && errno == EINTR && !gone) {
			icnt = 0;
			if (intr) {
				intr = 0;
				return (CTL('C'));
			}
			return (-1);
		}
		quit(-1);
	}
	return (ibuf[ipos++]);
}

/*
 * Read a key from the terminal.  ESC by itself is a key.  It also
 * begins what the arrow keys and the like send: ESC [ or ESC O, an
 * optional number, and a letter or ~.  Whether more follows at once
 * tells which it is.  ESC [ 200 ~ is not a key: the terminal sends it
 * before text that is pasted.
 *
 * A macro's keys are read here too.  All of a macro's bytes are there
 * at once, so that cannot tell an ESC from the start of a key.  In a
 * macro only ESC [ begins a key, which is how such a key is recorded
 * (m_rec).  No command is an ESC and then a [.  The two can follow each
 * other as text, when ^V quotes the ESC, and then they are left alone.
 */
static int
readkey(void)
{
	register int c, n;

	if ((c = rdchar(1)) < 0)
		return (K_NONE);
	if (c != ESC)
		return (c);
	if (frommac) {
		if (quoted || m_peek() != '[')
			return (ESC);
		(void)m_byte();
	} else {
		if ((c = rdchar(0)) < 0)
			return (ESC);
		if (c != '[' && c != 'O') {
			ipos--;			/* it is the next key */
			return (ESC);
		}
	}
	n = 0;
	while ((c = rdchar(0)) >= 0 && (c >= '0' && c <= '9' || c == ';'))
		if (c != ';' && n < 100)
			n = n * 10 + c - '0';
	switch (c) {
	case 'A':
		return (K_UP);
	case 'B':
		return (K_DOWN);
	case 'C':
		return (K_RIGHT);
	case 'D':
		return (K_LEFT);
	case 'H':
		return (K_HOME);
	case 'F':
		return (K_END);
	case '~':
		switch (n) {
		case 200:
			return (K_PASTE);
		case 1:
		case 7:
			return (K_HOME);
		case 4:
		case 8:
			return (K_END);
		case 2:
			return (K_INS);
		case 3:
			return (K_DEL);
		case 5:
			return (K_PGUP);
		case 6:
			return (K_PGDN);
		}
	}
	return (K_NONE);
}

/*
 * Record the key k as part of the command being typed.  A command with
 * more keys than there is room for is not one that . can repeat.
 */
void
rec_key(int k)
{
	if (!recording)
		return;
	if (nrec < REDOMAX)
		rec[nrec++] = k;
	else
		recover = 1;
}

/*
 * Pasted text.  A terminal that has been asked to (BE) sends ESC [ 200 ~
 * before text that is pasted into it and ESC [ 201 ~ after, so the
 * text can be told from what is typed.  It is put into the file as it
 * is, or thrown away where text has no place, and is never taken for
 * commands.  ve also reads it as fast as it comes, and draws the screen
 * once.
 *
 * Return the next byte of the text, or -1 at its end.  Bytes that begin
 * like the end are held back until it is clear whether they are the end
 * or text.  ^C stops the paste: what is left of the text is thrown away
 * as long as more comes at once.  That is also the way out if the end
 * never comes.  Text that a macro pastes ends with the macro, if its
 * end does not come before.
 */
static int
pbyte(void)
{
	static char pend[] = "\033[201~";
	static int held;	/* bytes of pend that have come, */
	static int give;	/*   how many of them are text after all, */
	static int after = -1;	/*   and the byte that followed them */
	register int c;
	int wait = 1;

	if (pstuffed) {
		if (stuffpos >= nstuff)
			return (-1);
		c = stuffbuf[stuffpos++];
		return (c == K_PEND ? -1 : c);
	}
	for (;;) {
		if (give) {
			c = pend[held - give];
			if (--give == 0)
				held = 0;
			if (wait)
				return (c);
			continue;
		}
		if ((c = after) >= 0)
			after = -1;
		else if ((c = rdchar(wait)) < 0) {
			if (wait && !frommac)
				continue;	/* the window size changed */
			held = 0;
			return (-1);
		}
		if (c == CTL('C') || intr) {
			intr = 0;
			wait = 0;
			continue;
		}
		if (c == pend[held]) {
			if (++held == sizeof (pend) - 1) {
				held = 0;
				return (-1);
			}
			continue;
		}
		if (held) {
			give = held;
			after = c;
			continue;
		}
		if (wait)
			return (c);
	}
}

/*
 * Return the next byte of the text being pasted, or -1 at its end, for
 * a caller that got K_PASTE.  The text is recorded with the command's
 * keys, so that . can repeat it, and with the keys of a macro that is
 * being recorded.
 */
int
t_paste(void)
{
	register int c = pbyte();

	rec_key(c < 0 ? K_PEND : c);
	if (typed)
		m_rec(c < 0 ? K_PEND : c);
	return (c);
}

/*
 * Return the next key.  Before text that is pasted comes K_PASTE, if
 * paste says that the caller takes such text: it then reads the text
 * with t_paste.  For any other caller the text is thrown away and no
 * key is returned.
 *
 * No key is read from the terminal while a macro runs, so the interrupt
 * key does not come as a key then, only as its signal.  It stops the
 * macro, and is returned as the key it is.
 */
int
getk(int paste)
{
	register int k;

	if (ungot >= 0) {
		k = ungot;
		ungot = -1;
		return (k);
	}
	if (intr && m_running()) {
		intr = 0;
		m_stop();
		nstuff = stuffpos = 0;
		pstuffed = frommac = 0;
		k = CTL('C');
	} else if ((pstuffed = stuffpos < nstuff) != 0)
		k = stuffbuf[stuffpos++];
	else {
		frommac = m_running();
		k = readkey();
	}
	typed = !pstuffed && !frommac;
	if (k == K_PASTE && !paste) {
		while (pbyte() >= 0)
			;
		t_bell();
		return (K_NONE);
	}
	if (k != K_NONE) {
		quoted = !quoted && k == CTL('V');
		rec_key(k);
		if (typed)
			m_rec(k);
	}
	return (k);
}

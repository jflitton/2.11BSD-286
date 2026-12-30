/*
 * ve [-R] [+line] [file ...], ve [-R] -t tag: a screen editor in the
 * style of vim.
 *
 * Written for this port (README.286).  It works on a terminal of
 * any size and on a file of almost any length.  The text is kept
 * outside the program's data segment, partly in memory and partly in a
 * file (text.c).  ve has the most used part of vim: the modes; the
 * normal mode commands with their counts, operators, motions and text
 * objects; the visual modes; registers; undo and redo of the last
 * NUNDO changes; and the colon commands.  ve(1) lists them.
 */
#include <sys/param.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdarg.h>
#include "ve.h"

struct text buf;
struct pos cur = { 1, 0 };
int	wantcol;
int	mode;
struct pos vstart;
char	fname[MAXPATHLEN];
char	altname[MAXPATHLEN];
long	altline;
int	modified;
int	readonly;
char	lbuf[LINEMAX + 2];
char	lbuf2[LINEMAX + 2];
struct pos marks[NMARK];
struct reg regs[NREG];
int	o_number, o_ic, o_ai, o_ts = 8, o_sw = 8, o_et, o_ws = 1, o_list;
char	**files;
int	nfiles, filen;

int	gone;
int	active;
static char	mbuf[LINEMAX + 200];

/*
 * Show a message on the last row until the next key.
 */
void
msg(char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	(void)vsprintf(mbuf, fmt, ap);
	va_end(ap);
	mbuf[COLMAX] = 0;
	(void)strcpy(msgbuf, mbuf);
	msgattr = 0;
}

/*
 * The same, for an error: something could not be done.  That also stops
 * a macro that is running.
 */
void
emsg(char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	(void)vsprintf(mbuf, fmt, ap);
	va_end(ap);
	mbuf[COLMAX] = 0;
	(void)strcpy(msgbuf, mbuf);
	msgattr = 1;
	m_stop();
}

/*
 * Keep the cursor inside the file and inside its line.  With ins, it
 * may sit just after the last character, where the next one would be
 * inserted.
 */
void
clampcur(int ins)
{
	register int len;

	if (cur.p_line > buf.t_lines)
		cur.p_line = buf.t_lines;
	if (cur.p_line < 1)
		cur.p_line = 1;
	len = t_len(&buf, cur.p_line);
	if (!ins && len > 0)
		len--;
	if (cur.p_col > len)
		cur.p_col = len;
	if (cur.p_col < 0)
		cur.p_col = 0;
}

/*
 * Exit.  If the user did not ask to quit (how < 0) and the file has
 * unsaved changes, write the text to NAME.save beside the file.
 */
void
quit(int how)
{
	static char save[MAXPATHLEN + 8];

	(void)signal(SIGHUP, SIG_IGN);
	(void)signal(SIGTERM, SIG_IGN);
	if (how < 0 && modified) {
		(void)sprintf(save, "%s.save", *fname ? fname : "ve");
		(void)writefile(save, 1L, buf.t_lines, 2);
	}
	t_close();
	exit(how < 0 ? 1 : how);
}

/*
 * Exit when the text cannot be reached, so there is nothing to save.
 */
void
fatal(char *why)
{
	(void)signal(SIGHUP, SIG_IGN);
	(void)signal(SIGTERM, SIG_IGN);
	if (active)
		t_close();
	(void)fprintf(stderr, "ve: %s\n", why);
	exit(1);
}

/*
 * Read the rest of the file, for a command that needs all of it.  This
 * may take a while, so tell the user what the wait is for.  Return -1
 * if it was interrupted.  The command must then not be done.
 */
int
waitload(void)
{
	if (!loading)
		return (0);
	if (active) {
		msg("Reading \"%.100s\"", fname);
		s_refresh();
		t_flush();
		msgbuf[0] = 0;
	}
	if (loaduntil(ALL) < 0) {
		emsg("Interrupted");
		return (-1);
	}
	return (0);
}

/*
 * Return whether k begins a command that can run before the whole file
 * is read.  Such a command only moves over what is already there and
 * changes nothing, or reads what it needs itself (search, ex, tags).
 */
static int
early(register int k)
{
	switch (k) {
	case 'h': case 'j': case 'k': case 'l': case ' ':
	case CTL('H'): case 0177:
	case K_UP: case K_DOWN: case K_LEFT: case K_RIGHT:
	case K_HOME: case K_END: case K_PGUP: case K_PGDN:
	case '0': case '^': case '$': case '+': case '-': case '\r':
	case '\n':
	case 'w': case 'b': case 'e': case 'W': case 'B': case 'E':
	case 'f': case 'F': case 't': case 'T': case ';': case ',':
	case 'H': case 'M': case 'L': case 'z':
	case CTL('F'): case CTL('B'): case CTL('D'): case CTL('U'):
	case CTL('E'): case CTL('Y'): case CTL('L'): case CTL('Z'):
	case '/': case '?': case 'n': case 'N': case '*': case '#':
	case ':': case 'Z': case ESC: case CTL('C'):
	case CTL(']'): case CTL('T'): case 'q': case '@':
		return (1);
	}
	return (0);
}

static void
onhup(int sig)
{
	gone = 1;
}

static void
onintr(int sig)
{
	intr = 1;
}

static void
usage(void)
{
	(void)fprintf(stderr,
	    "usage: ve [-R] [+line] [file ...]\n       ve [-R] -t tag\n");
	exit(1);
}

int
main(int argc, char **argv)
{
	register int k;
	long line = 0;
	int i, hold = 0;
	char *tag = 0;

	for (argv++, argc--; argc > 0; argv++, argc--) {
		if (argv[0][0] == '+') {
			line = argv[0][1] ? atol(argv[0] + 1) : -1;
			continue;
		}
		if (argv[0][0] != '-')
			break;
		if (strcmp(argv[0], "--") == 0) {
			argv++, argc--;
			break;
		}
		if (strcmp(argv[0], "-R") == 0)
			readonly = 1;
		else if (strcmp(argv[0], "-t") == 0 && argc > 1) {
			tag = argv[1];
			argv++, argc--;
		} else
			usage();
	}
	files = argv;
	nfiles = tag ? 0 : argc;
	t_open();
	t_init(&buf);
	for (i = 0; i < NREG; i++)
		t_init(&regs[i].r_text);
	(void)t_ins(&buf, 1L, "", 0);
	exinit();
	i = readonly;
	if (tag)
		tagjump(tag, 0);	/* the file that defines it */
	else if (nfiles)
		(void)edit(files[0]);
	readonly |= i;
	if (line) {
		(void)loaduntil(line < 0 ? ALL : line + 2L * rows);
		cur.p_line = line < 0 ? buf.t_lines : line;
		clampcur(0);
	}
	(void)signal(SIGHUP, onhup);
	(void)signal(SIGTERM, onhup);
	(void)signal(SIGINT, onintr);
	(void)siginterrupt(SIGHUP, 1);
	(void)siginterrupt(SIGTERM, 1);
	(void)siginterrupt(SIGINT, 1);
	(void)signal(SIGQUIT, SIG_IGN);
	t_raw(0);
	active = 1;
	s_init();
	for (;;) {
		if (gone)
			quit(-1);
		if (loading) {
			/* what the window may show, and as much again */
			if (!m_running())
				intr = 0;
			(void)loaduntil(cur.p_line + 2L * rows);
		}
		s_update();
		/* read the rest of the file while no key is waiting */
		while (loading && !t_pending()) {
			intr = 0;
			(void)loaduntil(buf.t_lines + 1);
			if (!loading)
				s_refresh();
		}
		/*
		 * Each command is a change of its own to undo, but all the
		 * commands of a macro are one change between them: hold
		 * says that this command is not the macro's first.
		 */
		if (!hold)
			u_begin();
		rec_start();
		m_mark();
		i = stuffed();
		k = getk(1);
		if (k != K_NONE && loading && !early(k) && waitload() < 0) {
			/* the command is given up, and so is text pasted */
			if (k == K_PASTE)
				while (t_paste() >= 0)
					;
			k = K_NONE;
		}
		if (k != K_NONE) {
			msgbuf[0] = msgattr = 0;
			changed = 0;
			/* an interrupt not yet seen is to stop a macro (getk) */
			if (t_typed())
				intr = 0;
			normal(k);
			/* drop keys a repeated command left unused */
			if (i && stuffed())
				stuff((short *)0, 0);
		}
		rec_end(changed);
		/* a macro's last command may be a . whose keys are to come */
		hold = m_running() || hold && stuffed();
		if (!hold)
			u_end();
	}
}

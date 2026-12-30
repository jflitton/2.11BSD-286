/*
 * ve: macros.  q and a letter begin recording the keys that are typed,
 * and the next q ends it.  The keys become the text of the register
 * that the letter names.  @ and the letter then types that text again,
 * as if it came from the keyboard.  Any text in a register can be run
 * this way.  So a macro can also be written in the file and yanked, or
 * put into the file, changed there, and yanked again.
 *
 * In a register, a macro is lines of keys.  A Return is typed between
 * one line and the next, and after the last line too if the register
 * holds whole lines.  A key that is not a character is kept as ESC [
 * and what a terminal sends for it after that.  The keys of a macro
 * that is running are read as a terminal's are (readkey in term.c),
 * which turns ESC [ back into the key.
 *
 * The keys being recorded, and the keys of a macro that is running,
 * are not kept as the register keeps them.  They are one run of bytes,
 * each Return a byte among them, cut into lines of MCHUNK bytes.  Where
 * a line ends means nothing.  So only one short line at a time is in
 * the program's own data, however long the macro is.
 */
#include <string.h>
#include "ve.h"

#define	NMAC	8		/* macros that can run, one from another */
#define	MCHUNK	128		/* bytes in a line of keys */

/*
 * A macro that is running.  Its keys are a copy of the register's
 * text, so the macro can change the register that it came from.
 */
struct mac {
	struct text m_keys;
	long	m_line;		/* the line of m_keys being read, */
	int	m_pos;		/*   and how many bytes of it are read */
	long	m_count;	/* times to run it again after this time */
};

static struct mac mstack[NMAC];
static int	nmac;		/* how many are running: the last is innermost */
static char	mbuf[MCHUNK + 1];	/* the innermost one's line, */
static int	mlen, mpos;	/*   its length, and the next byte of it */
static int	last = -1;	/* the register that @@ runs */

static int	recreg;		/* the register being recorded into, or 0 */
static struct text rkeys;	/* the keys so far, */
static char	rbuf[MCHUNK];	/*   and the latest of them, not yet there */
static int	rlen;
static long	rcount;		/* how many keys there are in all, */
static long	rmark;		/*   and were when the command being typed began */
static int	rbad;		/* there was no memory for some of the keys */
static int	rpaste;		/* in pasted text: 1, or 2 after a return */

/*
 * Get the line that the innermost macro is reading.
 */
static void
mload(void)
{
	register struct mac *m = &mstack[nmac - 1];

	mlen = t_get(&m->m_keys, m->m_line, mbuf);
	mpos = m->m_pos;
}

/*
 * Return whether a macro is running.  It is no longer running when its
 * last byte has been read, although the command that the byte belongs
 * to is still to be carried out.
 */
int
m_running(void)
{
	return (nmac);
}

/*
 * Return the next byte of the macro that is running, or -1 if there is
 * none.  A macro that has given its last byte is run again if it has a
 * count left, and otherwise the macro that ran it goes on.  This is
 * done here and not when the next byte is asked for.  A macro whose
 * last command runs a macro is then already over when that command is
 * carried out, so one that runs itself again as its last command can
 * do so any number of times.
 */
int
m_byte(void)
{
	register struct mac *m;
	register int c;

	if (nmac == 0)
		return (-1);
	c = mbuf[mpos++] & 0377;
	if (mpos < mlen)
		return (c);
	m = &mstack[nmac - 1];
	m->m_pos = 0;
	if (m->m_line < m->m_keys.t_lines)
		m->m_line++;
	else if (m->m_count > 0) {
		m->m_count--;
		m->m_line = 1;
	} else {
		t_free(&m->m_keys);
		if (--nmac == 0)
			return (c);
	}
	mload();
	return (c);
}

/*
 * Return the byte that m_byte will return next, or -1.
 */
int
m_peek(void)
{
	return (nmac ? mbuf[mpos] & 0377 : -1);
}

/*
 * Stop every macro that is running.  This is done when a command fails
 * (t_bell, emsg) and when the interrupt key is struck.
 */
void
m_stop(void)
{
	while (nmac > 0)
		t_free(&mstack[--nmac].m_keys);
}

/*
 * Run the text of the register that the key c names, count times.  @
 * names the register that was run last.
 */
void
m_run(int c, long count)
{
	register struct reg *r;
	register int len, o;
	struct mac *m;
	struct text t;
	long i;
	int reg;

	reg = c == '@' ? last : c == 0 ? -1 : regof(c);
	if (reg < 0) {
		t_bell();
		return;
	}
	if (nmac == NMAC) {
		emsg("Macros nested too deep");
		return;
	}
	last = reg;
	r = &regs[reg];
	t_init(&t);
	for (i = 1; i <= r->r_text.t_lines; i++) {
		len = t_get(&r->r_text, i, lbuf);
		if (i < r->r_text.t_lines || r->r_lines)
			lbuf[len++] = '\r';
		for (o = 0; o < len; o += MCHUNK)
			if (t_ins(&t, t.t_lines + 1, lbuf + o,
			    len - o > MCHUNK ? MCHUNK : len - o) < 0) {
				t_free(&t);
				emsg("%s", t_err());
				return;
			}
	}
	if (t.t_lines == 0) {
		emsg("Nothing in register");
		return;
	}
	if (nmac)
		mstack[nmac - 1].m_pos = mpos;
	m = &mstack[nmac++];
	m->m_keys = t;
	m->m_line = 1;
	m->m_pos = 0;
	m->m_count = count - 1;
	mload();
}

/*
 * Return the letter of the register being recorded into, or 0.
 */
int
m_recording(void)
{
	return (recreg ? recreg - 1 + 'a' : 0);
}

/*
 * Begin recording into the register that the letter c names.
 */
void
m_record(int c)
{
	recreg = c - 'a' + 1;
	t_init(&rkeys);
	rlen = rbad = rpaste = 0;
	rcount = rmark = 0;
}

static void
rflush(void)
{
	if (rlen && t_ins(&rkeys, rkeys.t_lines + 1, rbuf, rlen) < 0)
		rbad = 1;
	rlen = 0;
}

static void
rput(int c)
{
	if (rlen == MCHUNK)
		rflush();
	rbuf[rlen++] = c;
	rcount++;
}

/*
 * A command is about to be typed.  If it turns out to be the q that
 * ends the recording, its keys are not part of the macro (m_end).
 */
void
m_mark(void)
{
	rmark = rcount;
}

/*
 * Record the key k, which was typed, or is a byte of text that was
 * pasted.  No line of the file holds a newline or a null, so a
 * register's text must not either: it can be put into the file.  A
 * newline is recorded as a return, which does the same nearly
 * everywhere.  In pasted text a return and a newline together are one
 * line end, so the newline is left out.
 */
void
m_rec(register int k)
{
	static char *seq[] = { "A", "B", "D", "C", "H", "F", "5~", "6~", "2~",
	    "3~", "200~", "201~" };
	register char *s;

	if (recreg == 0)
		return;
	if (k >= K_UP && k <= K_PEND) {
		rput(ESC);
		rput('[');
		for (s = seq[k - K_UP]; *s; s++)
			rput(*s);
		rpaste = k == K_PASTE;
		return;
	}
	if (k > 0377 || k == 0)
		return;
	if (k == '\n') {
		if (rpaste == 2) {
			rpaste = 1;
			return;
		}
		k = '\r';
	}
	if (rpaste)
		rpaste = k == '\r' ? 2 : 1;
	rput(k);
}

/*
 * End the recording: make the keys the text of the register, a line
 * for each run of keys that a Return ends.
 */
void
m_end(void)
{
	register int i, n = 0;
	register struct reg *r = &regs[recreg];
	struct text t;
	long l;
	int len, bad;

	/* take off the keys of the command that ends the recording */
	rflush();
	for (l = rcount - rmark; l > 0 && rkeys.t_lines > 0; l -= len) {
		len = t_get(&rkeys, rkeys.t_lines, lbuf2);
		if (len > l) {
			(void)t_put(&rkeys, rkeys.t_lines, lbuf2, len - (int)l);
			break;
		}
		t_del(&rkeys, rkeys.t_lines);
	}
	recreg = 0;
	bad = rbad;
	t_init(&t);
	for (l = 1; l <= rkeys.t_lines && !bad; l++) {
		len = t_get(&rkeys, l, lbuf2);
		for (i = 0; i < len && !bad; i++)
			if (lbuf2[i] == '\r') {
				if (t_ins(&t, t.t_lines + 1, lbuf, n) < 0)
					bad = 1;
				n = 0;
			} else if (n == LINEMAX)
				bad = 2;
			else
				lbuf[n++] = lbuf2[i];
	}
	/* no keys at all leave the register empty */
	if (!bad && (n || t.t_lines) && t_ins(&t, t.t_lines + 1, lbuf, n) < 0)
		bad = 1;
	t_free(&rkeys);
	if (bad) {
		t_free(&t);
		if (bad == 2)
			emsg("Macro not saved: over %d keys with no Return",
			    LINEMAX);
		else
			emsg("%s", t_err());
		return;
	}
	t_free(&r->r_text);
	r->r_text = t;
	r->r_lines = 0;
}

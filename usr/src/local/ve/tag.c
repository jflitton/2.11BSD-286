/*
 * ve: tags.  A tags file lists names that source files define, mostly
 * functions, and ctags(1) makes it.  Each line has a name, the file the
 * name is defined in, and the place in that file, with a tab between
 * them:
 *
 *	main	main.c	/^main(argc, argv)$/
 *
 * The place is a line number, or the text of the line between / and /,
 * or between ? and ? to look for it from the end of the file.  The text
 * is not a pattern.  Only a ^ at its start and a $ at its end stand for
 * the start and the end of the line, and a \ comes before a character
 * that is otherwise the / or ? that ends it.  ctags gives no more than
 * the first 50 characters of a long line, and then there is no $.
 *
 * :tag and ^] go to where a name is defined, in whichever file that is.
 * They remember where the cursor was, and ^T and :pop go back there.
 * The lines of a tags file are sorted by name, so ve finds a name by
 * halving the part of the file that can hold it, and reads only a few
 * pieces even of a tags file for the whole system.
 */
#include <sys/param.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "ve.h"

#define	NTAG	10		/* places to go back to */
#define	TBUF	1024		/* a piece of a tags file */

static struct {
	char	ts_name[MAXPATHLEN];	/* the file, */
	struct pos ts_pos;		/*   and where the cursor was in it */
} tstack[NTAG];
static int	ntag;

static char	*tfiles[] = { "tags", "/usr/lib/tags", 0 };
static char	last[64];	/* the last name looked for */
static char	tb[TBUF + 1];
static int	tfd;
static long	tat;		/* where tb[0] is in the tags file */
static int	tn, ti;		/* bytes in tb, and how many are used */
static char	tfile[MAXPATHLEN];	/* a tag's file, */
static long	tlno;		/*   and its line number, or else */
static char	tpat[256];	/*   the text of its line, */
static int	tplen;
static int	tbol, teol;	/*   which is its start or its end, */
static int	tback;		/*   to look for from the end */

/*
 * Read the tags file from byte off.
 */
static void
tseek(long off)
{
	(void)lseek(tfd, off, L_SET);
	tat = off;
	tn = ti = 0;
}

/*
 * Return the next line of the tags file, ended by a null in place of
 * its newline, or 0 at the end of the file.  A line too long for tb is
 * left out.
 */
static char *
tline(void)
{
	register int k;
	register char *p;
	int skip = 0;

	for (;;) {
		k = nscan(tb + ti, '\n', tn - ti);
		if (ti + k < tn) {
			p = tb + ti;
			p[k] = 0;
			ti += k + 1;
			if (!skip)
				return (p);
			skip = 0;
			continue;
		}
		/* the line is not all here: read more after what there is */
		if (ti == 0 && tn == TBUF) {
			tat += tn;
			tn = 0;
			skip = 1;
		}
		nmove(tb + ti, tb, tn - ti);
		tat += ti;
		tn -= ti;
		ti = 0;
		if ((k = read(tfd, tb + tn, TBUF - tn)) <= 0) {
			if (tn == 0 || skip)
				return ((char *)0);
			tb[tn] = 0;		/* a last line with no newline */
			ti = tn;
			return (tb);
		}
		tn += k;
	}
}

/*
 * Compare name with the name at the start of the tags line s.  Return
 * less than 0 if name sorts before it, 0 if they are the same, and
 * more than 0 if name sorts after it.
 */
static int
tagcmp(register char *name, register char *s)
{
	for (; *name; name++, s++) {
		if (*s == '\t' || *s == 0)
			return (1);
		if (*name != *s)
			return ((*name & 0377) - (*s & 0377));
	}
	return (*s == '\t' || *s == 0 ? 0 : -1);
}

/*
 * Find name in the tags file tfd.  Return its line, or 0.
 */
static char *
lookup(char *name)
{
	struct stat st;
	long lo = 0, hi, mid, at;
	register char *p;

	hi = fstat(tfd, &st) < 0 ? 0 : st.st_size;
	/*
	 * The first line with this name or a later one starts somewhere
	 * from lo to hi, and a line starts at lo.  Look at the first whole
	 * line after the middle to halve that, until it is a piece small
	 * enough to read through.
	 */
	while (hi - lo > TBUF / 2) {
		mid = lo + (hi - lo) / 2;
		tseek(mid);
		if (tline() == 0 || (p = tline()) == 0)
			break;
		at = tat + (p - tb);
		if (at >= hi)
			break;
		if (tagcmp(name, p) > 0)
			lo = at;
		else
			hi = at;
	}
	tseek(lo);
	while ((p = tline()) != 0 && tat + (p - tb) <= hi)
		if (tagcmp(name, p) == 0)
			return (p);
	return ((char *)0);
}

/*
 * Take apart the tags line p, which was found in the tags file from.
 * Set tfile to the file it names, and tlno or tpat to the place.  Return
 * -1 if it is not a line of a tags file.
 */
static int
parse(register char *p, char *from)
{
	register char *a;
	register int c;
	char *f;

	if ((f = strchr(p, '\t')) == 0 || (a = strchr(f + 1, '\t')) == 0)
		return (-1);
	*a++ = 0;
	f++;
	/* a file's name is given from where its tags file is */
	tfile[0] = 0;
	if (*f != '/' && (p = strrchr(from, '/')) != 0)
		(void)strncat(tfile, from, (int)(p - from) + 1);
	if (strlen(tfile) + strlen(f) >= MAXPATHLEN)
		return (-1);
	(void)strcat(tfile, f);
	tlno = tplen = tbol = teol = tback = 0;
	if (*a >= '0' && *a <= '9') {
		tlno = atol(a);
		return (tlno > 0 ? 0 : -1);
	}
	if (*a != '/' && *a != '?')
		return (-1);
	c = *a++;
	tback = c == '?';
	if (*a == '^') {
		tbol = 1;
		a++;
	}
	for (; *a && *a != c && tplen < sizeof (tpat); a++) {
		if (*a == '\\' && a[1])
			a++;
		else if (*a == '$' && a[1] == c) {
			teol = 1;
			break;
		}
		tpat[tplen++] = *a;
	}
	return (0);
}

/*
 * Find the line of the file that tpat describes.  Return its number
 * with *col set to where in it the text starts, 0 if there is no such
 * line, or -1 if the search was interrupted.  A file that is still
 * being read is read as far as the search goes.
 */
static long
findline(int *col)
{
	long n;
	register int len;
	register char *s;

	if (tback && waitload() < 0)
		return (-1);
	for (n = tback ? buf.t_lines : 1; n >= 1; n += tback ? -1 : 1) {
		if (intr || n > buf.t_lines && loaduntil(n) < 0) {
			emsg("Interrupted");
			return (-1);
		}
		if (n > buf.t_lines)
			break;
		len = t_len(&buf, n);
		if (len < tplen || tbol && teol && len != tplen)
			continue;
		(void)t_get(&buf, n, lbuf);
		s = lbuf;
		if (tbol)
			len = tplen;		/* only at the start */
		else if (teol)
			s += len - tplen;	/* only at the end */
		for (; s + tplen <= lbuf + len; s++)
			if (memcmp(s, tpat, tplen) == 0) {
				*col = s - lbuf;
				return (n);
			}
	}
	return (0);
}

/*
 * Remember where the cursor is, to come back to.  When there are as
 * many places as there is room for, the oldest is forgotten.  A file
 * with no name cannot be come back to.
 */
static void
push(void)
{
	if (*fname == 0)
		return;
	if (ntag == NTAG) {
		nmove((char *)&tstack[1], (char *)&tstack[0],
		    (NTAG - 1) * sizeof (tstack[0]));
		ntag--;
	}
	(void)strcpy(tstack[ntag].ts_name, fname);
	tstack[ntag].ts_pos = cur;
	ntag++;
}

/*
 * Go to where name is defined: :tag and ^].  With no name, go to the
 * last one again.  If that is in another file and this one has unsaved
 * changes, do it only with force.
 */
void
tagjump(char *name, int force)
{
	register char *p = 0;
	register int i;
	int have = 0, col = 0;
	long n;

	for (i = 0; name[i] && name[i] != ' ' && name[i] != '\t'; i++)
		;
	if (i >= sizeof (last))
		i = sizeof (last) - 1;
	if (i) {
		memcpy(last, name, i);
		last[i] = 0;
	}
	if (last[0] == 0) {
		emsg("No tag name given");
		return;
	}
	for (i = 0; tfiles[i] && p == 0; i++) {
		if ((tfd = open(tfiles[i], O_RDONLY, 0)) < 0)
			continue;
		have = 1;
		if ((p = lookup(last)) != 0 && parse(p, tfiles[i]) < 0) {
			(void)close(tfd);
			emsg("%.40s: Bad line in the tags file %.60s", last,
			    tfiles[i]);
			return;
		}
		(void)close(tfd);
	}
	if (p == 0) {
		if (have)
			emsg("%.40s: No such tag", last);
		else
			emsg("No tags file (ctags makes one)");
		return;
	}
	if (strcmp(tfile, fname) != 0) {
		if (!force && modified) {
			emsg("No write since last change (:ta! overrides)");
			return;
		}
		if (access(tfile, R_OK) < 0) {
			emsg("%.100s: %s", tfile, strerror(errno));
			return;
		}
		push();
		(void)edit(tfile);
	} else {
		push();
		setpcmark();
	}
	if (tlno) {
		(void)loaduntil(tlno + 2L * rows);
		cur.p_line = tlno > buf.t_lines ? buf.t_lines : tlno;
		cur.p_col = firstnb(cur.p_line);
		return;
	}
	if ((n = findline(&col)) > 0) {
		cur.p_line = n;
		cur.p_col = col;
	} else if (n == 0)
		emsg("%.40s: its line is not in %.60s (the tags file is old)",
		    last, tfile);
}

/*
 * Go back to where the cursor was before the last :tag or ^] that has
 * not been gone back from: ^T and :pop.
 */
void
tagpop(int force)
{
	register struct pos *p;

	if (ntag == 0) {
		emsg("No tag to go back from");
		return;
	}
	p = &tstack[ntag - 1].ts_pos;
	if (strcmp(tstack[ntag - 1].ts_name, fname) != 0) {
		if (!force && modified) {
			emsg("No write since last change (:pop! overrides)");
			return;
		}
		(void)edit(tstack[ntag - 1].ts_name);
		(void)loaduntil(p->p_line + 2L * rows);
	} else
		setpcmark();
	cur = *p;
	ntag--;
	clampcur(0);
}

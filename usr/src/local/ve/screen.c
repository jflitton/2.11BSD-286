/*
 * ve: the screen.  ve keeps a copy of what the terminal shows: one byte
 * per cell for the character, and another for whether it is in
 * standout.  Each is in a segment of its own, so the window can be of
 * any size.  To show the file, each row is built as it should look and
 * compared with the copy.  Only what differs is written to the
 * terminal.  When lines are inserted or deleted, or the window moves a
 * little over the file, the terminal is told to scroll what it shows.
 * Then only the few rows that came free need to be drawn.
 *
 * Long lines are not folded: the window scrolls sideways over the file
 * to keep the cursor in sight.  The last row shows messages, the mode,
 * and the cursor's position in the file.
 */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <segment.h>
#include "ve.h"

long	topline = 1;		/* the line on the first row */
int	leftcol;		/* the column at the left edge */
char	msgbuf[COLMAX + 1];	/* the message on the last row */
int	msgattr;		/* and whether it stands out */

static char __far *scrt, __far *scra;	/* the copy: characters, standout */
static long	scrsize;
static char	dirty[ROWMAX];	/* rows to redraw */
static long	scrtop = 1;	/* the line on the copy's first row */
static int	scrleft;
static int	scrnw;		/* how wide the line numbers were */
static int	clearfirst = 1;
static int	stale;		/* a key's work is not on the terminal yet */
static long	pend_at;	/* lines inserted or deleted since the */
static long	pend_n;		/*   screen was last drawn: where, how many */
static int	pend;		/* 0 none, 1 one run, 2 too many to track */
static char	nt[COLMAX + 1], na[COLMAX + 1], ot[COLMAX + 1], oa[COLMAX + 1];

int
s_textrows(void)
{
	return (rows - 1);
}

/*
 * Set up a new screen, or one of a new size.
 */
void
s_init(void)
{
	long size = (long)rows * cols;

	if (scrt == 0) {
		scrt = (char __far *)segalloc(size);
		scra = (char __far *)segalloc(size);
		if (scrt == 0 || scra == 0) {
			t_cooked();
			(void)write(2, "ve: no memory for the screen\n", 29);
			exit(1);
		}
	} else if (size > scrsize) {
		if (segsize(scrt, size) < 0 || segsize(scra, size) < 0)
			quit(-1);
	}
	if (size > scrsize)
		scrsize = size;
	s_all();
}

/*
 * Redraw everything, on a cleared terminal.
 */
void
s_all(void)
{
	clearfirst = 1;
	pend = 0;
	stale = 0;
}

/*
 * Rows to redraw are named by their places on the terminal's screen as
 * it is now.  While inserted or deleted lines are still waiting to be
 * shown there, a line below them is still on its old row.
 */
void
s_line(long n)
{
	if (pend == 1 && n >= pend_at) {
		if (pend_n > 0 && n < pend_at + pend_n)
			return;		/* a new line: it will be drawn */
		n -= pend_n;
	}
	if (n >= scrtop && n < scrtop + s_textrows())
		dirty[(int)(n - scrtop)] = 1;
}

/*
 * Lines a to b look different though their text is the same: the visual
 * area has moved over them.  Redraw those of them that the terminal
 * shows.
 */
void
s_lines(long a, long b)
{
	register int r, tr = s_textrows();
	long n;

	if (pend != 1) {
		if (a < scrtop)
			a = scrtop;
		if (b > scrtop + tr - 1)
			b = scrtop + tr - 1;
		for (; a <= b; a++)
			dirty[(int)(a - scrtop)] = 1;
		return;
	}
	/* find the line that each row will show, as s_line does */
	for (r = 0; r < tr; r++) {
		n = scrtop + r;
		if (n >= pend_at) {
			if (pend_n < 0 && n < pend_at - pend_n)
				continue;	/* a deleted line: the row goes */
			n += pend_n;
		}
		if (n >= a && n <= b)
			dirty[r] = 1;
	}
}

void
s_from(long n)
{
	register int r;

	if (pend == 1) {
		if (pend_at < n)
			n = pend_at;
		pend = 2;
	}
	if (n >= scrtop + s_textrows())
		return;
	for (r = n <= scrtop ? 0 : (int)(n - scrtop); r < s_textrows(); r++)
		dirty[r] = 1;
}

/*
 * n lines were inserted before line at, or, if n is negative, that many
 * were deleted starting at line at.  One run of either is remembered,
 * to be done on the terminal in the same way as in the file.  If there
 * is more than that, everything from there down is redrawn.
 */
void
s_shift(long at, long n)
{
	if (at >= scrtop + s_textrows())
		return;
	if (pend == 0 && at >= scrtop) {
		pend = 1;
		pend_at = at;
		pend_n = n;
	} else if (pend == 1 && n > 0 && pend_n > 0 && at >= pend_at &&
	    at <= pend_at + pend_n)
		pend_n += n;
	else if (pend == 1 && n < 0 && pend_n < 0 && at == pend_at)
		pend_n += n;
	else
		s_from(at);
}

/*
 * Return the screen column of byte n of the line s, counting from 0 and
 * ignoring any sideways scroll.  A tab goes to the next tab stop, and a
 * control character is two columns wide.
 */
int
dispcol(char *s, int n)
{
	register int c, col = 0;

	while (n-- > 0 && (c = *s++ & 0377) != 0) {
		if (c == '\t' && !o_list)
			col += o_ts - col % o_ts;
		else if (c < ' ' || c == 0177)
			col += 2;
		else
			col++;
	}
	return (col);
}

/*
 * Return the byte of the line s, len bytes long, that is at column col,
 * or the last one before it.
 */
int
colofdisp(char *s, int len, int col)
{
	register int n, c, w, at = 0;

	for (n = 0; n < len; n++) {
		c = s[n] & 0377;
		if (c == '\t' && !o_list)
			w = o_ts - at % o_ts;
		else if (c < ' ' || c == 0177)
			w = 2;
		else
			w = 1;
		if (at + w > col)
			break;
		at += w;
	}
	return (n);
}

/*
 * How wide the line numbers are, when they are shown.
 */
static int
numwidth(void)
{
	register int w = 3;
	long n;

	if (!o_number)
		return (0);
	for (n = buf.t_lines; n >= 1000; n /= 10)
		w++;
	return (w + 1);
}

/*
 * Is byte col of line n in the visual area?
 */
static int
invisual(long n, int col, struct pos *a, struct pos *b)
{
	if (n < a->p_line || n > b->p_line)
		return (0);
	if (mode == M_VLINE)
		return (1);
	if (n == a->p_line && col < a->p_col)
		return (0);
	if (n == b->p_line && col > b->p_col)
		return (0);
	return (1);
}

/*
 * Build row r as it should look, in nt and na.
 */
static void
mkrow(int r)
{
	register int c, col, w;
	register char *s;
	long n = topline + r;
	int nw, len, i, at, hl, vis;
	struct pos *a, *b;

	memset(nt, ' ', cols);
	memset(na, 0, cols);
	if (n > buf.t_lines) {
		nt[0] = '~';
		return;
	}
	nw = numwidth();
	if (nw) {
		(void)sprintf(ot, "%*ld ", nw - 1, n);
		memcpy(nt, ot, nw < cols ? nw : cols);
	}
	vis = mode == M_VISUAL || mode == M_VLINE;
	if (vis) {
		if (vstart.p_line < cur.p_line || vstart.p_line == cur.p_line &&
		    vstart.p_col <= cur.p_col) {
			a = &vstart;
			b = &cur;
		} else {
			a = &cur;
			b = &vstart;
		}
	}
	len = t_get(&buf, n, lbuf2);
	s = lbuf2;
	col = 0;
	for (i = 0; i <= len; i++) {
		c = i < len ? s[i] & 0377 : o_list ? '$' : ' ';
		hl = vis && invisual(n, i, a, b) && (i < len || len == 0 ||
		    mode == M_VLINE && i == len);
		if (i == len && !o_list && !hl)
			break;
		if (i < len && c == '\t' && !o_list)
			w = o_ts - col % o_ts;
		else if (i < len && (c < ' ' || c == 0177))
			w = 2;
		else
			w = 1;
		for (; w > 0; w--, col++) {
			at = col - leftcol + nw;
			if (at < nw)
				continue;
			if (at >= cols)
				return;
			if (i < len && c == '\t' && !o_list)
				nt[at] = ' ';
			else if (i < len && (c < ' ' || c == 0177))
				nt[at] = w == 2 ? '^' : c == 0177 ? '?' : c + '@';
			else
				nt[at] = c;
			na[at] = hl;
		}
		if (i == len)
			break;
	}
}

/*
 * Build the last row: the message if there is one, or else the mode,
 * and at the right the cursor's position.
 */
static void
mkstatus(void)
{
	char ruler[40];
	register int n, len;
	long last;
	char *m;

	memset(nt, ' ', cols);
	memset(na, 0, cols);
	m = msgbuf;
	if (*m == 0) {
		switch (mode) {
		case M_INSERT:
			m = "-- INSERT --";
			break;
		case M_REPLACE:
			m = "-- REPLACE --";
			break;
		case M_VISUAL:
			m = "-- VISUAL --";
			break;
		case M_VLINE:
			m = "-- VISUAL LINE --";
			break;
		}
		if (m_recording()) {
			/* after the mode: which macro is being recorded */
			(void)sprintf(ruler, "%s%srecording @%c", m,
			    *m ? " " : "", m_recording());
			m = ruler;
		}
	}
	len = strlen(m);
	if (len > cols - 1)
		len = cols - 1;
	memcpy(nt, m, len);
	if (m == msgbuf && msgattr)
		memset(na, 1, len);
	if (cols < 40 || len > cols - 20)
		return;
	(void)t_get(&buf, cur.p_line, lbuf2);
	n = dispcol(lbuf2, cur.p_col) + 1;
	last = topline + s_textrows() - 1;
	if (topline <= 1 && last >= buf.t_lines && !loading)
		m = "All";
	else if (topline <= 1)
		m = "Top";
	else if (loading)
		m = "...";		/* the length is not known yet */
	else if (last >= buf.t_lines)
		m = "Bot";
	else {
		(void)sprintf(ot, "%d%%", (int)(topline * 100 / buf.t_lines));
		m = ot;
	}
	if (n == cur.p_col + 1)
		(void)sprintf(ruler, "%ld,%d", cur.p_line, n);
	else
		(void)sprintf(ruler, "%ld,%d-%d", cur.p_line, cur.p_col + 1, n);
	for (len = strlen(ruler); len < 13; len++)
		ruler[len] = ' ';
	(void)sprintf(ruler + len, " %s", m);
	len = strlen(ruler);
	memcpy(nt + cols - 19, ruler, len > 18 ? 18 : len);
}

/*
 * Make the terminal's row r show what nt and na hold.  Write the cells
 * that differ from the copy, and clear to the end of the row where that
 * writes less.  The very last cell on the screen is never written,
 * because some terminals scroll the whole screen up when it is.
 */
static void
putrow(int r)
{
	register int i, a, b;
	int nend, oend, width = cols;
	char __far *pt = scrt + (unsigned)r * (unsigned)cols;
	char __far *pa = scra + (unsigned)r * (unsigned)cols;

	if (r == rows - 1)
		width--;
	fcopy(pt, (char __far *)ot, cols);
	fcopy(pa, (char __far *)oa, cols);
	for (a = 0; a < width && nt[a] == ot[a] && na[a] == oa[a]; a++)
		;
	if (a == width)
		return;
	for (b = width - 1; b > a && nt[b] == ot[b] && na[b] == oa[b]; b--)
		;
	for (nend = width; nend > 0 && nt[nend - 1] == ' ' && !na[nend - 1];
	    nend--)
		;
	for (oend = width; oend > 0 && ot[oend - 1] == ' ' && !oa[oend - 1];
	    oend--)
		;
	if (oend > nend && b >= nend) {
		/* the end of the row becomes blank */
		if (a < nend) {
			t_move(r, a);
			for (i = a; i < nend; i++) {
				t_attr(na[i]);
				t_putc(nt[i]);
			}
			t_move(r, nend);
		} else
			t_move(r, a > nend ? nend : a);
		t_clreol();
	} else {
		t_move(r, a);
		for (i = a; i <= b; i++) {
			t_attr(na[i]);
			t_putc(nt[i]);
		}
	}
	fcopy((char __far *)nt, pt, cols);
	fcopy((char __far *)na, pa, cols);
}

/*
 * Scroll rows top to bot of the terminal and of the copy up n rows, or
 * down if n is negative.  Return 0 if the terminal cannot.
 */
static int
scroll(int top, int bot, int n)
{
	register int r;
	unsigned w = cols;
	int k = n < 0 ? -n : n;

	if (k > bot - top || !t_scroll(top, bot, n))
		return (0);
	memset(nt, ' ', cols);
	memset(na, 0, cols);
	if (n > 0) {
		fmove(scrt + (top + k) * w, scrt + top * w, (bot - top + 1 - k) * w);
		fmove(scra + (top + k) * w, scra + top * w, (bot - top + 1 - k) * w);
		for (r = top; r <= bot; r++) {
			dirty[r] = r + k <= bot ? dirty[r + k] : 1;
			if (r + k > bot) {
				fcopy((char __far *)nt, scrt + r * w, w);
				fcopy((char __far *)na, scra + r * w, w);
			}
		}
	} else {
		fmove(scrt + top * w, scrt + (top + k) * w, (bot - top + 1 - k) * w);
		fmove(scra + top * w, scra + (top + k) * w, (bot - top + 1 - k) * w);
		for (r = bot; r >= top; r--) {
			dirty[r] = r - k >= top ? dirty[r - k] : 1;
			if (r - k < top) {
				fcopy((char __far *)nt, scrt + r * w, w);
				fcopy((char __far *)na, scra + r * w, w);
			}
		}
	}
	return (1);
}

/*
 * Move the window over the file so that the cursor is in it.
 */
void
s_scrollto(void)
{
	register int n, w;
	int tr = s_textrows(), far;

	/* scroll for a short move, and center the cursor for a far one */
	far = 0;
	if (cur.p_line < topline) {
		if (topline - cur.p_line >= tr)
			far = 1;
		else
			topline = cur.p_line;
	} else if (cur.p_line >= topline + tr) {
		if (cur.p_line - (topline + tr) >= tr)
			far = 1;
		else
			topline = cur.p_line - tr + 1;
	}
	if (far) {
		topline = cur.p_line - tr / 2;
		if (topline > buf.t_lines - tr + 1)
			topline = buf.t_lines - tr + 1;	/* no empty rows */
	}
	if (topline > buf.t_lines)
		topline = buf.t_lines;
	if (topline < 1)
		topline = 1;
	(void)t_get(&buf, cur.p_line, lbuf2);
	n = dispcol(lbuf2, cur.p_col);
	w = cols - numwidth();
	if (w < 2)
		w = 2;
	if (n < leftcol)
		leftcol = n < w / 2 ? 0 : n - w / 2;
	else if (n >= leftcol + w - 1)
		leftcol = n - w / 2;
}

/*
 * Bring the terminal up to date with the file, and put the terminal's
 * cursor where the editor's cursor is.
 */
void
s_refresh(void)
{
	register int r;
	int tr = s_textrows(), k;
	long d;

	stale = 0;
	if (resized) {
		resized = 0;
		t_size();
		s_init();
		tr = s_textrows();
	}
	s_scrollto();
	if (clearfirst) {
		clearfirst = 0;
		t_clear();
		memset(nt, ' ', cols);
		memset(na, 0, cols);
		for (r = 0; r < rows; r++) {
			fcopy((char __far *)nt, scrt + (unsigned)r * (unsigned)cols, cols);
			fcopy((char __far *)na, scra + (unsigned)r * (unsigned)cols, cols);
			dirty[r] = 1;
		}
		scrtop = topline;
		scrleft = leftcol;
		pend = 0;
	}
	/* lines inserted or deleted */
	if (pend == 1) {
		pend = 0;
		d = pend_at - scrtop;
		k = pend_n > tr ? tr : pend_n < -tr ? -tr : (int)pend_n;
		if (!scroll((int)d, tr - 1, -k))
			s_from(pend_at);
		else
			for (r = (int)d; r < tr && r < d + k; r++)
				dirty[r] = 1;
	}
	pend = 0;
	if (numwidth() != scrnw) {
		scrnw = numwidth();
		s_from(scrtop);
	}
	if (leftcol != scrleft) {
		scrleft = leftcol;
		for (r = 0; r < tr; r++)
			dirty[r] = 1;
	}
	/*
	 * The window has moved over the file.  Scroll the terminal only
	 * when that keeps at least half of the rows.  A longer move, such
	 * as a page, is redrawn: scrolling it a line at a time and then
	 * drawing nearly every row anyway is slower and looks worse.
	 */
	if ((d = topline - scrtop) != 0) {
		if (d > tr / 2 || d < -(tr / 2) || !scroll(0, tr - 1, (int)d))
			for (r = 0; r < tr; r++)
				dirty[r] = 1;
		scrtop = topline;
	}
	for (r = 0; r < tr; r++)
		if (dirty[r]) {
			dirty[r] = 0;
			mkrow(r);
			putrow(r);
		}
	mkstatus();
	putrow(rows - 1);
	t_attr(0);
	(void)t_get(&buf, cur.p_line, lbuf2);
	t_move((int)(cur.p_line - topline),
	    dispcol(lbuf2, cur.p_col) - leftcol + numwidth());
	t_flush();
}

/*
 * A key is about to be read, at the start of a command or in insert
 * mode.  Bring the terminal up to date first, unless the key is already
 * here.  Then keys are coming faster than ve shows what they do, as
 * when text is pasted or a key is held down, and drawing the screen for
 * each of them would only put ve further behind.  The window still
 * moves over the file to follow the cursor, as it would have, because
 * commands such as H and ^F go by where the window is.  The terminal is
 * brought up to date when the keys that are here have been used.  A
 * message is always shown, except one from a command of a macro that
 * has more commands to come: a macro that is run many times would draw
 * the screen as many times.  The message of an error is shown, because
 * the error stops the macro.
 */
void
s_update(void)
{
	if (stuffed())
		return;		/* . is repeating a change: draw it whole */
	if (!t_ahead() || msgbuf[0] && !m_running() || resized) {
		s_refresh();
		return;
	}
	s_scrollto();
	stale = 1;
}

/*
 * A key is about to be read in the middle of a command.  If ve must
 * wait for it, and the terminal does not yet show what the keys before
 * it did (s_update), bring the terminal up to date now.
 */
void
s_catchup(void)
{
	if (stale && !t_ahead())
		s_refresh();
}

/*
 * Read a line typed on the last row after the prompt character c, for
 * a command or a search.  Put it in line, which holds max bytes.  What
 * is in line at the start is shown as already typed.  Return the
 * length, or -1 if the user gave up with ESC or by erasing c itself.
 */
#define	NHIST	8
#define	HISTLEN	80
static char	hist[NHIST][HISTLEN];
static int	nhist;

int
s_prompt(int c, char *line, int max)
{
	register int n, k;
	int h = nhist, first, w, i;

	n = strlen(line);
	for (;;) {
		s_catchup();
		/* show the end of it, if it is longer than the row */
		w = cols - 2;
		first = n > w ? n - w : 0;
		memset(nt, ' ', cols);
		memset(na, 0, cols);
		nt[0] = c;
		for (i = first; i < n; i++)
			nt[1 + i - first] = line[i] < ' ' ? '?' : line[i];
		putrow(rows - 1);
		t_attr(0);
		t_move(rows - 1, 1 + n - first);
		k = getk(1);
		switch (k) {
		case K_NONE:
			if (resized)
				s_refresh();
			continue;
		case K_PASTE:
			/*
			 * Pasted text: its first line, and not the newline
			 * after it, so that pasting never runs a command.
			 */
			i = 0;
			while ((k = t_paste()) >= 0) {
				if (k == '\r' || k == '\n')
					i = 1;
				if (!i && k != 0 && n < max - 1)
					line[n++] = k;
			}
			continue;
		case ESC:
		case CTL('C'):
			return (-1);
		case '\r':
		case '\n':
			line[n] = 0;
			if (n && n < HISTLEN - 1) {
				hist[nhist % NHIST][0] = c;
				(void)strcpy(hist[nhist % NHIST] + 1, line);
				nhist++;
			}
			return (n);
		case CTL('H'):
		case 0177:
			if (n == 0)
				return (-1);
			n--;
			continue;
		case CTL('U'):
			n = 0;
			continue;
		case CTL('W'):
			while (n && line[n - 1] == ' ')
				n--;
			while (n && line[n - 1] != ' ')
				n--;
			continue;
		case K_UP:
		case K_DOWN:
			/* earlier lines typed after the same character */
			i = h;
			for (;;) {
				i += k == K_UP ? -1 : 1;
				if (i < 0 || i < nhist - NHIST || i >= nhist)
					break;
				if (hist[i % NHIST][0] == c) {
					h = i;
					(void)strcpy(line, hist[i % NHIST] + 1);
					n = strlen(line);
					break;
				}
			}
			continue;
		case CTL('V'):
			k = getkey();
			break;
		}
		if (k > 0377 || k == 0 || n >= max - 1)
			continue;
		line[n++] = k;
	}
}

/*
 * Something was written over the screen.  Wait for a key, then redraw
 * the screen.
 */
void
s_wait(void)
{
	t_attr(1);
	t_puts("[Press a key to continue]");
	t_attr(0);
	t_flush();
	while (getkey() == K_NONE)
		;
	s_all();
}

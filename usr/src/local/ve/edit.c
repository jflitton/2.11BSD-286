/*
 * ve: changing the file, and undoing changes.  Every change to the file
 * inserts a line, deletes a line or replaces a line.  Each one goes
 * through b_ins, b_del or b_put here, or, for many lines at once,
 * through b_dels or b_copy.  These update what depends on the change:
 * the screen, the marks, and the record needed to undo it.
 *
 * The undo record for a command is one run of lines: where it starts,
 * how many lines it has now, and the lines that were there before.  The
 * command's first change starts the run.  A later change outside the
 * run extends it that far, taking in the lines between, which are the
 * same before and after.  To undo, the run in the file and the old
 * lines in the record are exchanged.  The lines move from the one to
 * the other, as whole blocks when there are many (t_take in text.c), so
 * it needs almost no extra memory.  The record then holds what is
 * needed to redo the change.  So the records form a stack: those that
 * can be undone sit below those that can be redone.
 *
 * All the commands of a macro have one record between them, so one u
 * undoes what the macro did (main.c).
 */
#include <string.h>
#include "ve.h"

int	changed;

struct undo {
	long	u_at;		/* the first line of the run */
	long	u_new;		/* how many lines it has in the file */
	struct text u_old;	/* the lines that were there before */
	struct pos u_cur;	/* where the cursor was */
};

static struct undo ustack[NUNDO];
static int	nu;		/* ustack[0] to [nu - 1] can be undone, */
static int	nr;		/*   and the nr after them can be redone */
static struct undo now;		/* the current command's record */
static int	open;		/* it has changed something */
static int	lost;		/* and there was no memory to record it */

void
u_clear(void)
{
	register int i;

	for (i = 0; i < nu + nr; i++)
		t_free(&ustack[i].u_old);
	nu = nr = 0;
	if (open)
		t_free(&now.u_old);
	open = 0;
}

void
u_begin(void)
{
	open = lost = 0;
	now.u_cur = cur;
}

void
u_end(void)
{
	register int i;

	if (lost && !msgattr)
		emsg("No room to save that change: can't undo it");
	if (!open)
		return;
	open = 0;
	for (i = nu; i < nu + nr; i++)
		t_free(&ustack[i].u_old);
	nr = 0;
	if (nu == NUNDO) {
		t_free(&ustack[0].u_old);
		for (i = 1; i < NUNDO; i++)
			ustack[i - 1] = ustack[i];
		nu--;
	}
	ustack[nu++] = now;
}

/*
 * Line n is about to be changed or deleted, or, with ins, a line is
 * about to be inserted before it.  Extend the run to cover it.
 */
static void
cover(long n, int ins)
{
	long cnt, last;

	if (lost)
		return;
	if (!open) {
		open = 1;
		t_init(&now.u_old);
		now.u_at = n;
		now.u_new = 0;
		if (ins)
			return;
	}
	if (n < now.u_at) {
		cnt = now.u_at - n;
		if (t_copy(&now.u_old, 1L, &buf, n, cnt) < 0)
			goto nomem;
		now.u_at = n;
		now.u_new += cnt;
	}
	last = ins ? n - 1 : n;
	if (last >= now.u_at + now.u_new) {
		cnt = last - (now.u_at + now.u_new) + 1;
		if (t_copy(&now.u_old, now.u_old.t_lines + 1, &buf,
		    now.u_at + now.u_new, cnt) < 0)
			goto nomem;
		now.u_new += cnt;
	}
	return;
nomem:
	/* make the change anyway, but nothing can be undone now */
	u_clear();
	lost = 1;
}

/*
 * Insert the len bytes at s as a new line n, before the current line n.
 */
int
b_ins(long n, char *s, int len)
{
	register int i;

	if (len > LINEMAX) {
		emsg("Line too long");
		return (-1);
	}
	cover(n, 1);
	if (t_ins(&buf, n, s, len) < 0) {
		emsg("%s", t_err());
		return (-1);
	}
	if (open)
		now.u_new++;
	for (i = 0; i < NMARK; i++)
		if (marks[i].p_line >= n)
			marks[i].p_line++;
	s_shift(n, 1L);
	modified = changed = 1;
	return (0);
}

/*
 * Delete line n.  The file always has at least one line, so deleting
 * the only line empties it instead.
 */
void
b_del(long n)
{
	register int i;

	if (n < 1 || n > buf.t_lines)
		return;
	if (buf.t_lines == 1) {
		(void)b_put(1L, "", 0);
		return;
	}
	cover(n, 0);
	t_del(&buf, n);
	if (open)
		now.u_new--;
	for (i = 0; i < NMARK; i++)
		if (marks[i].p_line == n)
			marks[i].p_line = 0;
		else if (marks[i].p_line > n)
			marks[i].p_line--;
	s_shift(n, -1L);
	modified = changed = 1;
}

/*
 * Delete count lines, starting at line n.  This is the same as b_del
 * for each of them, but many lines go as whole blocks (t_take, t_cut).
 * When they are the command's first change, the lines themselves
 * become the record of what was there: they move out of the file and
 * into the record, and are not copied.
 */
void
b_dels(long n, long count)
{
	register int i;
	long m = 0;

	if (n < 1 || n > buf.t_lines || count < 1)
		return;
	if (count > buf.t_lines - n + 1)
		count = buf.t_lines - n + 1;
	if (count == buf.t_lines) {
		/* the file keeps its last line, which is emptied */
		b_dels(1L, count - 1);
		b_del(1L);
		return;
	}
	if (!open && !lost) {
		open = 1;
		t_init(&now.u_old);
		now.u_at = n;
		now.u_new = 0;
		m = t_take(&now.u_old, 1L, &buf, n, count);
	}
	if (m < count) {
		cover(n, 0);
		cover(n + count - m - 1, 0);
		t_cut(&buf, n, count - m);
		if (open)
			now.u_new -= count - m;
	}
	for (i = 0; i < NMARK; i++)
		if (marks[i].p_line >= n + count)
			marks[i].p_line -= count;
		else if (marks[i].p_line >= n)
			marks[i].p_line = 0;
	s_shift(n, -count);
	modified = changed = 1;
}

/*
 * Insert copies of count lines, starting at line first of the text
 * from, as new lines before the current line at.  from may be the file
 * itself.  Return -1 if memory ran out: the lines copied until then
 * stay in.
 */
int
b_copy(long at, struct text *from, long first, long count)
{
	register int i, r;
	long n = buf.t_lines;

	if (count < 1)
		return (0);
	cover(at, 1);
	r = t_copy(&buf, at, from, first, count);
	if ((n = buf.t_lines - n) > 0) {
		if (open)
			now.u_new += n;
		for (i = 0; i < NMARK; i++)
			if (marks[i].p_line >= at)
				marks[i].p_line += n;
		s_shift(at, n);
		modified = changed = 1;
	}
	if (r < 0)
		emsg("%s", t_err());
	return (r);
}

/*
 * Replace line n with the len bytes at s.
 */
int
b_put(long n, char *s, int len)
{
	if (len > LINEMAX) {
		emsg("Line too long");
		return (-1);
	}
	cover(n, 0);
	if (t_put(&buf, n, s, len) < 0) {
		emsg("%s", t_err());
		return (-1);
	}
	s_line(n);
	modified = changed = 1;
	return (0);
}

/*
 * Exchange the lines in an undo record with the run in the file.  The
 * lines move (t_take), so no more memory is needed than before, give
 * or take a block.
 */
static int
swap(register struct undo *u)
{
	struct text t;
	long oldn = u->u_old.t_lines, i, n;
	struct pos c;
	int bad;

	t_init(&t);
	bad = t_take(&t, 1L, &buf, u->u_at, u->u_new) < u->u_new;
	if (!bad && (i = t_take(&buf, u->u_at, &u->u_old, 1L, oldn)) < oldn) {
		/* put back the lines that did move */
		(void)t_take(&u->u_old, 1L, &buf, u->u_at, i);
		bad = 1;
	}
	if (bad) {
		(void)t_take(&buf, u->u_at, &t, 1L, t.t_lines);
		t_free(&t);
		emsg("%s", t_err());
		return (-1);
	}
	for (i = 0; i < NMARK; i++) {
		n = marks[i].p_line;
		if (n >= u->u_at + u->u_new)
			marks[i].p_line = n + oldn - u->u_new;
		else if (n >= u->u_at + oldn)
			marks[i].p_line = 0;
	}
	u->u_old = t;
	u->u_new = oldn;
	if (buf.t_lines == 0)
		(void)t_ins(&buf, 1L, "", 0);
	c = cur;
	cur = u->u_cur;
	u->u_cur = c;
	clampcur(0);
	s_from(u->u_at);
	modified = 1;
	return (0);
}

/*
 * An undo or a redo is about to be done.  If the record is open and yet
 * the current command has changed nothing, then earlier commands of a
 * macro that is running made the changes.  They are undone as far as
 * they have got, as one change: close their record.
 */
static void
split(void)
{
	if (open && !changed) {
		u_end();
		u_begin();
	}
}

void
undo(void)
{
	split();
	if (open)
		emsg("Can't undo in the middle of a change");
	else if (nu == 0)
		msg("Already at the oldest change");
	else if (swap(&ustack[nu - 1]) == 0) {
		nu--;
		nr++;
	}
}

void
redo_change(void)
{
	split();
	if (open)
		emsg("Can't undo in the middle of a change");
	else if (nr == 0)
		msg("Already at the newest change");
	else if (swap(&ustack[nu]) == 0) {
		nu++;
		nr--;
	}
}

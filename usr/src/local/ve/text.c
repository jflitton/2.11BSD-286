/*
 * ve: where the text is kept.
 *
 * Lines are kept in blocks of BLKSIZE bytes.  A text (struct text) is a
 * chain of blocks.  The file is one text, and each register and each
 * undoable change has another.  A block holds whole lines, one after
 * another.  Each line is a two-byte count followed by that many
 * characters, with no newline.  The top bit of the count marks the
 * line for :global.  The facts about a block are kept in a table, not
 * in the block: how many bytes are in use, how many lines that is, and
 * its neighbours in the chain.  To find line n, ve walks the chain by
 * the line counts, starting from whichever is nearest: the start, the
 * end, or the block last used.  Then it walks the block by the lines'
 * lengths.  Lines move from one block to another in only two cases.
 * When a block is too full for a line being inserted, what follows the
 * line goes to a new block.  And when t_del finds that two neighbouring
 * blocks fit in one, it merges them.
 *
 * Only some of the blocks are in memory: as many as the cache can hold,
 * which is 128K unless set otherwise (:set cache).  The memory is in
 * segments got from the system as they are needed (segalloc(2)), 16
 * blocks to a 64K segment.  The table is in a segment too.  When there
 * are more blocks than fit, one that was not used recently is written
 * to a file in /tmp, and read back when it is needed.  The file is
 * unlinked as soon as it is open.  A block gets a place in the file the
 * first time it is written out, and keeps it.  If the text fits in the
 * cache, the file is never made.
 *
 * The file can fill the disk.  Two rules make sure that this never
 * happens at a point where nothing can be done about it.  First, a new
 * block gets its memory when it is made (balloc), moving another block
 * out if it must.  If that fails, there is no new block: the text does
 * not grow, and the caller reports it.  Second, once the file exists,
 * one memory slot is always kept free.  So a block can be read in
 * before another is moved out to make room again.  If the block moved
 * out has no place in the file, it takes the place of the block just
 * read in, which is then the one without a place.
 *
 * Lines are passed in and out through the caller's own buffer, so
 * nothing outside this file uses a far pointer.
 */
#include <sys/types.h>
#include <sys/file.h>
#include <errno.h>
#include <fcntl.h>
#include <segment.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "ve.h"

#define	BLKSIZE	4096
#define	BLKSHIFT 12
#define	SEGSLOTS 16		/* blocks in one segment */
#define	SEGSTEP	4		/* a segment grows by this many blocks */
#define	MAXSEGS	15
#define	MAXSLOT	(MAXSEGS * SEGSLOTS)
#define	MINSLOT	8		/* the smallest cache, in blocks */
#define	NBLK	4096		/* most blocks there can be: 16 megabytes */
#define	TABSTEP	256		/* the table grows by this many entries */
#define	NOSLOT	255

struct blk {
	unsigned b_used;	/* bytes of it in use */
	unsigned b_lines;	/* lines in it */
	short	b_next, b_prev;	/* chain links, and b_next if it is free */
	short	b_home;		/* its place in the file of blocks, or -1 */
	u_char	b_slot;		/* its place in memory, or NOSLOT */
	u_char	b_spare;
};

static struct blk __far *blk;	/* the table, in a segment of its own */
static int ntab;		/* blocks it has room for */
static int nblk;		/* blocks there are */
static int freeb = -1;		/* the first free one */
static long inuse;		/* blocks that are part of a text */

static char __far *segs[MAXSEGS];	/* the cache memory */
static short sblk[MAXSLOT];	/* the block in each memory slot, or -1 */
static char sflag[MAXSLOT];
#define	S_REF	1		/* used since the clock hand last passed */
#define	S_DIRTY	2		/* differs from its copy in the file */
static int nslot;		/* slots there are */
static int nfree;		/* slots with no block */
static int maxslot = 32;	/* most slots there may be */
static int hand;		/* where to look next for a block to evict */
static int keep0 = -1, keep1 = -1;	/* the two slots last asked for */
static int tfd = -1;		/* the file of blocks */
static int nhome;		/* places in it */
static int tookhome;
static char tname[16];
static char why[80] = "Out of memory";

#define	SLOTP(s) (segs[(s) >> 4] + (((unsigned)(s) & 15) << BLKSHIFT))
#define	RAW(p)	(*(u_short __far *)(p))
#define	MARK	0x8000		/* in a line's count: marked for :global */
#define	LEN(p)	(RAW(p) & ~MARK)

/*
 * Return why the text could not grow, after it failed to.
 */
char *
t_err(void)
{
	return (why);
}

static void
tfail(void)
{
	(void)sprintf(why, "/tmp: %.60s", strerror(errno));
}

/*
 * Add SEGSTEP more memory slots, if the cache may grow.
 */
static int
grow(void)
{
	register int s = nslot >> 4, i;

	if (nslot >= maxslot)
		return (-1);
	if ((nslot & 15) == 0) {
		segs[s] = (char __far *)segalloc((long)SEGSTEP * BLKSIZE);
		if (segs[s] == 0)
			return (-1);
	} else if (segsize(segs[s],
	    (long)((nslot & 15) + SEGSTEP) * BLKSIZE) < 0)
		return (-1);
	for (i = 0; i < SEGSTEP; i++) {
		sblk[nslot + i] = -1;
		sflag[nslot + i] = 0;
	}
	nslot += SEGSTEP;
	nfree += SEGSTEP;
	return (0);
}

static int
freeslot(void)
{
	register int s;

	for (s = 0; s < nslot; s++)
		if (sblk[s] < 0)
			return (s);
	return (-1);
}

/*
 * Move the block in slot s out of memory, writing it to the file if
 * needed.  If it has no place in the file, it gets home, the place of a
 * block now in memory, or, if home is -1, a new place at the end.
 * Return -1 if it could not be written.
 */
static int
putout(register int s, int home)
{
	register int b = sblk[s];
	int h = blk[b].b_home;

	tookhome = 0;
	if (h < 0 || (sflag[s] & S_DIRTY)) {
		if (h < 0 && (h = home) < 0)
			h = nhome;
		if (tfd < 0) {
			(void)strcpy(tname, "/tmp/veXXXXXX");
			if ((tfd = mkstemp(tname)) < 0) {
				tfail();
				return (-1);
			}
			(void)unlink(tname);
			(void)fcntl(tfd, F_SETFD, 1);
		}
		if (lseek(tfd, (long)h << BLKSHIFT, L_SET) < 0 ||
		    fout(tfd, SLOTP(s), BLKSIZE) != BLKSIZE) {
			tfail();
			return (-1);
		}
		if (h == nhome)
			nhome++;
		else if (h == home && blk[b].b_home < 0)
			tookhome = 1;
		blk[b].b_home = h;
	}
	blk[b].b_slot = NOSLOT;
	sblk[s] = -1;
	sflag[s] = 0;
	nfree++;
	return (0);
}

/*
 * Move out a block that was not used recently and is not one of the
 * two last asked for.
 */
static int
evict(int home)
{
	register int s, tries;

	for (tries = 3 * nslot; tries > 0; tries--) {
		if (++hand >= nslot)
			hand = 0;
		s = hand;
		if (sblk[s] < 0 || s == keep0 || s == keep1)
			continue;
		if (sflag[s] & S_REF) {
			sflag[s] &= ~S_REF;
			continue;
		}
		return (putout(s, home));
	}
	(void)strcpy(why, "Out of memory");
	return (-1);
}

/*
 * The file of blocks cannot be read or written.  All ve can do is stop.
 */
static void
tdead(void)
{
	tfail();
	fatal(why);
}

/*
 * Bring block b into memory, and return its slot.
 */
static int
pagein(register int b)
{
	register int s = freeslot();
	int h = blk[b].b_home;

	if (s < 0 || h < 0)
		fatal("Internal error: block not found, text lost");
	if (lseek(tfd, (long)h << BLKSHIFT, L_SET) < 0 ||
	    fin(tfd, SLOTP(s), blk[b].b_used) != blk[b].b_used)
		tdead();
	sblk[s] = b;
	sflag[s] = 0;
	blk[b].b_slot = s;
	nfree--;
	keep1 = keep0;
	keep0 = s;
	/* and free a slot again for the next one */
	if (nfree == 0 && grow() < 0) {
		if (evict(h) < 0)
			tdead();
		if (tookhome) {
			blk[b].b_home = -1;
			sflag[s] |= S_DIRTY;
		}
	}
	return (s);
}

/*
 * Return where block b is in memory.  With w, it is about to be
 * written to.  The pointer stays valid until the call after the next.
 */
static char __far *
bp(register int b, int w)
{
	register int s;

	if ((s = blk[b].b_slot) == NOSLOT)
		s = pagein(b);
	else if (s != keep0) {
		keep1 = keep0;
		keep0 = s;
	}
	sflag[s] |= w ? S_REF | S_DIRTY : S_REF;
	return (SLOTP(s));
}

/*
 * Return an unused block, in memory.  Return -1 if there is no more
 * memory, or no room in the file for a block that must be moved out.
 */
static int
balloc(void)
{
	register int b, s;

	(void)strcpy(why, "Out of memory");
	/* a slot for it, and one spare once there is a file */
	while (nfree < (nhome ? 2 : 1))
		if (grow() < 0 && (nslot < MINSLOT || evict(-1) < 0))
			return (-1);
	if ((b = freeb) >= 0)
		freeb = blk[b].b_next;
	else {
		if (nblk >= ntab) {
			if (ntab >= NBLK) {
				(void)strcpy(why, "Too much text");
				return (-1);
			}
			if (ntab == 0) {
				blk = (struct blk __far *)segalloc(
				    (long)TABSTEP * sizeof (struct blk));
				if (blk == 0)
					return (-1);
			} else if (segsize(blk, (long)(ntab + TABSTEP) *
			    sizeof (struct blk)) < 0)
				return (-1);
			ntab += TABSTEP;
		}
		b = nblk++;
		blk[b].b_home = -1;
	}
	s = freeslot();
	sblk[s] = b;
	sflag[s] = S_REF | S_DIRTY;
	nfree--;
	keep1 = keep0;
	keep0 = s;
	blk[b].b_slot = s;
	blk[b].b_used = blk[b].b_lines = 0;
	blk[b].b_next = blk[b].b_prev = -1;
	inuse++;
	return (b);
}

static void
bfree(register int b)
{
	register int s = blk[b].b_slot;

	if (s != NOSLOT) {
		sblk[s] = -1;
		sflag[s] = 0;
		nfree++;
		blk[b].b_slot = NOSLOT;
		if (keep0 == s)
			keep0 = -1;
		if (keep1 == s)
			keep1 = -1;
	}
	blk[b].b_next = freeb;
	freeb = b;
	inuse--;
}

/*
 * Return how many K of text there are, and set *file to how much of it
 * has a place in the file of blocks.  For :file.
 */
long
t_blocks(long *file)
{
	*file = (long)nhome * (BLKSIZE / 1024);
	return (inuse * (BLKSIZE / 1024));
}

/*
 * Set the cache to about k K of memory, or leave it if k is -1.  Return
 * its size.  If it shrinks, the blocks in the memory given up are moved
 * out to the file.
 */
int
t_cache(int k)
{
	register int n, s;

	if (k < 0)
		return (maxslot * (BLKSIZE / 1024));
	n = k / (SEGSTEP * (BLKSIZE / 1024)) * SEGSTEP;
	if (n < MINSLOT)
		n = MINSLOT;
	if (n > MAXSLOT)
		n = MAXSLOT;
	keep0 = keep1 = -1;
	while (nslot > n) {
		for (s = nslot - SEGSTEP; s < nslot; s++)
			if (sblk[s] >= 0 && putout(s, -1) < 0)
				break;
		if (s < nslot)
			break;		/* no room for it in the file */
		nslot -= SEGSTEP;
		nfree -= SEGSTEP;
		if ((nslot & 15) == 0)
			(void)segfree(segs[nslot >> 4]);
		else
			(void)segsize(segs[nslot >> 4],
			    (long)(nslot & 15) * BLKSIZE);
	}
	maxslot = n > nslot ? n : nslot;
	hand = 0;
	/* keep one slot free, as there must be */
	while (nhome && nfree == 0)
		if (evict(-1) < 0) {
			maxslot = nslot + SEGSTEP;
			if (maxslot > MAXSLOT || grow() < 0)
				tdead();
		}
	return (maxslot * (BLKSIZE / 1024));
}

void
t_init(struct text *t)
{
	t->t_head = t->t_tail = t->t_blk = -1;
	t->t_lines = 0;
}

void
t_free(struct text *t)
{
	register int b, n;

	for (b = t->t_head; b >= 0; b = n) {
		n = blk[b].b_next;
		bfree(b);
	}
	t_init(t);
}

/*
 * Find line n, which must be in the text.  Set t->t_blk to its block,
 * and return the line's offset in the block.  The block is in memory
 * at lp, which must be read before anything else is asked for.
 */
static char __far *lp;

static unsigned
locate(register struct text *t, long n)
{
	register int b;
	register unsigned off;
	long first, line, d;
	char __far *p;

	/* the block: start from the last used, the first or the last */
	b = t->t_blk;
	first = t->t_first;
	d = b < 0 ? t->t_lines + 1 : n < first ? first - n : n - first;
	if (d > n || d > t->t_lines - n) {
		if (n > t->t_lines / 2) {
			b = t->t_tail;
			first = t->t_lines - blk[b].b_lines + 1;
		} else {
			b = t->t_head;
			first = 1;
		}
	}
	while (n < first) {
		b = blk[b].b_prev;
		first -= blk[b].b_lines;
	}
	while (n >= first + blk[b].b_lines) {
		first += blk[b].b_lines;
		b = blk[b].b_next;
	}
	/* the line: start from the last one found, if it is before n */
	if (b == t->t_blk && t->t_line && t->t_line <= n) {
		line = t->t_line;
		off = t->t_off;
	} else {
		line = first;
		off = 0;
	}
	lp = p = bp(b, 0);
	while (line < n) {
		off += LEN(p + off) + 2;
		line++;
	}
	t->t_blk = b;
	t->t_first = first;
	t->t_line = n;
	t->t_off = off;
	return (off);
}

/*
 * Copy line n to to, with a null after it, and return its length.
 * Return -1 if the text has no such line.
 */
int
t_get(struct text *t, long n, char *to)
{
	register unsigned off, len;
	char __far *p;

	if (n < 1 || n > t->t_lines) {
		*to = 0;
		return (-1);
	}
	off = locate(t, n);
	p = lp + off;
	len = LEN(p);
	fcopy(p + 2, (char __far *)to, len);
	to[len] = 0;
	return (len);
}

/*
 * Return the length of line n, or -1.
 */
int
t_len(struct text *t, long n)
{
	register unsigned off;

	if (n < 1 || n > t->t_lines)
		return (-1);
	off = locate(t, n);
	return (LEN(lp + off));
}

/*
 * Set or clear the mark on line n (t_setmark), or test it (t_ismark).
 * A line that is changed or copied loses its mark.
 */
void
t_setmark(struct text *t, long n, int on)
{
	register unsigned off;
	char __far *p;

	if (n < 1 || n > t->t_lines)
		return;
	off = locate(t, n);
	p = bp(t->t_blk, 1) + off;
	RAW(p) = on ? RAW(p) | MARK : RAW(p) & ~MARK;
}

int
t_ismark(struct text *t, long n)
{
	register unsigned off;

	if (n < 1 || n > t->t_lines)
		return (0);
	off = locate(t, n);
	return ((RAW(lp + off) & MARK) != 0);
}

/*
 * Return how many lines are in the len bytes at p.
 */
static unsigned
count(char __far *p, unsigned len)
{
	register unsigned off, n;

	for (off = n = 0; off < len; n++)
		off += LEN(p + off) + 2;
	return (n);
}

/*
 * Insert the len bytes at from as a new line n, before the current
 * line n.  n may be one past the last line.  Return -1 if there is no
 * memory for it.
 */
int
t_ins(register struct text *t, long n, char *from, int len)
{
	register int b, nb;
	int pb;
	unsigned off, need, tail, moved;
	char __far *p, __far *q;

	need = len + 2;
	if (t->t_head < 0) {
		if ((b = balloc()) < 0)
			return (-1);
		t->t_head = t->t_tail = b;
		off = 0;
		t->t_blk = b;
		t->t_first = 1;
	} else if (n > t->t_lines) {
		/* after the last line */
		b = t->t_tail;
		off = blk[b].b_used;
		t->t_blk = b;
		t->t_first = t->t_lines - blk[b].b_lines + 1;
	} else {
		off = locate(t, n);
		b = t->t_blk;
		if (off == 0) {
			/*
			 * Before the first line of a block: put it at the
			 * end of the previous block, if that has room.  If
			 * not, and this block is at least half full, put it
			 * in a new block of its own.  So lines inserted one
			 * after another fill blocks, rather than push what
			 * follows them along.
			 */
			pb = blk[b].b_prev;
			if (pb >= 0 && blk[pb].b_used + need <= BLKSIZE) {
				t->t_first -= blk[pb].b_lines;
				b = pb;
				off = blk[b].b_used;
			} else if (blk[b].b_used >= BLKSIZE / 2) {
				if ((nb = balloc()) < 0)
					return (-1);
				blk[nb].b_prev = pb;
				blk[nb].b_next = b;
				blk[b].b_prev = nb;
				if (pb >= 0)
					blk[pb].b_next = nb;
				else
					t->t_head = nb;
				b = nb;
			}
			t->t_blk = b;
		}
	}
	t->t_line = 0;
	if (blk[b].b_used + need > BLKSIZE) {
		/*
		 * No room.  Add a new block after this one, and move what
		 * follows the new line's place into it.  The new line goes
		 * in the new block too, ahead of the moved lines, if it
		 * would be the last line here or still does not fit here.
		 */
		if ((nb = balloc()) < 0)
			return (-1);
		blk[nb].b_prev = b;
		if ((blk[nb].b_next = blk[b].b_next) >= 0)
			blk[blk[nb].b_next].b_prev = nb;
		else
			t->t_tail = nb;
		blk[b].b_next = nb;
		tail = blk[b].b_used - off;
		if (tail) {
			q = bp(nb, 1);
			p = bp(b, 1);
			fcopy(p + off, q, tail);
			moved = count(q, tail);
			blk[nb].b_used = tail;
			blk[nb].b_lines = moved;
			blk[b].b_used = off;
			blk[b].b_lines -= moved;
		}
		if (tail == 0 || off + need > BLKSIZE) {
			if (tail == 0)
				t->t_first += blk[b].b_lines;
			else
				t->t_first = n;
			b = nb;
			off = 0;
			t->t_blk = b;
		}
	}
	p = bp(b, 1) + off;
	if (blk[b].b_used > off)
		fmove(p, p + need, blk[b].b_used - off);
	RAW(p) = len;
	fcopy((char __far *)from, p + 2, len);
	blk[b].b_used += need;
	blk[b].b_lines++;
	t->t_lines++;
	return (0);
}

/*
 * Delete line n.
 */
void
t_del(register struct text *t, long n)
{
	register int b;
	int gone, into;
	unsigned off, len;
	char __far *p, __far *q;

	if (n < 1 || n > t->t_lines)
		return;
	off = locate(t, n);
	b = t->t_blk;
	p = bp(b, 1) + off;
	len = LEN(p) + 2;
	blk[b].b_used -= len;
	if (blk[b].b_used > off)
		fcopy(p + len, p, blk[b].b_used - off);
	t->t_lines--;
	t->t_line = 0;
	blk[b].b_lines--;
	/*
	 * Free a block when it is empty.  Also merge two blocks into
	 * one when what is left here fits in the block before, or the
	 * block after fits here.
	 */
	if (blk[b].b_lines == 0) {
		gone = b;
		into = -1;
	} else if ((into = blk[b].b_prev) >= 0 &&
	    blk[into].b_used + blk[b].b_used <= BLKSIZE)
		gone = b;
	else if ((gone = blk[b].b_next) >= 0 &&
	    blk[gone].b_used + blk[b].b_used <= BLKSIZE)
		into = b;
	else
		return;
	if (into >= 0) {
		q = bp(gone, 0);
		p = bp(into, 1);
		fcopy(q, p + blk[into].b_used, blk[gone].b_used);
		blk[into].b_used += blk[gone].b_used;
		blk[into].b_lines += blk[gone].b_lines;
	}
	if (blk[gone].b_prev >= 0)
		blk[blk[gone].b_prev].b_next = blk[gone].b_next;
	else
		t->t_head = blk[gone].b_next;
	if (blk[gone].b_next >= 0)
		blk[blk[gone].b_next].b_prev = blk[gone].b_prev;
	else
		t->t_tail = blk[gone].b_prev;
	bfree(gone);
	t->t_blk = -1;
}

/*
 * Replace line n with the len bytes at from.  Return -1 if there is no
 * memory.  The line is then unchanged.
 */
int
t_put(register struct text *t, long n, char *from, int len)
{
	register int b;
	unsigned off, old, rest;
	char __far *p;

	if (n < 1 || n > t->t_lines)
		return (-1);
	off = locate(t, n);
	b = t->t_blk;
	p = bp(b, 1) + off;
	old = LEN(p);
	if (blk[b].b_used - old + len > BLKSIZE) {
		/* it has outgrown its block: insert it again */
		if (t_ins(t, n + 1, from, len) < 0)
			return (-1);
		t_del(t, n);
		return (0);
	}
	rest = blk[b].b_used - (off + 2 + old);
	if (rest && old != (unsigned)len)
		fmove(p + 2 + old, p + 2 + len, rest);
	RAW(p) = len;
	fcopy((char __far *)from, p + 2, len);
	blk[b].b_used = blk[b].b_used - old + len;
	return (0);
}

/*
 * Copy count lines, starting at line first of from, into to before its
 * line at.  Return -1 if memory ran out part way.  to then keeps the
 * lines already copied.
 */
int
t_copy(struct text *to, long at, struct text *from, long first, long count)
{
	static char line[LINEMAX + 2];
	register int len;

	while (count-- > 0) {
		if ((len = t_get(from, first++, line)) < 0)
			break;
		if (t_ins(to, at++, line, len) < 0)
			return (-1);
	}
	return (0);
}

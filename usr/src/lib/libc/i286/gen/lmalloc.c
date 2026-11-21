/*
 * malloc, free and realloc for the large model.
 *
 * The small and medium models use ../../gen/malloc.c.  Its arena is the
 * one data segment, which sbrk makes larger, up to 64K.  A large-model
 * program can have as many segments as the system will give it
 * (segalloc(2)).  This malloc makes each segment an arena: a header,
 * then blocks one after another to the end.  A block starts with a word
 * that holds its size in bytes, that word included.  The size is even,
 * and bit 0 set means the block is in use.  As in that malloc, a search
 * joins free blocks as it passes them, and each search starts where the
 * last one stopped.
 *
 * A segment grows GROW bytes at a time until it is full, and then
 * malloc asks for another.  One block cannot be bigger than a segment,
 * a little under 64K.  For more, use segalloc itself and a __huge
 * pointer.
 */
#include <sys/types.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <segment.h>

#define	BUSY	1
#define	HDR	sizeof (unsigned)
#define	GROW	8192
#define	MAXSEG	0xFFF0U		/* so that an offset is never past 16 bits */

struct arena {
	struct arena *a_next;
	unsigned a_size;	/* size of the segment in bytes */
	unsigned a_rover;	/* the block to look at first */
	unsigned a_free;	/* bytes in free blocks: the most that
				   this arena can give */
};
#define	FIRST	((sizeof (struct arena) + 1) & ~1)	/* the first block */

#define	BLK(a, off)	(*(unsigned *)((char *)(a) + (off)))
#define	ARENA(p)	((struct arena *)((unsigned long)(p) & 0xFFFF0000L))
#define	OFF(p)		((unsigned)(unsigned long)(p))

static struct arena *arenas, *cur;
extern int errno;

/*
 * Join the free block at off, of size bytes, with any free blocks after
 * it, and return the new size.
 */
static unsigned
join(a, off, size)
	register struct arena *a;
	register unsigned off, size;
{
	register unsigned next;

	while ((next = off + size) < a->a_size && (BLK(a, next) & BUSY) == 0) {
		if (a->a_rover == next)
			a->a_rover = off;
		size += BLK(a, next);
	}
	BLK(a, off) = size;
	return (size);
}

/*
 * Mark need bytes of the free block at off, of size bytes, as in use.
 * If enough is left over, the rest becomes a free block.
 */
static
take(a, off, size, need)
	register struct arena *a;
	register unsigned off;
	unsigned size, need;
{
	if (size - need >= 2 * HDR) {
		BLK(a, off + need) = size - need;
		size = need;
	}
	BLK(a, off) = size | BUSY;
	a->a_free -= size;
	a->a_rover = off + size < a->a_size ? off + size : FIRST;
}

/*
 * Return a block of need bytes in this arena, or NULL.  Search from the
 * rover to the end, then from the start to where the rover was.
 */
static char *
search(a, need)
	register struct arena *a;
	unsigned need;
{
	register unsigned off, size;
	unsigned end, start;
	int pass;

	if (a->a_free < need)
		return (NULL);
	start = a->a_rover;
	for (pass = 0; pass < 2; pass++) {
		off = pass ? FIRST : start;
		end = pass ? start : a->a_size;
		while (off < end) {
			size = BLK(a, off);
			if ((size & BUSY) == 0) {
				size = join(a, off, size);
				if (size >= need) {
					take(a, off, size, need);
					return ((char *)a + off + HDR);
				}
			}
			off += size & ~BUSY;
		}
	}
	return (NULL);
}

/*
 * Make the arena larger, for a block of need bytes.
 */
static char *
grow(a, need)
	register struct arena *a;
	unsigned need;
{
	register unsigned more, old;

	old = a->a_size;
	more = need > GROW ? need : GROW;
	if (more > MAXSEG - old)
		more = MAXSEG - old;
	if (more < need || segsize(a, (long)old + more) < 0)
		return (NULL);
	BLK(a, old) = more;
	a->a_size = old + more;
	a->a_free += more;
	a->a_rover = old;
	return (search(a, need));
}

void *
malloc(nbytes)
	unsigned nbytes;
{
	register struct arena *a;
	register char *p;
	unsigned need, size;

	if (nbytes == 0)
		return (NULL);
	if (nbytes > MAXSEG - FIRST - HDR) {
		errno = ENOMEM;
		return (NULL);
	}
	need = (nbytes + HDR + 1) & ~1;
	if (need < 2 * HDR)
		need = 2 * HDR;
	if (cur && (p = search(cur, need)))
		return (p);
	for (a = arenas; a; a = a->a_next)
		if (a != cur && (p = search(a, need))) {
			cur = a;
			return (p);
		}
	for (a = arenas; a; a = a->a_next)
		if (p = grow(a, need)) {
			cur = a;
			return (p);
		}
	size = need + FIRST > GROW ? need + FIRST : GROW;
	if ((a = (struct arena *)segalloc((long)size)) == NULL)
		return (NULL);
	a->a_size = size;
	a->a_rover = FIRST;
	a->a_free = size - FIRST;
	BLK(a, FIRST) = size - FIRST;
	a->a_next = arenas;
	arenas = cur = a;
	return (search(a, need));
}

/*
 * Free a block.  The next search starts at the block freed last.
 */
void
free(ap)
	void *ap;
{
	register struct arena *a = ARENA(ap);
	register unsigned off = OFF(ap) - HDR;

	if (ap == NULL)
		return;
	BLK(a, off) &= ~BUSY;
	a->a_free += BLK(a, off);
	a->a_rover = off;
	cur = a;
}

/*
 * realloc(p, nbytes): p may have been freed since the last call of
 * malloc, as ../../gen/malloc.c allows.  If so, it is marked in use
 * again first.  The block grows in place if the space after it is free.
 */
void *
realloc(ap, nbytes)
	void *ap;
	unsigned nbytes;
{
	register struct arena *a = ARENA(ap);
	register unsigned off = OFF(ap) - HDR;
	register char *q;
	unsigned size, need;

	if (ap == NULL)
		return (malloc(nbytes));
	if (nbytes > MAXSEG - FIRST - HDR) {
		errno = ENOMEM;
		return (NULL);
	}
	size = BLK(a, off);
	if (size & BUSY)
		a->a_free += size &= ~BUSY;
	if (nbytes == 0) {
		BLK(a, off) = size;
		return (NULL);
	}
	need = (nbytes + HDR + 1) & ~1;
	if (need < 2 * HDR)
		need = 2 * HDR;
	size = join(a, off, size);
	if (size >= need) {
		take(a, off, size, need);
		return (ap);
	}
	a->a_free -= size;
	BLK(a, off) = size | BUSY;
	if ((q = malloc(nbytes)) == NULL)
		return (NULL);
	bcopy(ap, q, size - HDR);
	free(ap);
	return (q);
}

/*
 * brk and sbrk.  The break is the end of the program's data segment, as
 * the kernel keeps it (sys/sys/kern_mman.c): the segment's size.  The
 * stack lies below the data, and the arguments and environment above
 * it.  The break starts above those, and the start-up code
 * (../csu/crt0.s) is told where.  A lower break would cut into the
 * arguments, so a break below the start is raised to it, as on the
 * PDP-11.
 *
 * The break cannot be moved to the very end of a 64K segment this way,
 * because that address is 0 in 16 bits.
 *
 * sbrk's increment is an int, so 32768 or more arrives as a negative
 * number.  The PDP-11's sbrk adds it to the break in 16 bits and checks
 * nothing else.  So such an increment grows the segment when
 * subtracting it would go below zero.  dd, whose buffer may be 54K,
 * relies on this, and this sbrk does the same.  It refuses only an
 * increment that would carry the break past the end of the segment and
 * leave it lower than before.
 */
#include <errno.h>

/*
 * In the large model the break is a far address, as every address is,
 * in the program's own data segment.  Only its offset moves.
 */
#ifdef __LARGE__
#define	OFF(p)		((unsigned)(unsigned long)(p))
#define	AT(p, off) \
	((char *)(((unsigned long)(p) & 0xFFFF0000L) | (unsigned)(off)))
#else
#define	OFF(p)		((unsigned)(p))
#define	AT(p, off)	((char *)(off))
#endif

extern char *_curbrk, *_minbrk;
extern int errno;
int _brk();

char *
brk(addr)
	char *addr;
{
	if (OFF(addr) < OFF(_minbrk))
		addr = _minbrk;
	if (_brk(addr) < 0)
		return ((char *)-1);
	_curbrk = addr;
	return ((char *)0);
}

char *
sbrk(incr)
	int incr;
{
	char *old = _curbrk;
	unsigned new = OFF(old) + incr;

	if (incr > 0 && new <= OFF(old)) {
		errno = ENOMEM;
		return ((char *)-1);
	}
	if (incr != 0 && brk(AT(old, new)) == (char *)-1)
		return ((char *)-1);
	return (old);
}

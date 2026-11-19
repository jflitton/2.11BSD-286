/*
 * brk and sbrk.  The break is the end of the program's data segment, as
 * the kernel keeps it (sys/sys/kern_mman.c): the segment's size.  The
 * stack lies after the data, and the break starts above it.  The
 * start-up code (../csu/crt0.s) is told where.  A lower break would cut
 * into the stack, so a break below the start is raised to it, as on
 * the PDP-11.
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

extern char *_curbrk, *_minbrk;
extern int errno;
int _brk();

char *
brk(addr)
	char *addr;
{
	if (addr < _minbrk)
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
	unsigned new = (unsigned)old + incr;

	if (incr > 0 && new <= (unsigned)old) {
		errno = ENOMEM;
		return ((char *)-1);
	}
	if (incr != 0 && brk((char *)new) == (char *)-1)
		return ((char *)-1);
	return (old);
}

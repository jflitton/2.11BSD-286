#include "0x.h"
#include "E.h"

extern char *sbrk(), *brk();

alloc(need)
	char *need;
{
	register cnt, *wp;
	register char *have;

	need = (char *)((unsigned)(need+1) &~ 1);
	if ((have=high-memptr) < need) {
		if (sbrk(need > have + 1024 ? need-have:1024) == -1)
			error(EOUTOFMEM);
		high = sbrk(0);
	}
	wp = memptr;
	cnt = ((unsigned)need >> 1) & 077777;
	do {
		*wp++ = 0;
	} while (--cnt);
	wp = memptr;
	memptr += (unsigned)need;
	stklim();
	return(wp);
}

setmem()
{
	high = bottmem = memptr = sbrk(0);
	stklim();
}

#ifdef i286
/*
 * Named pfree because the C library's free is linked in too.  ctime
 * (pdattim.c) brings in the C library's stdio, and with it malloc and
 * free.
 */
pfree(cptr)
#else
free(cptr)
#endif
	char *cptr;
{
}

stklim()
{
#ifdef i286
	extern char end[];

	/*
	 * On the 286 the stack is below the allocated memory, not above
	 * it as on the PDP-11.  It runs down from the break the program
	 * was loaded with to end.  1024 bytes of it are kept for the C
	 * functions that px calls.
	 */
	maxstk = end + 1024;
#else
	maxstk = (char *)((((unsigned)memptr + 07777) &~ 07777) + 512);
#endif
}

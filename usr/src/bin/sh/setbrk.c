#if	!defined(lint) && defined(DOSCCS)
static char sccsid[] = "@(#)setbrk.c	4.3 (2.11BSD) 2026/5/11";
#endif

/*
 *	UNIX shell
 *
 *	S. R. Bourne
 *	Bell Telephone Laboratories
 */

#include	"defs.h"

setbrk(incr)
{
	REG BYTPTR	a=sbrk(incr);
	/* 80286: brkend must stay right when there is no more memory. */
	IF a!=(BYTPTR)-1 THEN brkend=a+incr FI
	return(a);
}

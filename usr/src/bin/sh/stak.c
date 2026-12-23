#if	!defined(lint) && defined(DOSCCS)
static char sccsid[] = "@(#)stak.c	4.3 (2.11BSD) 2026/5/11";
#endif

/*
 * UNIX shell
 *
 * S. R. Bourne
 * Bell Telephone Laboratories
 */

#include	"defs.h"

STKPTR		stakbot=nullstr;

/* ========	storage allocation	======== */

/*
 * 80286: Upstream's shell writes past the break without looking.  The
 * fault this causes (MEMF) reaches `fault', which has the memory grow.
 * But QEMU's processor does not check segment limits, so no fault came,
 * and the shell overwrote memory that was not its own.  So every write
 * on the stack compares its address with the break first (`needstak'),
 * and growstak grows the memory until it holds address a.
 */
INT	growstak(a)
	REG STKPTR	a;
{
	WHILE a>=brkend
	DO	IF setbrk(brkincr) == -1
		THEN	error(nospace);
		FI
	OD
	return(0);
}

STKPTR	movstak(a,b)
	REG STRING	a;
	REG STKPTR	b;
{
	WHILE (needstak(b), *b++ = *a++) DONE
	return(--b);
}

STKPTR	getstak(asize)
	INT		asize;
{	/* allocate requested stack */
	REG STKPTR	oldstak;
	REG INT		size;

	size=round(asize,BYTESPERWORD);
	oldstak=stakbot;
	staktop = stakbot += size;
	needstak(stakbot-1);
	return(oldstak);
}

STKPTR	locstak()
{	/* set up stack for local use
	 * should be followed by `endstak'
	 */
	IF brkend-stakbot<BRKINCR
	THEN	setbrk(brkincr);
		IF brkincr < BRKMAX
		THEN	brkincr += 256;
		FI
	FI
	return(stakbot);
}

STKPTR	savstak()
{
	assert(staktop==stakbot);
	return(stakbot);
}

STKPTR	endstak(argp)
	REG STRING	argp;
{	/* tidy up after `locstak' */
	REG STKPTR	oldstak;
	needstak(argp); *argp++=0;
	oldstak=stakbot; stakbot=staktop=round(argp,BYTESPERWORD);
	return(oldstak);
}

VOID	tdystak(x)
	REG STKPTR 	x;
{
	/* try to bring stack back to x */
	WHILE ADR(stakbsy)>ADR(x)
	DO free(stakbsy);
	   stakbsy = stakbsy->word;
	OD
	staktop=stakbot=max(ADR(x),ADR(stakbas));
	rmtemp(x);
}

stakchk()
{
	IF (brkend-stakbas)>BRKINCR+BRKINCR
	THEN	setbrk(-BRKINCR);
	FI
}

STKPTR	cpystak(x)
	STKPTR		x;
{
	return(endstak(movstak(x,locstak())));
}

#include "defs.h"

	MSG	NOPCS;
	char	localok;
extern	struct	SYMbol	*symbol;
	char	*errflg;
	u_int	*uar0;
	int	model;
	int	kernel;
	u_int	kframe;
	MAP	txtmap;
	MAP	datmap;

/*
 * Walk the stack one frame at a time.  A function compiled by the
 * system's compiler begins with ENTER, or with PUSH BP and MOV BP,SP
 * (lib/ccom/i286/c11.c).  BP then points at its frame.  [bp] holds the
 * caller's BP and [bp+2] the return address.  Where calls are far (the
 * medium and large models and the kernel), [bp+4] holds the return
 * address's segment.  The arguments are above that.  A function from
 * the cross compiler (tools/cc) may push SI and DI before BP, and then
 * the return address is above them.  The cross compiler calls a static
 * function near, in any model, and leaves it out of the symbol table.
 * A function compiled without a frame is not seen.  The cross compiler
 * may compile a function that needs no frame that way.
 */
	u_int	frame;		/* the frame, an offset in the stack segment */
	u_int	nextbp;		/* the caller's BP */
	long	callpc;		/* the pc in its function; 0 if not known */
	long	retpc;		/* where it returns to */
	u_int	argp;		/* where its arguments are */
	int	narg;		/*   and how many words of them */
	u_int	ssel;		/* the stack segment */

static	int	far;		/* calls are far */
static	int	nearret;	/* but this frame's function was called near */

static u_int
sget(off)
	u_int	off;
{
	return(get(ADDR(ssel, off), DSP));
}

static int
iget(adr)
	long	adr;
{
	return(get(adr, ISP) & LOBYTE);
}

/* the address a frame's function returns to, kept at off */
static long
getret(off)
	u_int	off;
{
	IF far ANDF !nearret
	THEN	return(ADDR(sget(off + 2), sget(off)));
	FI
	return(ADDR(ASEL(callpc) ? ASEL(callpc) : txtmap.def1, sget(off)));
}

/* how many words of arguments the caller pops at ret, after the call */
static
nargs(ret)
	long	ret;
{
	register int op;

	op = iget(ret);
	IF (op == 0x83 ORF op == 0x81) ANDF iget(ret + 1) == 0xc4
	THEN	return((op == 0x83 ? iget(ret + 2) : get(ret + 2, ISP)) / 2);
	ELIF op >= 0x59 ANDF op <= 0x5b		/* pop cx, dx or bx */
	THEN	op = iget(ret + 1);
		return(op >= 0x59 ANDF op <= 0x5b ? 2 : 1);
	ELIF op == 0x44 ANDF iget(ret + 1) == 0x44	/* inc sp twice */
	THEN	return(1);
	FI
	return(0);
}

/*
 * The function that the call just before ret calls, if known; else 0.
 * A far call to a function in the same segment can be push cs and a
 * near call.  The linkers write it as push cs, a DS prefix and the near
 * call, so that it takes the five bytes of the far call it replaces.
 */
static long
calltarget(ret)
	long	ret;
{
	IF far ANDF !nearret ANDF iget(ret - 5) == 0x9a
	THEN	return(ADDR(get(ret - 2, ISP), get(ret - 4, ISP)));
	ELIF iget(ret - 3) == 0xe8
	    ANDF (!far ORF nearret ORF iget(ret - 4) == 0x0e
		ORF iget(ret - 4) == 0x3e ANDF iget(ret - 5) == 0x0e)
	THEN	return(ADDR(ASEL(ret), AOFF(ret) + get(ret - 2, ISP)));
	FI
	return(0L);
}

/*
 * Whether the bytes before ret are a call that returns to ret, near or
 * far as this frame's function was called.  A call through a pointer is
 * FF and then a mod r/m byte.  Bits 3 to 5 of the mod r/m byte are the
 * operation, 2 for near and 3 for far.  Its mode bits give the
 * operand's length.
 */
static
aftercall(ret)
	long	ret;
{
	register int n, m, len;
	int	near = !far ORF nearret;

	IF calltarget(ret) THEN return(1); FI
	FOR n = 2; n <= 4; n++
	DO	m = iget(ret - n + 1);
		IF iget(ret - n) != 0xff ORF (m >> 3 & 7) != (near ? 2 : 3)
		THEN	continue;
		FI
		len = m >> 6;
		IF len == 0
		THEN	len = (m & 7) == 6 ? 4 : 2;
		ELIF len == 3
		THEN	len = near ? 2 : 0;
		ELSE	len += 2;
		FI
		IF len == n THEN return(1); FI
	OD
	return(0);
}

/*
 * How many words the function that begins at f pushes before its
 * frame.  These are SI and DI, which the cross compiler saves first.
 */
static
savedat(f)
	long	f;
{
	register int n, op;

	FOR n = 0; n < 2; n++
	DO	op = iget(f + n);
		IF op != 0x56 ANDF op != 0x57 THEN break; FI
	OD
	return(n);
}

/* the start of the function containing pc, from its symbol; 0 if none */
static long
funcstart(pc)
	long	pc;
{
	register int n;

	n = findsym(pc, ISYM);
	IF symbol == NULL THEN return(0L); FI
	return(fulladr(pc, ISP) - (u_int)n);
}

/* savedat for the function containing pc */
static
saved(pc)
	long	pc;
{
	long	f;

	f = funcstart(pc);
	return(f ? savedat(f) : 0);
}

/*
 * Fill in the frame whose caller's BP is at f.  Its function pushed k
 * words before BP, and was called near if near is set.
 */
static
fillframe(f, k, near)
	u_int	f;
	int	k, near;
{
	frame = f;
	nextbp = sget(f);
	nearret = far ANDF near;
	retpc = getret(f + 2 + 2 * k);
	argp = f + 2 * k + (far ANDF !near ? 6 : 4);
}

/*
 * Does the function that begins at f push n words, and then BP for its
 * frame?
 */
static
hasframe(f, n)
	long	f;
	int	n;
{
	register int op;

	IF savedat(f) != n THEN return(0); FI
	op = iget(f + n);
	return(op == 0x55 ORF op == 0xc8);	/* push bp, enter */
}

/*
 * Find the frame at f.  First, if k >= 0, assume that the frame's
 * function pushed k words before BP, as its code shows.  Use that if the
 * frame then returns to just after a call.  If not, try a far and a
 * near call, with each count of pushed words from 0 to 2.  Accept the
 * first where the call before the return address names a function that
 * pushes that many words and then BP.  This second case arises when the
 * function that the inner frame returned to made no frame of its own,
 * or has no symbol.  (The cross compiler's static functions have no
 * symbol and are called near.)  The frame's function is then the one
 * the call names, and callpc is set to 0.  callpc is also set to 0 when
 * the call names a function other than the one returned to: the inner
 * frame was then made by an exception, not by a call.  k is -1 when no
 * code says.  pickframe returns 0 if neither way finds a frame.
 */
static
pickframe(f, k)
	u_int	f;
	int	k;
{
	register int n, near;
	long	pc, start;

	IF k >= 0
	THEN	errflg = 0;
		fillframe(f, k, 0);
		IF errflg == 0 ANDF segtype(ASEL(retpc)) == ISYM
		    ANDF aftercall(retpc) ANDF errflg == 0
		THEN	pc = calltarget(retpc);
			start = funcstart(callpc);
			IF pc ANDF (AOFF(pc) != AOFF(start)
			    ORF !SAMESEG(ASEL(pc), ASEL(start)))
			THEN	callpc = 0;
			FI
			errflg = 0;
			return(1);
		FI
	FI
	FOR near = 0; near <= far; near++
	DO	FOR n = 0; n <= 2; n++
		DO	errflg = 0;
			fillframe(f, n, near);
			IF errflg == 0 ANDF segtype(ASEL(retpc)) == ISYM
			    ANDF (pc = calltarget(retpc)) ANDF hasframe(pc, n)
			    ANDF errflg == 0
			THEN	callpc = 0;
				return(1);
			FI
		OD
	OD
	errflg = 0;
	return(0);
}

/* the frame's function, in symbol, from callpc or the call before retpc */
static
framesym()
{
	long	pc;

	localok = FALSE;
	pc = callpc ? callpc : calltarget(retpc);
	IF pc == 0
	THEN	symbol = NULL;
	ELSE	findsym(pc, ISYM);
	FI
	narg = nargs(retpc);
}

/*
 * Find the innermost frame.  Given an address, it is the frame there,
 * and its function is the one its caller's call names.  In a crash dump
 * of the kernel with no address given, it is the frame of the routine
 * that took the dump (kframe).  Otherwise it comes from the registers.
 * A function at its first instruction has not pushed BP yet, and one at
 * MOV BP,SP has not yet set BP to its frame.  In both cases the frame
 * is found from SP.
 */
firstframe(adr, given)
	long	adr;
	int	given;
{
	register u_int sp;
	register int w;

	far = model != A_SMALL;
	nearret = 0;
	ssel = datmap.def2;
	IF !given ANDF kernel ANDF kframe
	THEN	adr = kframe;
		given = TRUE;
	FI
	IF given
	THEN	IF ASEL(adr) THEN ssel = ASEL(adr); FI
		callpc = 0;
		IF !pickframe(AOFF(adr), -1) THEN fillframe(AOFF(adr), 0, 0); FI
		framesym();
		return;
	FI
	IF kernel THEN error(NOPCS); FI
	callpc = pcaddr();
	sp = uar0[RSP];
	w = findsym(callpc, ISYM);
	IF symbol ANDF w == 0
	THEN	frame = sp - 2;
		nextbp = uar0[BP];
		retpc = getret(sp);
		argp = sp + (far ? 4 : 2);
	ELIF (w = get(callpc, ISP)) == 0xe589 ORF w == 0xec8b
	THEN	fillframe(sp, saved(callpc), 0);
	ELSE	fillframe(uar0[BP], saved(callpc), 0);
	FI
	framesym();
}

/*
 * Move to the caller's frame.  Returns 0 at the end of the stack, or if
 * the frames do not go up the stack as they must.  The caller's function
 * is the one the return address is in.  callpc is set to the byte before
 * the return address, which is part of the call.
 */
nextframe()
{
	IF nextbp == 0 ORF nextbp <= frame ORF errflg
	THEN	return(0);
	FI
	callpc = retpc - 1;
	/*
	 * pickframe finds no frame at the start-up code's frame.  Its
	 * return address is not in any code, because the large model's
	 * crt0 keeps the arguments it passes to main at BP.
	 */
	IF !pickframe(nextbp, saved(callpc)) THEN return(0); FI
	framesym();
	IF errflg THEN return(0); FI
	return(1);
}

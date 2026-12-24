/*
 * The 287 emulator, FPSIM in the kernel's configuration.
 *
 * Without a 287, every 287 instruction and every WAIT traps (npx.c),
 * and trap() calls fptrap.  fptrap runs the instruction on the
 * process's 287 state, in its user structure, and goes on with any 287
 * instructions that follow it, so that a run of them costs one trap.
 * 2.11BSD's PDP-11 kernel had a simulator for that machine's floating
 * point which worked the same way (pdp/mch_fpsim.s), and Linux and
 * FreeBSD have one for the 387.  This one is written for the 287, from
 * Intel's 80286 and 80287 Programmer's Reference Manual: the 287's
 * instructions, condition codes, masked responses and projective
 * infinity.  The arithmetic on significands is in mch_fpsim.s.
 *
 * The state is kept as FSAVE stores it in protected mode, with the
 * registers in stack order.  So a core dump, ptrace and adb see it as
 * they see a 287's.
 *
 * Where the emulator differs from a 287:
 * - A denormal or an unnormal operand is normalized first, as a 387
 *   does, so a result keeps all the precision of its operands.
 * - An unmasked exception leaves the destination and the stack as they
 *   were.  The process gets SIGFPE when the instruction ends, with the
 *   exception flags cleared, as npxintr leaves them after a 287's.
 * - FPTAN leaves 1 in ST(0) and the tangent in ST(1), as a 387 does.
 *   A 287 defines only their ratio.
 * - The transcendental instructions also give results outside the 287's
 *   ranges, as a 387's do.  FPTAN does not reduce its operand, so its
 *   result loses precision above about 10, and is wrong above about 20.
 */
#ifdef FPSIM
#ifdef KERNEL
#include "param.h"
#include "systm.h"
#include "user.h"
#include "proc.h"
#include "../machine/psl.h"
#include "../machine/frame.h"
#include "../machine/trap.h"
#endif

/* The status word */
#define	IE	0x0001		/* invalid operation */
#define	DE	0x0002		/* denormal operand */
#define	ZE	0x0004		/* zero divide */
#define	OE	0x0008		/* overflow */
#define	UE	0x0010		/* underflow */
#define	PE	0x0020		/* precision */
#define	EXC	0x003F		/* all six: their masks in the control word */
#define	ES	0x0080		/* error summary */
#define	C0	0x0100		/* condition codes */
#define	C1	0x0200
#define	C2	0x0400
#define	C3	0x4000
#define	TOPMASK	0x3800		/* the register at the top of the stack */
#define	BUSY	0x8000

/* The control word, besides the masks */
#define	CW_PC	0x0300		/* precision: 24, (64), 53 or 64 bits */
#define	CW_RC	0x0C00		/* rounding */
#define	RC_NEAR	0x0000
#define	RC_DOWN	0x0400
#define	RC_UP	0x0800
#define	RC_CHOP	0x0C00
#define	CW_IC	0x1000		/* affine infinity; 0 is projective */

/* The tag of a register */
#define	TVALID	0
#define	TZERO	1
#define	TSPEC	2		/* an infinity, a NaN or a denormal */
#define	TEMPTY	3

/* The state, as FSAVE stores it in protected mode */
struct fpreg {
	u_short	m[4];		/* significand, least significant first */
	u_short	se;		/* sign, and exponent biased by 16383 */
};

struct fpstate {
	u_short	cw, sw, tw;	/* control, status and tag words */
	u_short	ip, cs;		/* the last 287 instruction */
	u_short	dp, ds;		/* its memory operand */
	struct fpreg st[8];	/* ST(0) to ST(7) */
};

#define	FP	((struct fpstate *)&u.u_fps)
#define	TOP(f)	(((f)->sw >> 11) & 7)

/*
 * A number being worked on.  Its significand has 16 more bits below
 * the 64 that a register holds, for rounding.  When c is XNUM, the top
 * bit of m[4] is set, and the value is m / 2^79 * 2^e.
 */
struct xf {
	u_short	m[5];		/* least significant first */
	int	e;
	char	s;		/* the sign: 1 if negative */
	char	c;		/* the class */
};

#define	XZERO	0
#define	XNUM	1		/* finite and not 0 */
#define	XINF	2
#define	XNAN	3

/* Constants (mch_fpsim.s) */
#define	XC_PI	0
#define	XC_L2T	1		/* log2(10) */
#define	XC_L2E	2		/* log2(e) */
#define	XC_LG2	3		/* log10(2) */
#define	XC_LN2	4		/* ln(2) */
#define	XC_SQRT2 5

#define	EMAX	16383		/* the largest exponent of a register */

int	xshr(), xshl(), xnlz(), xadd(), xsub(), xcmp(), xmul(), xdiv();
int	xdivw(), xmulw(), xconst(), fpfast();

static struct trapframe *ftf;	/* the process's registers */
static u_short fsel, foff;	/* the address of the memory operand */

/*
 * Copy the memory operand in or out.  Returns 0, or -1 if the process
 * cannot reach it.  An operand that runs past the end of its segment is
 * refused, as the 287's segment overrun would refuse it.
 */
static int
rd(p, n)
	caddr_t p;
	int n;
{
	if ((u_short)(foff + n - 1) < foff)
		return (-1);
	return (copyin(UADDR(fsel, foff), p, n) ? -1 : 0);
}

static int
wr(p, n)
	caddr_t p;
	int n;
{
	if ((u_short)(foff + n - 1) < foff)
		return (-1);
	return (copyout(p, UADDR(fsel, foff), n) ? -1 : 0);
}

/*
 * The byte of the program at ip, or -1.  step reads the program's next
 * 16 bytes into fpibuf, with one copyin, when fewer than 8 of them are
 * left there.  So most bytes, and most instructions of a run, need no
 * call of fubyte or copyin.  fptrap empties fpibuf at each trap.
 * fpfast (mch_fpsim.s) shares it.
 */
u_char	fpibuf[16];
u_short	fpibase, fpilen;	/* where fpibuf's bytes are from, how many */

static int
fetch(ip)
	u_short ip;
{
	if ((u_short)(ip - fpibase) < fpilen)
		return (fpibuf[ip - fpibase]);
	return (fubyte(UADDR(ftf->tf_cs, ip)));
}

/*
 * Note exception e.  Returns 0 if e is masked, and the instruction goes
 * on with its masked response, or -1 if e is not masked.
 */
static int
except(e)
	int e;
{
	register struct fpstate *f = FP;

	f->sw |= e;
	return ((f->cw & e) ? 0 : -1);
}

/* Make x the real indefinite, the result of a masked invalid operation. */
static void
indef(x)
	register struct xf *x;
{
	x->m[0] = x->m[1] = x->m[2] = x->m[3] = 0;
	x->m[4] = 0xC000;
	x->e = 0;
	x->s = 1;
	x->c = XNAN;
}

/* An invalid operation.  x is the real indefinite if it is masked. */
static int
invalid(x)
	struct xf *x;
{
	if (except(IE))
		return (-1);
	indef(x);
	return (0);
}

/* An operand is a NaN: the result is the NaN with the larger significand. */
static int
nanres(r, a, b)
	struct xf *r, *a, *b;
{
	if (except(IE))
		return (-1);
	if (a->c != XNAN || (b->c == XNAN && xcmp(b->m, a->m, 5) > 0))
		a = b;
	*r = *a;
	return (0);
}

/* Shift the significand of an XNUM so that its top bit is set. */
static void
norm(x)
	register struct xf *x;
{
	register int n;

	n = xnlz(x->m, 5);
	if (n == 80) {
		x->c = XZERO;
		x->e = 0;
		return;
	}
	if (n) {
		xshl(x->m, 5, n);
		x->e -= n;
	}
}

static void
xzero(x, s)
	register struct xf *x;
	int s;
{
	x->m[0] = x->m[1] = x->m[2] = x->m[3] = x->m[4] = 0;
	x->e = 0;
	x->s = s;
	x->c = XZERO;
}

/* x = n, an integer that fits in an int */
static void
xint(x, n)
	register struct xf *x;
	int n;
{
	xzero(x, n < 0);
	if (n == 0)
		return;
	x->m[4] = n < 0 ? -n : n;
	x->e = 15;
	x->c = XNUM;
	norm(x);
}

/*
 * Words of a significand: the low n bits, as 0 if they are all 0, 1 if
 * they are less than half of bit n, 2 if half and 3 if more.
 */
static int
lowbits(m, n)
	register u_short *m;
	int n;
{
	register int i, w;
	u_short h;
	int rest;

	w = (n - 1) >> 4;
	h = 1 << ((n - 1) & 15);
	rest = (m[w] & (h - 1)) != 0;
	for (i = 0; i < w; i++)
		if (m[i])
			rest = 1;
	if (m[w] & h)
		return (rest ? 3 : 2);
	return (rest);
}

/* Clear the low n bits of a significand. */
static void
clrlow(m, n)
	register u_short *m;
	register int n;
{
	for (; n >= 16; n -= 16)
		*m++ = 0;
	if (n)
		*m &= 0xFFFF << n;
}

/* Is bit n set? */
static int
bit(m, n)
	u_short *m;
	int n;
{
	return ((m[n >> 4] >> (n & 15)) & 1);
}

/* Add bit n to a significand.  Returns the carry out of the top. */
static int
addbit(m, n)
	register u_short *m;
	int n;
{
	register int i;
	u_short o, a;

	a = 1 << (n & 15);
	for (i = n >> 4; i < 5; i++) {
		o = m[i];
		m[i] += a;
		if (m[i] >= o)
			return (0);
		a = 1;
	}
	return (1);
}

/*
 * Should a number of sign s whose low bits are k (lowbits) be rounded
 * away from zero?  lsb is the bit that would be the last one kept.
 */
static int
rndaway(k, s, lsb)
	int k, s, lsb;
{
	switch (FP->cw & CW_RC) {
	case RC_NEAR:
		return (k == 3 || (k == 2 && lsb));
	case RC_DOWN:
		return (s);
	case RC_UP:
		return (!s);
	}
	return (0);
}

/*
 * Round x to p bits of significand, for a format whose largest exponent
 * is emax and smallest 1 - emax, by the control word.  A number too
 * small for the format is denormalized first.  Returns 0, or -1 for an
 * unmasked overflow or underflow, when nothing is to be stored.
 */
static int
xround(x, p, emax)
	register struct xf *x;
	int p, emax;
{
	register int k, n;
	int tiny = 0, big;

	if (x->c != XNUM)
		return (0);
	n = 80 - p;
	if (x->e < 1 - emax) {
		if (!(FP->cw & UE)) {
			except(UE);
			return (-1);
		}
		tiny = 1;
		k = 1 - emax - x->e;
		xshr(x->m, 5, k > 81 ? 81 : k);
		x->e = 1 - emax;
	}
	k = lowbits(x->m, n);
	if (k) {
		FP->sw |= PE;
		if (tiny)
			FP->sw |= UE;
		big = rndaway(k, x->s, bit(x->m, n));
		clrlow(x->m, n);
		if (big && addbit(x->m, n)) {
			x->m[4] = 0x8000;
			x->e++;
		}
	}
	if (tiny && xnlz(x->m, 5) == 80) {
		x->c = XZERO;
		x->e = 0;
	}
	if (x->e > emax) {
		if (except(OE))
			return (-1);
		FP->sw |= PE;
		/*
		 * The 287 gives infinity when rounding to nearest or toward
		 * 0, and the largest number when rounding the other way.
		 */
		switch (FP->cw & CW_RC) {
		case RC_UP:
			big = x->s;
			break;
		case RC_DOWN:
			big = !x->s;
			break;
		default:
			big = 0;
		}
		if (big) {
			x->m[0] = x->m[1] = x->m[2] = x->m[3] = x->m[4] = 0xFFFF;
			clrlow(x->m, n);
			x->e = emax;
		} else
			x->c = XINF;
	}
	return (0);
}

/* The precision control's number of bits */
static int
prec()
{
	switch (FP->cw & CW_PC) {
	case 0x0000:
		return (24);
	case 0x0200:
		return (53);
	}
	return (64);
}

/*
 * Formats.  Each unpack gives an XNUM a normalized significand; a
 * denormal operand sets DE.  Each pack takes a number already rounded
 * for its format.
 */

/* From the 287's 80-bit format: a register, or memory */
static void
unpack80(x, r)
	register struct xf *x;
	register struct fpreg *r;
{
	register int e;

	x->m[0] = 0;
	x->m[1] = r->m[0];
	x->m[2] = r->m[1];
	x->m[3] = r->m[2];
	x->m[4] = r->m[3];
	x->s = r->se >> 15;
	e = r->se & 0x7FFF;
	x->e = 0;
	if (e == 0x7FFF) {
		x->c = x->m[4] == 0x8000 && !x->m[3] && !x->m[2] && !x->m[1] ?
		    XINF : XNAN;
		return;
	}
	x->c = XNUM;
	if (e == 0) {
		if (xnlz(x->m, 5) == 80) {
			x->c = XZERO;
			return;
		}
		FP->sw |= DE;
		e = 1;
	}
	x->e = e - 16383;
	norm(x);
}

static void
pack80(r, x)
	register struct fpreg *r;
	register struct xf *x;
{
	register int e;

	r->m[0] = x->m[1];
	r->m[1] = x->m[2];
	r->m[2] = x->m[3];
	r->m[3] = x->m[4];
	switch (x->c) {
	case XZERO:
		r->m[0] = r->m[1] = r->m[2] = r->m[3] = 0;
		e = 0;
		break;
	case XINF:
		r->m[0] = r->m[1] = r->m[2] = 0;
		r->m[3] = 0x8000;
		/* FALLTHROUGH */
	case XNAN:
		e = 0x7FFF;
		break;
	default:
		e = (x->m[4] & 0x8000) ? x->e + 16383 : 0;
	}
	r->se = (x->s << 15) | e;
}

/* The tag for a register holding r */
static int
tagof(r)
	register struct fpreg *r;
{
	register int e = r->se & 0x7FFF;

	if (e == 0x7FFF)
		return (TSPEC);
	if (e == 0)
		return ((r->m[0] | r->m[1] | r->m[2] | r->m[3]) ? TSPEC : TZERO);
	return (TVALID);
}

/*
 * From short (fb 8, w 2) or long (fb 11, w 4) real: fb is the width of
 * the exponent, and the w words hold the number.
 */
static void
unpackr(x, v, fb, nw)
	register struct xf *x;
	register u_short *v;
	int fb, nw;
{
	register int i, e;
	int emax = (1 << (fb - 1)) - 1;

	x->m[0] = x->m[1] = x->m[2] = x->m[3] = x->m[4] = 0;
	for (i = 0; i < nw; i++)
		x->m[i + 5 - nw] = v[i];
	x->s = v[nw - 1] >> 15;
	e = (v[nw - 1] >> (15 - fb)) & (2 * emax + 1);
	x->m[4] &= (1 << (15 - fb)) - 1;
	xshl(x->m, 5, fb);
	x->e = 0;
	if (e == 2 * emax + 1) {
		x->c = xnlz(x->m, 5) == 80 ? XINF : XNAN;
		x->m[4] |= 0x8000;
		return;
	}
	x->c = XNUM;
	if (e == 0) {
		if (xnlz(x->m, 5) == 80) {
			x->c = XZERO;
			return;
		}
		FP->sw |= DE;
		x->e = 1 - emax;
		norm(x);
		return;
	}
	x->m[4] |= 0x8000;
	x->e = e - emax;
}

static void
packr(v, x, fb, nw)
	register u_short *v;
	register struct xf *x;
	int fb, nw;
{
	register int i, e;
	int emax = (1 << (fb - 1)) - 1;
	u_short t[5];

	for (i = 0; i < 5; i++)
		t[i] = x->m[i];
	switch (x->c) {
	case XZERO:
		e = 0;
		t[0] = t[1] = t[2] = t[3] = t[4] = 0;
		break;
	case XINF:
		e = 2 * emax + 1;
		t[0] = t[1] = t[2] = t[3] = 0;
		t[4] = 0x8000;
		break;
	case XNAN:
		e = 2 * emax + 1;
		break;
	default:
		e = (t[4] & 0x8000) ? x->e + emax : 0;
	}
	xshr(t, 5, fb);
	t[4] &= (1 << (15 - fb)) - 1;
	if (x->c == XNAN && !(t[4] | t[3] | (nw == 4 ? t[2] | t[1] : 0)))
		t[4] = 1 << (14 - fb);	/* keep it a NaN */
	t[4] |= (x->s << 15) | (e << (15 - fb));
	for (i = 0; i < nw; i++)
		v[i] = t[i + 5 - nw];
}

/* From a binary integer of nw words */
static void
unpacki(x, v, nw)
	register struct xf *x;
	register u_short *v;
	int nw;
{
	register int i;
	int c = 1;

	x->m[0] = x->m[1] = x->m[2] = x->m[3] = x->m[4] = 0;
	x->s = v[nw - 1] >> 15;
	for (i = 0; i < nw; i++) {
		x->m[i + 1] = v[i];
		if (x->s) {		/* the magnitude */
			x->m[i + 1] = ~v[i] + c;
			if (x->m[i + 1])
				c = 0;
		}
	}
	x->c = XNUM;
	x->e = 63;
	norm(x);
}

/*
 * Round an XNUM to an integer by the control word.  The magnitude goes
 * in words 1 to 4 of t.  Returns -1 if the integer needs more than 64
 * bits.
 */
static int
roundint(x, t)
	register struct xf *x;
	register u_short *t;
{
	register int i, k;

	if (x->e > 63)
		return (-1);
	for (i = 0; i < 5; i++)
		t[i] = x->m[i];
	k = 63 - x->e;
	xshr(t, 5, k > 81 ? 81 : k);
	k = lowbits(t, 16);
	if (k) {
		FP->sw |= PE;
		i = rndaway(k, x->s, t[1] & 1);
		t[0] = 0;
		if (i && addbit(t, 16))
			return (-1);
	}
	return (0);
}

/*
 * The arithmetic on numbers that are not 0, infinite or NaNs.  Each
 * result is exact to 80 bits, with the lowest bit set if anything
 * below those 80 bits is not 0, ready to be rounded.
 */
static void
addm(r, a, b)
	struct xf *r, *a, *b;
{
	struct xf p, q;
	int d;

	p = *a;
	q = *b;
	if (p.e < q.e || (p.e == q.e && xcmp(p.m, q.m, 5) < 0)) {
		p = *b;
		q = *a;
	}
	d = p.e - q.e;
	xshr(q.m, 5, d > 81 ? 81 : d);
	if (p.s == q.s) {
		if (xadd(p.m, q.m, 5)) {
			xshr(p.m, 5, 1);
			p.m[4] |= 0x8000;
			p.e++;
		}
	} else {
		xsub(p.m, q.m, 5);
		norm(&p);
		if (p.c == XZERO)	/* x - x: +0, or -0 rounding down */
			p.s = (FP->cw & CW_RC) == RC_DOWN;
	}
	*r = p;
}

/* Keep an exponent in range for an int while a result is worked out. */
static int
clampe(e)
	long e;
{
	if (e > 30000)
		return (30000);
	if (e < -30000)
		return (-30000);
	return ((int)e);
}

static void
mulm(r, a, b)
	struct xf *r, *a, *b;
{
	u_short p[10];
	long e;
	register int i;

	xmul(p, a->m, b->m);
	e = (long)a->e + b->e;
	if (p[9] & 0x8000)
		e++;
	else
		xshl(p, 10, 1);
	for (i = 0; i < 5; i++)
		r->m[i] = p[i + 5];
	if (p[0] | p[1] | p[2] | p[3] | p[4])
		r->m[0] |= 1;
	r->e = clampe(e);
	r->s = a->s ^ b->s;
	r->c = XNUM;
}

static void
divm(r, a, b)
	struct xf *r, *a, *b;
{
	u_short q[5];
	long e;
	register int i;

	xdiv(q, a->m, b->m);
	e = (long)a->e - b->e;
	if (!(q[4] & 0x8000)) {
		xshl(q, 5, 1);
		e--;
	}
	for (i = 0; i < 5; i++)
		r->m[i] = q[i];
	r->e = clampe(e);
	r->s = a->s ^ b->s;
	r->c = XNUM;
}

/*
 * The square root, a bit at a time.  The significand m is taken as an
 * 80-bit integer, and N = m * 2^80 if the exponent is odd, m * 2^79 if
 * it is even.  The integer square root of N has 80 bits.
 */
static void
sqrtm(r, a)
	struct xf *r, *a;
{
	u_short n[10], rm[6], t[6], q[6];
	register int i, k;

	for (i = 0; i < 5; i++) {
		n[i] = 0;
		n[i + 5] = a->m[i];
	}
	if (!(a->e & 1))
		xshr(n, 10, 1);
	for (i = 0; i < 6; i++)
		rm[i] = q[i] = 0;
	for (k = 0; k < 80; k++) {
		xshl(rm, 6, 2);
		rm[0] |= n[9] >> 14;
		xshl(n, 10, 2);
		for (i = 0; i < 6; i++)
			t[i] = q[i];
		xshl(t, 6, 2);
		t[0] |= 1;
		xshl(q, 6, 1);
		if (xcmp(rm, t, 6) >= 0) {
			xsub(rm, t, 6);
			q[0] |= 1;
		}
	}
	for (i = 0; i < 5; i++)
		r->m[i] = q[i];
	if (xnlz(rm, 6) != 96)
		r->m[0] |= 1;
	r->e = (a->e & 1) ? (a->e - 1) / 2 : a->e / 2;
	r->s = 0;
	r->c = XNUM;
}

/*
 * The same with 0 allowed, for the emulator's own sums: unrounded, and
 * rounding to nearest when two such results are added and they cancel.
 */
static void
xaddx(r, a, b)
	struct xf *r, *a, *b;
{
	if (a->c == XZERO)
		*r = *b;
	else if (b->c == XZERO)
		*r = *a;
	else
		addm(r, a, b);
}

static void
xmulx(r, a, b)
	struct xf *r, *a, *b;
{
	if (a->c == XZERO || b->c == XZERO)
		xzero(r, a->s ^ b->s);
	else
		mulm(r, a, b);
}

static void
xdivx(r, a, b)
	struct xf *r, *a, *b;
{
	if (a->c == XZERO)
		xzero(r, a->s ^ b->s);
	else
		divm(r, a, b);
}

/* x = x / n, for a small positive integer n */
static void
xdivi(x, n)
	register struct xf *x;
	int n;
{
	u_short w[6];
	register int i;

	if (x->c != XNUM)
		return;
	w[0] = 0;
	for (i = 0; i < 5; i++)
		w[i + 1] = x->m[i];
	if (xdivw(w, 6, n))
		w[0] |= 1;
	i = xnlz(w, 6);
	xshl(w, 6, i);
	x->e -= i;
	for (i = 0; i < 5; i++)
		x->m[i] = w[i + 1];
	if (w[0])
		x->m[0] |= 1;
}

/*
 * The 287's arithmetic: op is the reg field of the instruction, 0 add,
 * 1 multiply, 4 a - b, 5 b - a, 6 a / b, 7 b / a.  Infinities, zeros
 * and NaNs give what the 287's tables 1-10 and 1-12 give.  The result
 * is rounded by the precision control.  Returns 0, or -1 if the result
 * is not to be stored.  r may be a or b: the caller passes a, and for
 * b - a and b / a the two change places.  So a result's sign is worked
 * out before anything is stored through r.
 */
static int
arith(op, a, b, r)
	int op;
	struct xf *a, *b, *r;
{
	struct xf *t;
	int proj = !(FP->cw & CW_IC), s;

	if (op == 5 || op == 7) {
		t = a;
		a = b;
		b = t;
		op--;
	}
	if (a->c == XNAN || b->c == XNAN)
		return (nanres(r, a, b));
	switch (op) {
	case 4:				/* a - b is a + -b */
		b->s ^= 1;
		/* FALLTHROUGH */
	case 0:
		if (a->c == XINF && b->c == XINF) {
			if (proj || a->s != b->s)
				return (invalid(r));
			*r = *a;
			return (0);
		}
		if (a->c == XINF || b->c == XZERO) {
			s = a->s;
			if (a->c == XZERO && a->s != b->s)	/* 0 + -0 */
				s = (FP->cw & CW_RC) == RC_DOWN;
			*r = *a;
			r->s = s;
		} else if (b->c == XINF || a->c == XZERO)
			*r = *b;
		else
			addm(r, a, b);
		break;
	case 1:
		if (a->c == XINF || b->c == XINF) {
			if (a->c == XZERO || b->c == XZERO)
				return (invalid(r));
			r->s = a->s ^ b->s;
			r->c = XINF;
			r->e = 0;
			return (0);
		}
		xmulx(r, a, b);
		break;
	case 6:
		s = a->s ^ b->s;
		if (a->c == XINF) {
			if (b->c == XINF)
				return (invalid(r));
			*r = *a;
			r->s = s;
			return (0);
		}
		if (b->c == XZERO) {
			if (a->c == XZERO)
				return (invalid(r));
			if (except(ZE))
				return (-1);
			r->c = XINF;
			r->s = s;
			return (0);
		}
		if (b->c == XINF) {
			xzero(r, s);
			return (0);
		}
		xdivx(r, a, b);
		break;
	}
	return (xround(r, prec(), EMAX));
}

/*
 * Compare a with b.  Returns 0, 1 or -1 as a is equal to, above or below
 * b, or 2 if they cannot be compared, after an invalid operation: a NaN,
 * or a projective infinity with anything but infinity.
 */
static int
cmp(a, b)
	register struct xf *a, *b;
{
	register int k;

	if (a->c == XNAN || b->c == XNAN ||
	    (!(FP->cw & CW_IC) && (a->c == XINF) != (b->c == XINF))) {
		FP->sw |= IE;
		return (2);
	}
	if (a->c == XINF && b->c == XINF && !(FP->cw & CW_IC))
		return (0);
	if (a->c == XZERO && b->c == XZERO)
		return (0);
	if (a->c == XZERO)
		return (b->s ? 1 : -1);
	if (b->c == XZERO || a->s != b->s)
		return (a->s ? -1 : 1);
	if (a->c == XINF || b->c == XINF)
		k = (a->c == XINF) - (b->c == XINF);
	else if (a->e != b->e)
		k = a->e > b->e ? 1 : -1;
	else
		k = xcmp(a->m, b->m, 5);
	return (a->s ? -k : k);
}

/* Set C3, C2 and C0 from cmp. */
static void
setcc(k)
	int k;
{
	register struct fpstate *f = FP;

	f->sw &= ~(C3 | C2 | C0);
	if (k == 0)
		f->sw |= C3;
	else if (k < 0)
		f->sw |= C0;
	else if (k == 2)
		f->sw |= C3 | C2 | C0;
}

/*
 * The register stack.  The registers are kept in stack order, so TOP
 * moving turns them by one place.  The tags are kept for the physical
 * registers, as the 287 keeps them.
 */
static int
tag(i)
	int i;
{
	register struct fpstate *f = FP;

	return ((f->tw >> (((TOP(f) + i) & 7) << 1)) & 3);
}

static void
settag(i, t)
	int i, t;
{
	register struct fpstate *f = FP;
	register int sh;

	sh = ((TOP(f) + i) & 7) << 1;
	f->tw = (f->tw & ~(3 << sh)) | (t << sh);
}

/* Turn the stack: a push (down) or a pop.  The tags do not change. */
static void
turn(down)
	int down;
{
	register struct fpstate *f = FP;
	struct fpreg r;
	register int top = TOP(f);

	if (down) {
		r = f->st[7];
		bcopy((caddr_t)&f->st[0], (caddr_t)&f->st[1],
		    7 * sizeof (struct fpreg));
		f->st[0] = r;
		top--;
	} else {
		r = f->st[0];
		bcopy((caddr_t)&f->st[1], (caddr_t)&f->st[0],
		    7 * sizeof (struct fpreg));
		f->st[7] = r;
		top++;
	}
	f->sw = (f->sw & ~TOPMASK) | ((top & 7) << 11);
}

static void
pop()
{
	settag(0, TEMPTY);
	turn(0);
}

/*
 * Unpack ST(i).  An empty register is a stack underflow, an invalid
 * operation.  Returns 0, with the real indefinite in x if the invalid
 * operation is masked, or -1 if it is not masked.
 */
static int
getst(i, x)
	int i;
	struct xf *x;
{
	if (tag(i) == TEMPTY)
		return (invalid(x));
	unpack80(x, &FP->st[i]);
	return (0);
}

/* Store x, already rounded, in ST(i), and tag it. */
static void
putst(i, x)
	int i;
	struct xf *x;
{
	pack80(&FP->st[i], x);
	settag(i, tagof(&FP->st[i]));
}

/*
 * Push x.  ST(7) not being empty is a stack overflow: the real
 * indefinite is pushed if the invalid operation is masked.  Returns 0,
 * or -1 if it is not masked, and then the stack is as it was.
 */
static int
push(x)
	struct xf *x;
{
	struct xf ind;

	if (tag(7) != TEMPTY) {
		if (invalid(&ind))
			return (-1);
		x = &ind;
	}
	turn(1);
	putst(0, x);
	return (0);
}

/*
 * The same for a register image, as FLD of temporary real or of ST(i)
 * pushes it.  The image is copied before the stack turns.
 */
static int
pushr(r)
	struct fpreg *r;
{
	struct xf ind;
	struct fpreg v;

	if (tag(7) != TEMPTY) {
		if (invalid(&ind))
			return (-1);
		turn(1);
		putst(0, &ind);
		return (0);
	}
	v = *r;
	turn(1);
	FP->st[0] = v;
	settag(0, tagof(&v));
	return (0);
}

/*
 * Is the stack full, so that a push would overflow it?  Returns -1 if
 * so and the invalid operation is unmasked, when nothing is to change.
 */
static int
full()
{
	struct xf x;

	return (tag(7) != TEMPTY && invalid(&x));
}

/* FST and FSTP to ST(i) */
static void
fstreg(i, pp)
	int i, pp;
{
	struct xf x;
	register struct fpstate *f = FP;

	if (tag(0) == TEMPTY) {
		if (invalid(&x))
			return;
		putst(i, &x);
	} else {
		f->st[i] = f->st[0];
		settag(i, tagof(&f->st[i]));
	}
	if (pp)
		pop();
}

/* FINIT */
static void
finit()
{
	register struct fpstate *f = FP;

	f->cw = 0x037F;
	f->sw = 0;
	f->tw = 0xFFFF;
	f->ip = f->cs = f->dp = f->ds = 0;
}

/*
 * The emulator's own series.  Each term is worked out to 80 bits and
 * the sum goes on until a term no longer counts.
 */

/*
 * z + z^3/3 + z^5/5 + ..., which is atanh(z), or with alt, z - z^3/3 +
 * z^5/5 - ..., which is atan(z).
 */
static void
oddser(r, z, alt)
	struct xf *r, *z;
	int alt;
{
	struct xf z2, p, t;
	register int k;

	*r = *z;
	if (z->c != XNUM)
		return;
	xmulx(&z2, z, z);
	z2.s = alt;
	p = *z;
	for (k = 3; k < 200; k += 2) {
		xmulx(&p, &p, &z2);
		t = p;
		xdivi(&t, k);
		if (t.c != XNUM || t.e < r->e - 82)
			break;
		xaddx(r, r, &t);
	}
}

/* e^t - 1, for |t| < 1 */
static void
xexpm1(r, t)
	struct xf *r, *t;
{
	struct xf term;
	register int k;

	*r = *t;
	if (t->c != XNUM)
		return;
	term = *t;
	for (k = 2; k < 60; k++) {
		xmulx(&term, &term, t);
		xdivi(&term, k);
		if (term.c != XNUM || term.e < r->e - 82)
			break;
		xaddx(r, r, &term);
	}
}

/* sin t (first 1) and cos t (first 0), from their series */
static void
xsincos(r, t, first)
	struct xf *r, *t;
	int first;
{
	struct xf t2, term;
	register int k;

	xmulx(&t2, t, t);
	t2.s = 1;
	if (first)
		term = *t;
	else
		xint(&term, 1);
	*r = term;
	for (k = 1 + first; k < 60; k += 2) {
		xmulx(&term, &term, &t2);
		xdivi(&term, k * (k + 1));
		if (term.c != XNUM || term.e < r->e - 82)
			break;
		xaddx(r, r, &term);
	}
}

static void
xc(x, n)
	struct xf *x;
	int n;
{
	xconst(x, n);
	x->s = 0;
	x->c = XNUM;
}

/* log2(1 + x), with x given (sum 0), or log2(x) (sum 1) */
static void
log2x(r, x, sum)
	struct xf *r, *x;
	int sum;
{
	struct xf m, one, n, d, l;
	int e = 0;

	xint(&one, 1);
	if (sum) {			/* x = m 2^e, and (m - 1) / (m + 1) */
		m = *x;
		e = m.e;
		m.e = 0;
		xc(&l, XC_SQRT2);
		if (xcmp(m.m, l.m, 5) > 0) {
			m.e = -1;
			e++;
		}
		xaddx(&d, &m, &one);
		one.s = 1;
		xaddx(&n, &m, &one);
	} else {			/* x / (x + 2) */
		n = *x;
		one.e = 1;
		xaddx(&d, x, &one);
	}
	xdivx(&m, &n, &d);
	oddser(&n, &m, 0);			/* 2 log2(e) atanh */
	if (n.c == XNUM)
		n.e++;
	xc(&l, XC_L2E);
	xmulx(r, &n, &l);
	xint(&l, e);
	xaddx(r, r, &l);
}

/*
 * atan(y / x), in the quadrant of (x, y), as a 387's FPATAN gives it.
 * On a 287, 0 <= y < x.
 */
static void
atan2x(r, y, x)
	struct xf *r, *y, *x;
{
	struct xf a, b, t, k, one;
	int swap = 0, half = 0;

	a = *y;
	b = *x;
	a.s = b.s = 0;
	if (a.c == XZERO) {
		if (x->s)
			xc(r, XC_PI);
		else
			xzero(r, 0);
		r->s = y->s;
		return;
	}
	if (b.c == XZERO || cmp(&a, &b) > 0) {
		t = a;
		a = b;
		b = t;
		swap = 1;
	}
	xdivx(&t, &a, &b);			/* in [0, 1] */
	xc(&k, XC_SQRT2);			/* tan(pi/8) = sqrt(2) - 1 */
	xint(&one, -1);
	xaddx(&k, &k, &one);
	if (t.c == XNUM && cmp(&t, &k) > 0) {
		one.s = 1;			/* (t - 1) / (t + 1) */
		xaddx(&a, &t, &one);
		one.s = 0;
		xaddx(&b, &t, &one);
		xdivx(&t, &a, &b);
		half = 1;
	}
	oddser(r, &t, 1);
	xc(&k, XC_PI);
	if (half) {
		k.e -= 2;			/* + pi/4 */
		xaddx(r, r, &k);
		k.e += 2;
	}
	if (swap) {				/* pi/2 - r */
		k.e--;
		r->s ^= 1;
		xaddx(r, r, &k);
		k.e++;
	}
	if (x->s) {				/* pi - r */
		r->s ^= 1;
		xaddx(r, r, &k);
	}
	r->s = y->s;
}

/*
 * The partial remainder of a by b, both XNUMs, as FPREM gives it.  The
 * quotient's bits are worked out one at a time, up to 64 of them.  If
 * those bits are the whole quotient, the remainder is complete, and its
   last three
 * bits go in C0, C3 and C1.  Otherwise C2 says that FPREM must be run
 * again.  The remainder is exact.
 */
static void
fprem(a, b)
	register struct xf *a;
	struct xf *b;
{
	u_short x[6], y[6];
	register int i, n;
	int d;
	u_short q = 0;
	register struct fpstate *f = FP;

	f->sw &= ~(C3 | C2 | C1 | C0);
	d = a->e - b->e;
	if (d < 0)
		return;
	n = d < 64 ? d : 63;
	for (i = 0; i < 5; i++) {
		x[i] = a->m[i];
		y[i] = b->m[i];
	}
	x[5] = y[5] = 0;
	for (i = 0;; i++) {
		q <<= 1;
		if (xcmp(x, y, 6) >= 0) {
			xsub(x, y, 6);
			q |= 1;
		}
		if (i == n)
			break;
		xshl(x, 6, 1);
	}
	for (i = 0; i < 5; i++)
		a->m[i] = x[i];
	a->e -= n;
	norm(a);
	if (n < d)
		f->sw |= C2;
	else {
		if (q & 1)
			f->sw |= C1;
		if (q & 2)
			f->sw |= C3;
		if (q & 4)
			f->sw |= C0;
	}
}

/* FIST and FISTP: store ST(0) as an integer of nw words. */
static int
fist(nw, pp)
	int nw, pp;
{
	struct xf x;
	u_short t[5], v[4];
	register int i, ok = 0;
	register struct fpstate *f = FP;
	int pe = f->sw & PE;

	if (getst(0, &x))
		return (0);
	for (i = 0; i < 4; i++)
		v[i] = 0;
	if (x.c == XZERO)
		ok = 1;
	else if (x.c == XNUM && roundint(&x, t) == 0) {
		/* below 2^(16 nw - 1), or equal to it if negative */
		ok = 1;
		for (i = nw + 1; i < 5; i++)
			if (t[i])
				ok = 0;
		if (ok && t[nw] >= 0x8000) {
			if (t[nw] != 0x8000 || !x.s)
				ok = 0;
			for (i = 1; i < nw; i++)
				if (t[i])
					ok = 0;
		}
		if (ok) {
			for (i = 0; i < nw; i++)
				v[i] = t[i + 1];
			if (x.s) {			/* negate */
				for (i = 0; i < nw; i++)
					v[i] = ~v[i];
				for (i = 0; i < nw && ++v[i] == 0; i++)
					;
			}
		}
	}
	if (!ok) {			/* IE, and not PE */
		f->sw = (f->sw & ~PE) | pe;
		if (except(IE))
			return (0);
		v[nw - 1] = 0x8000;		/* integer indefinite */
	}
	if (wr((caddr_t)v, 2 * nw))
		return (SIGSEGV);
	if (pp)
		pop();
	return (0);
}

/* FBLD: push a packed decimal integer */
static int
fbld()
{
	u_char b[10];
	u_short t[5];
	struct xf x;
	register int i;

	if (rd((caddr_t)b, 10))
		return (SIGSEGV);
	t[0] = t[1] = t[2] = t[3] = t[4] = 0;
	for (i = 8; i >= 0; i--)
		xmulw(&t[1], 4, 100, (b[i] >> 4) * 10 + (b[i] & 15));
	for (i = 0; i < 5; i++)
		x.m[i] = t[i];
	x.s = b[9] >> 7;
	x.e = 63;
	x.c = XNUM;
	norm(&x);
	push(&x);
	return (0);
}

/* FBSTP: store ST(0) as a packed decimal integer, and pop */
static int
fbstp()
{
	u_char b[10];
	u_short t[5], lim[5];
	struct xf x;
	register int i, r;
	int ok = 1, pe = FP->sw & PE;

	if (getst(0, &x))
		return (0);
	for (i = 0; i < 10; i++)
		b[i] = 0;
	if (x.c == XNUM) {
		lim[0] = lim[1] = 0;		/* 10^18 */
		lim[2] = 0xA764;
		lim[3] = 0xB6B3;
		lim[4] = 0x0DE0;
		if (roundint(&x, t) || xcmp(t, lim, 5) >= 0)
			ok = 0;
		else
			for (i = 0; i < 9; i++) {
				r = xdivw(&t[1], 4, 100);
				b[i] = ((r / 10) << 4) | (r % 10);
			}
	} else if (x.c != XZERO)
		ok = 0;
	b[9] = x.s << 7;
	if (!ok) {			/* IE, and not PE */
		FP->sw = (FP->sw & ~PE) | pe;
		if (except(IE))
			return (0);
		for (i = 0; i < 8; i++)		/* packed decimal indefinite */
			b[i] = 0;
		b[8] = b[9] = 0xFF;
	}
	if (wr((caddr_t)b, 10))
		return (SIGSEGV);
	pop();
	return (0);
}

/*
 * FST, FSTP to short (nw 2) or long (nw 4) real: ST(0), rounded to the
 * format.  A register image (nw 5) is stored as it is.
 */
static int
fst(nw, pp)
	int nw, pp;
{
	struct xf x;
	u_short v[5];
	register int i;

	if (nw == 5) {
		if (tag(0) == TEMPTY) {
			if (invalid(&x))
				return (0);
			pack80((struct fpreg *)v, &x);
		} else
			for (i = 0; i < 5; i++)
				v[i] = ((u_short *)&FP->st[0])[i];
	} else {
		if (getst(0, &x))
			return (0);
		if (nw == 2 ? xround(&x, 24, 127) : xround(&x, 53, 1023))
			return (0);
		packr(v, &x, nw == 2 ? 8 : 11, nw);
	}
	if (wr((caddr_t)v, 2 * nw))
		return (SIGSEGV);
	if (pp)
		pop();
	return (0);
}

/* FXCH */
static void
fxch(i)
	int i;
{
	struct xf x;
	struct fpreg r;
	register struct fpstate *f = FP;

	if (tag(0) == TEMPTY || tag(i) == TEMPTY) {
		if (invalid(&x))
			return;
		if (tag(0) == TEMPTY)
			putst(0, &x);
		if (tag(i) == TEMPTY)
			putst(i, &x);
	}
	r = f->st[0];
	f->st[0] = f->st[i];
	f->st[i] = r;
	settag(0, tagof(&f->st[0]));
	settag(i, tagof(&f->st[i]));
}

/* FXAM: the class of ST(0) in the condition codes */
static void
fxam()
{
	register struct fpstate *f = FP;
	register struct fpreg *r = &f->st[0];
	register int c, e = r->se & 0x7FFF;

	c = r->se & 0x8000 ? C1 : 0;
	if (tag(0) == TEMPTY)
		c |= C3 | C0;
	else if (e == 0x7FFF)
		c |= r->m[3] == 0x8000 && !(r->m[2] | r->m[1] | r->m[0]) ?
		    C2 | C0 : C0;
	else if (e == 0)
		c |= (r->m[3] | r->m[2] | r->m[1] | r->m[0]) ? C3 | C2 : C3;
	else if (r->m[3] & 0x8000)
		c |= C2;
	f->sw = (f->sw & ~(C3 | C2 | C1 | C0)) | c;
}

/*
 * Store x in ST(i), and pop if pp, unless bad says that an unmasked
 * exception keeps x from being stored.
 */
static void
result(i, x, bad, pp)
	int i;
	struct xf *x;
	int bad, pp;
{
	if (bad)
		return;
	putst(i, x);
	if (pp)
		pop();
}

/*
 * The instructions with no memory operand that D9 begins, from D9 E0 on:
 * the sign, tests, constants and the transcendentals.  a is ST(0).
 */
static int
d9ops(op)
	int op;
{
	struct xf a, b, r;
	register struct fpstate *f = FP;
	register int k;
	int two;

	switch (op) {
	case 0xE2:				/* not the 287's */
	case 0xE3:
	case 0xE6:
	case 0xE7:
	case 0xEF:
	case 0xF5:
	case 0xFB:
	case 0xFE:
	case 0xFF:
		return (SIGILL);
	case 0xE0:				/* FCHS */
	case 0xE1:				/* FABS */
		if (tag(0) == TEMPTY) {
			if (!invalid(&r))
				putst(0, &r);
		} else if (op == 0xE0)
			f->st[0].se ^= 0x8000;
		else
			f->st[0].se &= 0x7FFF;
		return (0);
	case 0xE4:				/* FTST */
		if (getst(0, &a))
			return (0);
		xzero(&b, 0);
		setcc(cmp(&a, &b));
		return (0);
	case 0xE5:				/* FXAM */
		fxam();
		return (0);
	case 0xE8:				/* FLD1 */
		xint(&r, 1);
		push(&r);
		return (0);
	case 0xE9:				/* FLDL2T, FLDL2E, FLDPI, */
	case 0xEA:				/* FLDLG2, FLDLN2 */
	case 0xEB:
	case 0xEC:
	case 0xED:
		k = op == 0xE9 ? XC_L2T : op == 0xEA ? XC_L2E :
		    op == 0xEB ? XC_PI : op == 0xEC ? XC_LG2 : XC_LN2;
		xc(&r, k);			/* rounded to nearest */
		k = r.m[0] & 0x8000;
		r.m[0] = 0;
		if (k)
			addbit(r.m, 16);
		push(&r);
		return (0);
	case 0xEE:				/* FLDZ */
		xzero(&r, 0);
		push(&r);
		return (0);
	case 0xF6:				/* FDECSTP */
		turn(1);
		return (0);
	case 0xF7:				/* FINCSTP */
		turn(0);
		return (0);
	}

	/* The instructions left are on ST(0), and some on ST(1). */
	if (getst(0, &a))
		return (0);
	two = op == 0xF1 || op == 0xF3 || op == 0xF8 || op == 0xF9 ||
	    op == 0xFD;
	if (two && getst(1, &b))
		return (0);
	if (a.c == XNAN || (two && b.c == XNAN)) {
		k = nanres(&r, &a, two ? &b : &a);
		if (op == 0xF1 || op == 0xF3 || op == 0xF9)
			result(1, &r, k, 1);
		else if (op == 0xF2 || op == 0xF4) {
			if (!k && !full()) {
				putst(0, &r);
				push(&r);
			}
		} else
			result(0, &r, k, 0);
		return (0);
	}
	switch (op) {
	case 0xF0:				/* F2XM1: 2^x - 1 */
		if (a.c != XNUM)
			break;
		xc(&b, XC_LN2);
		xmulx(&r, &a, &b);
		xexpm1(&a, &r);
		result(0, &a, xround(&a, 64, EMAX), 0);
		return (0);
	case 0xF1:				/* FYL2X: y log2(x) */
	case 0xF9:				/* FYL2XP1: y log2(x + 1) */
		if (a.c == XNUM && (op == 0xF9 || !a.s) && b.c != XINF) {
			log2x(&r, &a, op == 0xF1);
			xmulx(&r, &r, &b);
			k = xround(&r, 64, EMAX);
		} else if (a.c == XZERO && op == 0xF9) {
			xzero(&r, a.s ^ b.s);
			k = 0;
		} else
			k = invalid(&r);
		result(1, &r, k, 1);
		return (0);
	case 0xF2:				/* FPTAN */
		if (full())
			return (0);
		if (a.c == XINF) {
			if (invalid(&r))
				return (0);
			putst(0, &r);
			push(&r);
			return (0);
		}
		if (a.c == XNUM) {
			xsincos(&r, &a, 1);
			xsincos(&b, &a, 0);
			xdivx(&a, &r, &b);
			if (xround(&a, 64, EMAX))
				return (0);
		}
		putst(0, &a);
		xint(&r, 1);
		push(&r);
		return (0);
	case 0xF3:				/* FPATAN: atan(ST(1) / ST(0)) */
		if (a.c == XINF || b.c == XINF)
			k = invalid(&r);
		else {
			atan2x(&r, &b, &a);
			k = xround(&r, 64, EMAX);
		}
		result(1, &r, k, 1);
		return (0);
	case 0xF4:				/* FXTRACT */
		if (full())
			return (0);
		if (a.c == XINF) {
			if (invalid(&r))
				return (0);
			putst(0, &r);
			push(&r);
			return (0);
		}
		if (a.c == XZERO) {		/* the 287: two zeros */
			push(&a);
			return (0);
		}
		xint(&r, a.e);
		putst(0, &r);
		a.e = 0;
		push(&a);
		return (0);
	case 0xF8:				/* FPREM */
		if (a.c == XINF || b.c == XZERO) {
			k = invalid(&r);
			if (!k)
				f->sw &= ~(C3 | C2 | C1 | C0);
			result(0, &r, k, 0);
			return (0);
		}
		f->sw &= ~(C3 | C2 | C1 | C0);
		if (a.c == XZERO || b.c == XINF)
			return (0);
		fprem(&a, &b);
		result(0, &a, xround(&a, 64, EMAX), 0);
		return (0);
	case 0xFA:				/* FSQRT */
		if (a.c == XZERO)
			return (0);
		if (a.s || (a.c == XINF && !(f->cw & CW_IC))) {
			result(0, &r, invalid(&r), 0);
			return (0);
		}
		if (a.c == XNUM) {
			sqrtm(&r, &a);
			result(0, &r, xround(&r, prec(), EMAX), 0);
		}
		return (0);
	case 0xFC:				/* FRNDINT */
		if (a.c != XNUM || a.e >= 63)
			return (0);
		{
			u_short t[5];

			roundint(&a, t);
			for (k = 0; k < 5; k++)
				r.m[k] = t[k];
			r.s = a.s;
			r.e = 63;
			r.c = XNUM;
			norm(&r);
			putst(0, &r);
		}
		return (0);
	case 0xFD:				/* FSCALE: ST(0) * 2^ST(1) */
		if (b.c == XINF) {
			if (a.c == XINF || a.c == XNUM)
				result(0, &r, invalid(&r), 0);
			return (0);
		}
		if (a.c != XNUM || b.c != XNUM)
			return (0);
		if (b.e > 14)
			k = 32767;
		else if (b.e < 0)
			k = 0;
		else
			k = b.m[4] >> (15 - b.e);
		a.e = clampe((long)a.e + (b.s ? -k : k));
		result(0, &a, xround(&a, 64, EMAX), 0);
		return (0);
	default:
		return (SIGILL);
	}
	return (0);
}

/*
 * Run one instruction.  op is its first byte less D8; modrm its second.
 * The memory operand's address is in fsel and foff.  Returns 0 or a
 * signal.
 */
static int
exec(op, modrm)
	int op, modrm;
{
	register struct fpstate *f = FP;
	struct xf a, b;
	u_short v[5];
	register int reg, i;
	int mem, n;

	reg = (modrm >> 3) & 7;
	i = modrm & 7;
	mem = modrm < 0xC0;

	/* The arithmetic and the comparisons */
	if (!(op & 1)) {
		if (mem) {
			n = op == 0 || op == 2 ? 4 : op == 4 ? 8 : 2;
			if (rd((caddr_t)v, n))
				return (SIGSEGV);
			if (op == 0)
				unpackr(&b, v, 8, 2);
			else if (op == 4)
				unpackr(&b, v, 11, 4);
			else
				unpacki(&b, v, n / 2);
		} else if (op == 2 || (op == 6 && reg == 3 && i != 1))
			return (SIGILL);
		else if (getst(i, &b))
			return (0);
		if (getst(0, &a))
			return (0);
		if (reg == 2 || reg == 3) {		/* FCOM, FCOMP */
			setcc(cmp(&a, &b));
			if (reg == 3 || (op == 6 && !mem))
				pop();
			if (op == 6 && reg == 3 && !mem)	/* FCOMPP */
				pop();
			return (0);
		}
		if (arith(reg, &a, &b, &a))
			return (0);
		if (mem || op == 0)
			putst(0, &a);
		else {
			putst(i, &a);
			if (op == 6)
				pop();
		}
		return (0);
	}

	switch (op) {
	case 1:					/* D9 */
		if (!mem) {
			if (modrm >= 0xE0)
				return (d9ops(modrm));
			if (modrm < 0xC8) {		/* FLD ST(i) */
				if (tag(i) == TEMPTY) {
					if (!invalid(&a))
						push(&a);
				} else
					pushr(&f->st[i]);
			} else if (modrm < 0xD0)	/* FXCH */
				fxch(i);
			else if (modrm >= 0xD8)		/* FSTP ST(i) */
				fstreg(i, 1);
			else if (modrm != 0xD0)		/* FNOP is D0 */
				return (SIGILL);
			return (0);
		}
		switch (reg) {
		case 0:				/* FLD short real */
			if (rd((caddr_t)v, 4))
				return (SIGSEGV);
			unpackr(&a, v, 8, 2);
			push(&a);
			return (0);
		case 2:				/* FST, FSTP short real */
		case 3:
			return (fst(2, reg == 3));
		case 4:				/* FLDENV */
			return (rd((caddr_t)f, 14) ? SIGSEGV : 0);
		case 5:				/* FLDCW */
			return (rd((caddr_t)&f->cw, 2) ? SIGSEGV : 0);
		case 6:				/* FSTENV */
			return (wr((caddr_t)f, 14) ? SIGSEGV : 0);
		case 7:				/* FSTCW */
			return (wr((caddr_t)&f->cw, 2) ? SIGSEGV : 0);
		}
		return (SIGILL);
	case 3:					/* DB */
		if (!mem) {
			switch (modrm) {
			case 0xE0:		/* FENI, FDISI: the 8087's */
			case 0xE1:
			case 0xE4:		/* FSETPM */
				return (0);
			case 0xE2:		/* FCLEX */
				f->sw &= ~(EXC | ES | BUSY);
				return (0);
			case 0xE3:		/* FINIT */
				finit();
				return (0);
			}
			return (SIGILL);
		}
		switch (reg) {
		case 0:				/* FILD short integer */
			if (rd((caddr_t)v, 4))
				return (SIGSEGV);
			unpacki(&a, v, 2);
			push(&a);
			return (0);
		case 2:				/* FIST, FISTP short integer */
		case 3:
			return (fist(2, reg == 3));
		case 5:				/* FLD temporary real */
			if (rd((caddr_t)v, 10))
				return (SIGSEGV);
			pushr((struct fpreg *)v);
			return (0);
		case 7:				/* FSTP temporary real */
			return (fst(5, 1));
		}
		return (SIGILL);
	case 5:					/* DD */
		if (!mem) {
			if (modrm < 0xC8)		/* FFREE */
				settag(i, TEMPTY);
			else if (modrm < 0xD0)
				fxch(i);
			else if (modrm < 0xE0)		/* FST, FSTP ST(i) */
				fstreg(i, modrm >= 0xD8);
			else
				return (SIGILL);
			return (0);
		}
		switch (reg) {
		case 0:				/* FLD long real */
			if (rd((caddr_t)v, 8))
				return (SIGSEGV);
			unpackr(&a, v, 11, 4);
			push(&a);
			return (0);
		case 2:				/* FST, FSTP long real */
		case 3:
			return (fst(4, reg == 3));
		case 4:				/* FRSTOR */
			return (rd((caddr_t)f, sizeof (struct fpstate)) ?
			    SIGSEGV : 0);
		case 6:				/* FSAVE */
			if (wr((caddr_t)f, sizeof (struct fpstate)))
				return (SIGSEGV);
			finit();
			return (0);
		case 7:				/* FSTSW */
			return (wr((caddr_t)&f->sw, 2) ? SIGSEGV : 0);
		}
		return (SIGILL);
	case 7:					/* DF */
		if (!mem) {
			if (modrm < 0xC8) {		/* FFREE and pop */
				settag(i, TEMPTY);
				pop();
			} else if (modrm < 0xD0)
				fxch(i);
			else if (modrm < 0xE0)		/* FSTP ST(i) */
				fstreg(i, 1);
			else if (modrm == 0xE0)		/* FSTSW AX */
				ftf->tf_ax = f->sw;
			else
				return (SIGILL);
			return (0);
		}
		switch (reg) {
		case 0:				/* FILD word integer */
			if (rd((caddr_t)v, 2))
				return (SIGSEGV);
			unpacki(&a, v, 1);
			push(&a);
			return (0);
		case 2:				/* FIST, FISTP word integer */
		case 3:
			return (fist(1, reg == 3));
		case 4:
			return (fbld());
		case 5:				/* FILD long integer */
			if (rd((caddr_t)v, 8))
				return (SIGSEGV);
			unpacki(&a, v, 4);
			push(&a);
			return (0);
		case 6:
			return (fbstp());
		case 7:				/* FISTP long integer */
			return (fist(4, 1));
		}
		return (SIGILL);
	}
	return (SIGILL);
}

/*
 * Is this one of the instructions that leave the instruction and
 * operand pointers alone: the ones that save, load or clear the state?
 */
static int
control(op, modrm)
	int op, modrm;
{
	if (modrm < 0xC0)
		return ((op == 1 && modrm & 0x20) ||
		    (op == 5 && (modrm & 0x38) >= 0x20));
	return ((op == 3 && modrm >= 0xE0) || (op == 7 && modrm == 0xE0));
}

/*
 * Run the instruction at the process's CS:IP, with any prefixes.
 * Returns 0 when the instruction has run, -1 if what is there is not a
   287
 * instruction or WAIT, or a signal.
 */
static int
step()
{
	register struct trapframe *tf = ftf;
	register int b;
	u_short ip = tf->tf_ip, sel = 0, off = 0;
	int modrm, sig, mod, esc, ss = 0, over = 0;

	if ((u_short)(ip - fpibase) + 8 > fpilen) {
		fpibase = ip;
		fpilen = 0;
		if (ip <= 0xFFF0 &&
		    copyin(UADDR(tf->tf_cs, ip), (caddr_t)fpibuf, 16) == 0)
			fpilen = 16;
	}
	for (;; ip++) {				/* segment prefixes */
		b = fetch(ip);
		if (b == 0x26)
			sel = tf->tf_es;
		else if (b == 0x2E)
			sel = tf->tf_cs;
		else if (b == 0x36)
			sel = tf->tf_ss;
		else if (b == 0x3E)
			sel = tf->tf_ds;
		else
			break;
		over = 1;
	}
	if (b == 0x9B) {			/* WAIT */
		tf->tf_ip = ip + 1;
		return (0);
	}
	if (b < 0 || (b & 0xF8) != 0xD8)
		return (-1);
	esc = b & 7;
	if ((modrm = fetch(ip + 1)) < 0)
		return (SIGSEGV);
	ip += 2;
	mod = modrm >> 6;
	if (mod != 3) {				/* the memory operand */
		switch (modrm & 7) {
		case 0:
			off = tf->tf_bx + tf->tf_si;
			break;
		case 1:
			off = tf->tf_bx + tf->tf_di;
			break;
		case 2:
			off = tf->tf_bp + tf->tf_si;
			ss = 1;
			break;
		case 3:
			off = tf->tf_bp + tf->tf_di;
			ss = 1;
			break;
		case 4:
			off = tf->tf_si;
			break;
		case 5:
			off = tf->tf_di;
			break;
		case 6:
			if (mod)
				off = tf->tf_bp;
			ss = mod != 0;
			break;
		case 7:
			off = tf->tf_bx;
			break;
		}
		if (mod == 1 || (mod == 0 && (modrm & 7) == 6) || mod == 2) {
			if ((sig = fetch(ip++)) < 0)
				return (SIGSEGV);
			if (mod == 1)		/* a signed byte */
				off += sig < 0x80 ? sig : sig - 0x100;
			else {
				if ((b = fetch(ip++)) < 0)
					return (SIGSEGV);
				off += sig | (b << 8);
			}
		}
		/*
		 * A prefix's selector stands even when it is the null
		 * selector, which a far pointer of 0 leaves in ES: the
		 * operand is then out of reach, as it is for a 287.
		 */
		if (!over)
			sel = ss ? tf->tf_ss : tf->tf_ds;
		fsel = sel;
		foff = off;
	}
	if (!control(esc, modrm)) {
		FP->ip = tf->tf_ip;
		FP->cs = tf->tf_cs;
		if (mod != 3) {
			FP->dp = foff;
			FP->ds = fsel;
		}
	}
	sig = exec(esc, modrm);
	if (sig == 0)
		tf->tf_ip = ip;
	return (sig);
}

/*
 * With fpslow set, fptrap leaves the fast path alone, and the C in this
 * file runs every instruction.  tests/fpu boots a kernel that way, to
 * check the C against the same results as the fast path.
 * (patchable)
 */
int	fpslow = 0;

/*
 * Run the 287 instructions at the process's CS:IP, from the one that
 * trapped up to the next instruction that is not the 287's.  Returns 0,
 * or a signal: SIGFPE after an unmasked exception, SIGSEGV for an
 * operand out of reach, SIGILL for an instruction the 287 does not
 * have, and SIGTRAP after one instruction if the process is being
 * stepped.
 *
 * A program need never come to such an instruction: a code segment of
 * 64K can hold nothing but the 287's, and the instruction pointer goes
 * round it.  So fptrap also returns, for the next trap to carry on,
 * when another process is to run (runrun), and after FPRUN
 * instructions, so that a signal for the process is not kept waiting.
 */
#define	FPRUN	256
fptrap(tf)
	struct trapframe *tf;
{
	register struct fpstate *f;
	register int sig, n;

	ftf = tf;
	fpilen = 0;
	if (!u.u_fpsaved) {
		finit();
		u.u_fpsaved = 1;
	}
	f = FP;
	for (n = 0;; n++) {
		sig = !fpslow && fpfast(tf, f) ? 0 : step();
		if (sig < 0) {
			if (n)
				return (0);
			sig = SIGILL;
		}
		if (sig) {
			if (sig == SIGILL)
				u.u_code = T_BADOP;
			else if (sig == SIGSEGV)
				u.u_code = T_FPUSEG;
			return (sig);
		}
		if (f->sw & ~f->cw & EXC) {
			u.u_fperr.f_fec = f->sw;
			u.u_fperr.f_fea = (caddr_t)f->ip;
			f->sw &= ~(EXC | ES | BUSY);
			u.u_code = T_FPUERR;
			return (SIGFPE);
		}
		if (tf->tf_flags & PSL_T)
			return (SIGTRAP);
		if (runrun || n >= FPRUN - 1)
			return (0);
	}
}
#endif

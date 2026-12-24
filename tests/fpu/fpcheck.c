/*
 * Floating point as programs use it, for tests/fpu: arithmetic in
 * double and float, conversions to and from integers and text, and the
 * math library.  Each result is printed as the bits of the double, so
 * that the output of a machine with a 287 and of one whose kernel
 * emulates it can be compared to the bit.  The operands come from a
 * fixed sequence, built from integers, so that the program itself
 * needs no floating point to make them.  fpcw.s sets the control word,
 * for the rounding and precision of the modes part, and has the
 * instructions that the last two parts need one at a time.
 */
#include <stdio.h>
#include <math.h>
#include <signal.h>

double	modf(), frexp(), erf();		/* not in math.h */
double	rndint();			/* fpcw.s */
long	fistl();
double	am0(), ar0(), as0(), ap0(), am1(), ar1(), as1(), ap1();
double	am4(), ar4(), as4(), ap4(), am5(), ar5(), as5(), ap5();
double	am6(), ar6(), as6(), ap6(), am7(), ar7(), as7(), ap7();

/* The arithmetic instructions, in each form (fpcw.s). */
double	(*aop[])() = {
	am0, ar0, as0, ap0, am1, ar1, as1, ap1,
	am4, ar4, as4, ap4, am5, ar5, as5, ap5,
	am6, ar6, as6, ap6, am7, ar7, as7, ap7
};
#define	NAOP	(sizeof (aop) / sizeof (aop[0]))

union dbl {
	double	d;
	unsigned short w[4];
};

unsigned long seed = 1;
double	zero;			/* 0, kept from the compiler */

unsigned
rnd16()
{
	seed = seed * 1103515245L + 12345;
	return ((unsigned)(seed >> 16));
}

/* A double of either sign with an exponent within span of 0. */
double
rdbl(span)
	int span;
{
	union dbl u;
	int e;

	u.w[0] = rnd16();
	u.w[1] = rnd16();
	u.w[2] = rnd16();
	e = 1023 + (int)(rnd16() % (2 * span + 1)) - span;
	u.w[3] = (rnd16() & 0x800F) | (e << 4);
	return (u.d);
}

/* The same, between 0 and 1. */
double
runit()
{
	union dbl u;

	u.w[0] = rnd16();
	u.w[1] = rnd16();
	u.w[2] = rnd16();
	u.w[3] = (rnd16() & 0x000F) | ((1022 - (int)(rnd16() % 8)) << 4);
	return (u.d);
}

px(d)
	double d;
{
	union dbl u;

	u.d = d;
	printf(" %04x%04x%04x%04x", u.w[3], u.w[2], u.w[1], u.w[0]);
}

/* The sign, the exponent and the top four bits of the fraction. */
ptop(d)
	double d;
{
	union dbl u;

	u.d = d;
	printf(" %04x", u.w[3]);
}

int	nsegv;

/*
 * A segmentation violation in stnull (fpcw.s): count it, and go on
 * after the three bytes of the instruction.
 */
void
segv(sig, code, scp)
	int sig, code;
	struct sigcontext *scp;
{
	nsegv++;
	scp->sc_ip += 3;
}

main()
{
	register int i, m;
	double a, b, c, s, t;
	float f, g, h;
	long l;
	int n;
	static int pc[] = { 0x0000, 0x0200, 0x0300 };	/* 24, 53, 64 bits */
	static double half[] = {
		2.5, -2.5, 3.5, -0.5, 0.5, 1000000000.5, -7.25, 0.0
	};
	static double spec[6];	/* infinities, zeros and two numbers */
	union dbl u;
	static char *text[] = {
		"3.14159265358979", "1e-300", "6.02214076e23", "-0.000123",
		"2.5", "-1e10", "0.1", "123456789.123456789", 0
	};

	printf("arithmetic\n");
	for (i = 0; i < 40; i++) {
		a = rdbl(40);
		b = rdbl(40);
		printf("%2d", i);
		px(a + b);
		px(a - b);
		px(a * b);
		px(a / b);
		printf("\n");
		c = a * b + a / b - b;
		f = a;
		g = b;
		h = f * g + f / g;
		printf("  ");
		px(c);
		px((double)f);
		px((double)h);
		printf("\n");
	}

	printf("range\n");
	a = 1e-300;
	b = 1e-20;
	px(a * b);
	px(a * b * b);
	px(1e300 * 1e10 / 1e300);
	px(1.0 / zero);
	px(-1.0 / zero);
	px(-zero);
	printf("\n");

	printf("integers\n");
	for (i = 0; i < 20; i++) {
		a = rdbl(20);
		l = a;
		n = a / 65536.0;
		printf("%2d %ld %d", i, l, n);
		l = ((long)rnd16() << 16 | rnd16()) - 0x40000000L;
		px((double)l);
		px((double)(unsigned)rnd16());
		printf("\n");
	}

	printf("text\n");
	for (i = 0; text[i]; i++) {
		a = atof(text[i]);
		px(a);
		printf(" %.17e %g %.6f\n", a, a, a);
	}
	for (i = 0; i < 10; i++) {
		a = rdbl(30);
		printf("%.15e %g %.3f\n", a, a, a);
	}

	printf("sums\n");
	s = 0;
	f = 0;
	for (i = 1; i <= 500; i++) {
		s += 1.0 / i;
		f += 1.0 / i;
	}
	t = 0;
	for (i = 1; i <= 500; i++)
		t += (double)i * i / 7.0;
	px(s);
	px((double)f);
	px(t);
	printf("\n");

	printf("library\n");
	for (i = 0; i < 12; i++) {
		a = rdbl(10);
		b = rdbl(3);
		c = runit();
		printf("%2d", i);
		px(sqrt(fabs(a)));
		px(exp(b));
		px(log(fabs(a)));
		px(log10(fabs(a)));
		printf("\n  ");
		px(pow(fabs(a), b));
		px(sin(a));
		px(cos(a));
		px(tan(b));
		printf("\n  ");
		px(atan(a));
		px(atan2(a, b));
		px(asin(c));
		px(acos(c));
		printf("\n  ");
		px(sinh(b));
		px(cosh(b));
		px(tanh(b));
		px(hypot(a, b));
		printf("\n  ");
		px(floor(a));
		px(ceil(a));
		px(modf(a, &t));
		px(t);
		printf("\n  ");
		px(frexp(a, &n));
		printf(" %d", n);
		px(ldexp(a, (int)(rnd16() % 41) - 20));
		px(j0(b));
		px(erf(b));
		printf("\n");
	}
	/*
	 * Each rounding (to nearest, down, up, toward 0) at each precision,
	 * on the same operands, and the exception flags they leave.
	 */
	printf("modes\n");
	for (m = 0; m < 12; m++) {
		setcw(0x007F | pc[m % 3] | (m / 3) << 10);
		clrex();
		seed = 7;
		printf("%2d", m);
		for (i = 0; i < 6; i++) {
			a = rdbl(4);
			b = rdbl(4);
			n = (int)(rnd16() % 1000) - 500;
			l = ((long)rnd16() << 16 | rnd16()) - 0x40000000L;
			px(a + b);
			px(a - b);
			px(a * b);
			px(a / b);
			printf("\n  ");
			f = a * b;
			px((double)f);
			px(a * n);
			px(n - a);
			px(a / l);
			printf("\n  ");
		}
		t = ldexp(1.0, -53);
		px(a - a);
		px(zero - zero);
		px(-zero + zero);
		px(1.0 + t);
		px(1.0 + 3 * t);
		px(-1.0 - t);
		f = 1.0 + ldexp(1.0, -24);
		px((double)f);
		printf("\n  ");
		half[7] = a * 1000.0;
		for (i = 0; i < 8; i++) {
			px(rndint(half[i]));
			printf(" %ld", fistl(half[i]));
		}
		printf("\n   %02x\n", getsw() & 0x3F);
	}
	setcw(0x037F);

	/*
	 * Each arithmetic instruction in each of its forms (fpcw.s), on
	 * every pair of two infinities, two zeros and two ordinary
	 * numbers, and the exception flags each pair leaves.  A result
	 * here is an infinity, a zero, the NaN for an invalid operation,
	 * or a number that the top word tells from the others.  0x137F is
	 * the usual control word with affine infinity, where the sign of
	 * an infinity counts: 86Box's 287 has no other kind.
	 */
	printf("special\n");
	spec[0] = 1.0 / zero;
	spec[1] = -1.0 / zero;
	spec[2] = zero;
	spec[3] = -zero;
	spec[4] = 1.5;
	spec[5] = -2.0;
	setcw(0x137F);
	for (i = 0; i < 6; i++)
		for (m = 0; m < 6; m++) {
			clrex();
			printf("%d%d", i, m);
			for (n = 0; n < NAOP; n++) {
				ptop((*aop[n])(spec[i], spec[m]));
				if (n == NAOP / 2 - 1)
					printf("\n  ");
			}
			printf(" %02x\n", getsw() & 0x3F);
		}
	clrex();
	setcw(0x037F);

	/*
	 * A store through the null selector, of a number and of an
	 * infinity: the emulator has one path for numbers and another for
	 * the rest.  Neither may store anything.
	 */
	printf("null selector\n");
	signal(SIGSEGV, segv);
	for (i = 0; i < 2; i++) {
		u.w[0] = u.w[1] = u.w[2] = u.w[3] = 0x5A5A;
		nsegv = 0;
		stnull(i ? spec[0] : spec[4], &u);
		printf("%d: %d segmentation violation, %s\n", i, nsegv,
		    u.w[0] == 0x5A5A && u.w[3] == 0x5A5A ? "nothing stored" :
		    "stored in the data segment");
	}
	signal(SIGSEGV, SIG_DFL);

	printf("done\n");
	exit(0);
}

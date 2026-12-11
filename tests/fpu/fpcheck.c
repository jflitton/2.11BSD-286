/*
 * Floating point as programs use it, for tests/fpu: arithmetic in
 * double and float, conversions to and from integers and text, and the
 * math library.  Each result is printed as the bits of the double, so
 * that the output of a machine with a 287 and of one whose kernel
 * emulates it can be compared to the bit.  The operands come from a
 * fixed sequence, built from integers, so that the program itself
 * needs no floating point to make them.  fpcw.s sets the control word,
 * for the rounding and precision of the last part.
 */
#include <stdio.h>
#include <math.h>

double	modf(), frexp(), erf();		/* not in math.h */
double	rndint();			/* fpcw.s */
long	fistl();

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

	printf("done\n");
	exit(0);
}

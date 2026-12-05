/*
 * Ed25519 signature verification (RFC 8032), after TweetNaCl and ref10 (Bernstein,
 * Duif, Lange, Schwabe, Yang and others; public domain). Only public data passes
 * through here, so nothing needs to run in constant time.
 *
 * A field element is 16 limbs of 16 bits, a number below 2^256 that is reduced mod
 * p = 2^255 - 19 only when it is packed into bytes. The 286 multiplies two limbs in
 * one instruction, so on 2.11BSD fe_mul and fe_sq are in assembly (fe.s); the C
 * versions here do the same with 32-bit arithmetic.
 *
 * A signature is checked with one pass over its two scalars, as ref10 does: a
 * doubling for each bit, and where a scalar's signed 5-bit window ends, an addition
 * or subtraction of an odd multiple of the key, or of the base point from a table
 * made in advance. A doubling that another follows leaves T out. About 3,100
 * multiplications in all, where TweetNaCl's two ladders and its inversion take some
 * 10,000.
 */
#include "ed25519.h"
#include "sha.h"

typedef uint16_t gf[16];

/*
 * A point: x = X/Z, y = Y/Z, and xy = T/Z. Between the steps of an addition or a
 * doubling it is "completed": x = X/Z and y = Y/T. A point that only goes on to be
 * doubled is kept without T.
 */
struct point {
	gf x, y, z, t;
};

/* a point ready to be added to another: Y+X, Y-X, 2dT and Z */
struct cached {
	gf yplusx, yminusx, t2d, z;
};

/* a point with Z = 1, ready to be added: y+x, y-x and 2dxy */
struct precomp {
	gf yplusx, yminusx, xy2d;
};

void fe_mul(gf o, const gf a, const gf b);
void fe_sq(gf o, const gf a);

static const gf gf0, gf1 = { 1 };

/* the curve's d and 2d, and sqrt(-1), the low limb first */
static const gf D = {
	0x78a3, 0x1359, 0x4dca, 0x75eb, 0xd8ab, 0x4141, 0x0a4d, 0x0070,
	0xe898, 0x7779, 0x4079, 0x8cc7, 0xfe73, 0x2b6f, 0x6cee, 0x5203,
};
static const gf D2 = {
	0xf159, 0x26b2, 0x9b94, 0xebd6, 0xb156, 0x8283, 0x149a, 0x00e0,
	0xd130, 0xeef3, 0x80f2, 0x198e, 0xfce7, 0x56df, 0xd9dc, 0x2406,
};
static const gf I = {
	0xa0b0, 0x4a0e, 0x1b27, 0xc4ee, 0xe478, 0xad2f, 0x1806, 0x2f43,
	0xd7a7, 0x3dfb, 0x0099, 0x2b4d, 0xdf0b, 0x4fc1, 0x2480, 0x2b83,
};

/* the group order, little-endian */
static const unsigned char L[32] = {
	0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58, 0xd6, 0x9c, 0xf7, 0xa2, 0xde, 0xf9,
	0xde, 0x14, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x10,
};

static void
set(gf r, const gf a)
{
	memcpy(r, a, sizeof(gf));
}

/* o += 38 * c, as often as a carry comes out of the top: 2^256 = 38 mod p */
static void
fold(gf o, uint32_t c)
{
	int i;

	while (c) {
		c *= 38;
		for (i = 0; i < 16 && c; i++) {
			c += o[i];
			o[i] = (uint16_t)c;
			c >>= 16;
		}
	}
}

static void
fe_add(gf o, const gf a, const gf b)
{
	uint32_t c = 0;
	int i;

	for (i = 0; i < 16; i++) {
		c += (uint32_t)a[i] + b[i];
		o[i] = (uint16_t)c;
		c >>= 16;
	}
	fold(o, c);
}

/* A borrow out of the top leaves a - b + 2^256, which is 38 too much. */
static void
fe_sub(gf o, const gf a, const gf b)
{
	int32_t c = 0;
	int i;

	for (i = 0; i < 16; i++) {
		c += (int32_t)a[i] - b[i];
		o[i] = (uint16_t)c;
		c >>= 16;
	}
	while (c) {
		c = -38;
		for (i = 0; i < 16 && c; i++) {
			c += o[i];
			o[i] = (uint16_t)c;
			c >>= 16;
		}
	}
}

#ifndef BSD2_11
/* the 512-bit product, a row of a at a time, then its top half folded down */
void
fe_mul(gf o, const gf a, const gf b)
{
	uint16_t t[32];
	uint32_t c;
	int i, j;

	memset(t, 0, sizeof(t));
	for (i = 0; i < 16; i++) {
		c = 0;
		for (j = 0; j < 16; j++) {
			c += t[i + j] + (uint32_t)a[i] * b[j];
			t[i + j] = (uint16_t)c;
			c >>= 16;
		}
		t[i + 16] = (uint16_t)c;
	}
	c = 0;
	for (i = 0; i < 16; i++) {
		c += t[i] + 38 * (uint32_t)t[i + 16];
		o[i] = (uint16_t)c;
		c >>= 16;
	}
	fold(o, c);
}

void
fe_sq(gf o, const gf a)
{
	fe_mul(o, a, a);
}
#endif

/* a squared n times */
static void
fe_sqn(gf o, const gf a, int n)
{
	fe_sq(o, a);
	while (--n > 0)
		fe_sq(o, o);
}

/* fully reduced mod p, as 32 bytes little-endian */
static void
pack25519(unsigned char *o, const gf a)
{
	gf t, u;
	uint32_t c;
	int i;

	/* below 2^256: bit 255 is taken off as 19, which leaves less than 2^255 + 19 */
	set(t, a);
	c = 19 * (uint32_t)(t[15] >> 15);
	t[15] &= 0x7fff;
	for (i = 0; i < 16; i++) {
		c += t[i];
		t[i] = (uint16_t)c;
		c >>= 16;
	}
	/* t is p or more just when t + 19 reaches 2^255 */
	c = 19;
	for (i = 0; i < 16; i++) {
		c += t[i];
		u[i] = (uint16_t)c;
		c >>= 16;
	}
	if (u[15] & 0x8000) {
		u[15] &= 0x7fff;
		set(t, u);
	}
	for (i = 0; i < 16; i++) {
		o[2 * i] = (unsigned char)t[i];
		o[2 * i + 1] = (unsigned char)(t[i] >> 8);
	}
}

static int
neq25519(const gf a, const gf b)
{
	unsigned char c[32], d[32];

	pack25519(c, a);
	pack25519(d, b);
	return memcmp(c, d, 32) != 0;
}

static int
par25519(const gf a)
{
	unsigned char d[32];

	pack25519(d, a);
	return d[0] & 1;
}

static void
unpack25519(gf o, const unsigned char *n)
{
	int i;

	for (i = 0; i < 16; i++)
		o[i] = n[2 * i] | (uint16_t)n[2 * i + 1] << 8;
	o[15] &= 0x7fff;
}

/* z^(2^250 - 1), and z^11 in z11: the start of both the powers below (ref10) */
static void
pow250(gf o, gf z11, const gf z)
{
	gf t0, t1, t2;

	fe_sq(t0, z);			/* 2 */
	fe_sqn(t1, t0, 2);		/* 8 */
	fe_mul(t1, z, t1);		/* 9 */
	fe_mul(z11, t0, t1);		/* 11 */
	fe_sq(t0, z11);			/* 22 */
	fe_mul(t1, t1, t0);		/* 2^5 - 1 */
	fe_sqn(t0, t1, 5);
	fe_mul(t1, t0, t1);		/* 2^10 - 1 */
	fe_sqn(t0, t1, 10);
	fe_mul(t0, t0, t1);		/* 2^20 - 1 */
	fe_sqn(t2, t0, 20);
	fe_mul(t0, t2, t0);		/* 2^40 - 1 */
	fe_sqn(t0, t0, 10);
	fe_mul(t1, t0, t1);		/* 2^50 - 1 */
	fe_sqn(t0, t1, 50);
	fe_mul(t0, t0, t1);		/* 2^100 - 1 */
	fe_sqn(t2, t0, 100);
	fe_mul(t0, t2, t0);		/* 2^200 - 1 */
	fe_sqn(t0, t0, 50);
	fe_mul(o, t0, t1);		/* 2^250 - 1 */
}

/* z^(p-2) = z^(2^255 - 21), which is 1/z */
static void
inv25519(gf o, const gf z)
{
	gf t, z11;

	pow250(t, z11, z);
	fe_sqn(t, t, 5);
	fe_mul(o, t, z11);
}

/* z^((p-5)/8) = z^(2^252 - 3) */
static void
pow2523(gf o, const gf z)
{
	gf t, z11;

	pow250(t, z11, z);
	fe_sqn(t, t, 2);
	fe_mul(o, t, z);
}

/* a completed point made whole, without T, or with it (r is not p) */
static void
top2(struct point *r, const struct point *p)
{
	fe_mul(r->x, p->x, p->t);
	fe_mul(r->y, p->y, p->z);
	fe_mul(r->z, p->z, p->t);
}

static void
top3(struct point *r, const struct point *p)
{
	top2(r, p);
	fe_mul(r->t, p->x, p->y);
}

/* r = 2p, completed; p's T isn't used (ref10's doubling, with a = -1) */
static void
dbl(struct point *r, const struct point *p)
{
	gf t0;

	fe_sq(r->x, p->x);
	fe_sq(r->z, p->y);
	fe_sq(r->t, p->z);
	fe_add(r->t, r->t, r->t);
	fe_add(r->y, p->x, p->y);
	fe_sq(t0, r->y);
	fe_add(r->y, r->z, r->x);
	fe_sub(r->z, r->z, r->x);
	fe_sub(r->x, t0, r->y);
	fe_sub(r->t, r->t, r->z);
}

/* r = p + q, or p - q if neg, completed (ref10's addition) */
static void
add(struct point *r, const struct point *p, const struct cached *q, int neg)
{
	gf t0;

	fe_add(r->x, p->y, p->x);
	fe_sub(r->y, p->y, p->x);
	fe_mul(r->z, r->x, neg ? q->yminusx : q->yplusx);
	fe_mul(r->y, r->y, neg ? q->yplusx : q->yminusx);
	fe_mul(r->t, q->t2d, p->t);
	fe_mul(r->x, p->z, q->z);
	fe_add(t0, r->x, r->x);
	fe_sub(r->x, r->z, r->y);
	fe_add(r->y, r->z, r->y);
	if (neg) {
		fe_sub(r->z, t0, r->t);
		fe_add(r->t, t0, r->t);
	} else {
		fe_add(r->z, t0, r->t);
		fe_sub(r->t, t0, r->t);
	}
}

/* r = p + q, or p - q if neg, completed, q with Z = 1: one multiplication less */
static void
madd(struct point *r, const struct point *p, const struct precomp *q, int neg)
{
	gf t0;

	fe_add(r->x, p->y, p->x);
	fe_sub(r->y, p->y, p->x);
	fe_mul(r->z, r->x, neg ? q->yminusx : q->yplusx);
	fe_mul(r->y, r->y, neg ? q->yplusx : q->yminusx);
	fe_mul(r->t, q->xy2d, p->t);
	fe_add(t0, p->z, p->z);
	fe_sub(r->x, r->z, r->y);
	fe_add(r->y, r->z, r->y);
	if (neg) {
		fe_sub(r->z, t0, r->t);
		fe_add(r->t, t0, r->t);
	} else {
		fe_add(r->z, t0, r->t);
		fe_sub(r->t, t0, r->t);
	}
}

static void
cache(struct cached *r, const struct point *p)
{
	fe_add(r->yplusx, p->y, p->x);
	fe_sub(r->yminusx, p->y, p->x);
	fe_mul(r->t2d, p->t, D2);
	set(r->z, p->z);
}

static void
pack(unsigned char *r, const struct point *p)
{
	gf tx, ty, zi;

	inv25519(zi, p->z);
	fe_mul(tx, p->x, zi);
	fe_mul(ty, p->y, zi);
	pack25519(r, ty);
	r[31] ^= par25519(tx) << 7;
}

/* B, 3B, 5B, ... 15B, each as y + x, y - x and 2dxy, B the base point (y = 4/5, x even) */
static const struct precomp Bi[8] = {
	{
	  { 0x3b85, 0xf58c, 0x93c6, 0x2fbc, 0x0e19, 0xfb8c, 0x2dc6, 0xcf93,
	    0x42c2, 0x643d, 0x4898, 0x270b, 0xba65, 0x33d4, 0x9d3a, 0x07cf },
	  { 0x913e, 0xd740, 0x3905, 0x9d10, 0xbeb3, 0xd140, 0x9f05, 0xfd39,
	    0x8a09, 0x688f, 0x8434, 0xa5c1, 0x1267, 0x98f8, 0x2f92, 0x44fd },
	  { 0xaa68, 0x877a, 0x1205, 0xabc9, 0xc49e, 0xccaa, 0xe823, 0x26d9,
	    0x598c, 0xdd43, 0x7dcb, 0x5a1b, 0x65a8, 0x9f0c, 0x7b68, 0x6f11 },
	},
	{
	  { 0x9730, 0x4cee, 0xb0a8, 0xaf25, 0x4b8a, 0xe886, 0x8430, 0x025a,
	    0x6732, 0x9f01, 0x5002, 0xc11b, 0xf8f4, 0x9a80, 0x4e1b, 0x7a16 },
	  { 0xd265, 0xa4fc, 0x1fe8, 0x5661, 0xba7d, 0xe5c1, 0x53fd, 0x3bd3,
	    0xd6bd, 0x214b, 0xf31a, 0x8131, 0xda62, 0x555b, 0x1587, 0x2ab9 },
	  { 0xd889, 0x0dd0, 0x933f, 0x14ae, 0xda62, 0x1c35, 0x2322, 0x5894,
	    0xdb4c, 0x8cf2, 0xe545, 0xd170, 0xb4c6, 0x12b9, 0x26af, 0x5a28 },
	},
	{
	  { 0xbb33, 0x08a5, 0xbc44, 0xa212, 0xed02, 0xc75e, 0x48c3, 0x8d50,
	    0xec44, 0x5abf, 0xeb0c, 0xdd1b, 0x06eb, 0x46e2, 0xccf1, 0x2945 },
	  { 0xd6ba, 0xa447, 0x82c3, 0x7f91, 0x29b7, 0x4b27, 0x14d1, 0xd500,
	    0xa087, 0xb864, 0xf11c, 0xe33c, 0x55f3, 0xeb1b, 0x7e73, 0x154a },
	  { 0x8285, 0x812a, 0xdbf1, 0xbcbb, 0xd1fc, 0xd0bd, 0x0807, 0x270e,
	    0xa72d, 0x1bbd, 0x670b, 0xb41b, 0xb69a, 0x6b3b, 0xbe69, 0x43aa },
	},
	{
	  { 0xa3bf, 0x944e, 0x5cd0, 0x6b1a, 0xc0d2, 0xb39d, 0x353a, 0x7470,
	    0x2e49, 0x2854, 0x5282, 0x71b2, 0x927e, 0x283c, 0xea69, 0x461b },
	  { 0x21b1, 0xaa32, 0x2c9a, 0xba6f, 0x23a7, 0x3bba, 0x2153, 0x6ca0,
	    0x2c3a, 0x9219, 0x764f, 0x9dea, 0x17e0, 0x2e53, 0xdd5d, 0x1d6e },
	  { 0xb3a2, 0x01b8, 0x6dc8, 0xf183, 0xa49a, 0x053e, 0x5f47, 0xb303,
	    0xadf3, 0x5877, 0x41ba, 0x529c, 0x90a7, 0x6a0f, 0xbb1c, 0x7a9f },
	},
	{
	  { 0x632f, 0xa6a8, 0x678a, 0x9b2e, 0x46c5, 0x51bc, 0x9e6f, 0xa650,
	    0xf5b5, 0xc686, 0x33c9, 0xceb2, 0x7f59, 0x8add, 0xed33, 0x34b9 },
	  { 0x8064, 0x039d, 0x217e, 0xf36e, 0x419b, 0xf520, 0x81b6, 0x98a0,
	    0xb044, 0xe75e, 0xc608, 0x96cb, 0x9c8f, 0xfadc, 0x5a51, 0x49c0 },
	  { 0xaf1b, 0x9045, 0xe8bf, 0x06b4, 0xd22f, 0xa719, 0x83e8, 0xe2ff,
	    0xcf16, 0x93d4, 0xfc29, 0xaaf6, 0x8b06, 0x1b00, 0x7202, 0x73c1 },
	},
	{
	  { 0x2ade, 0x8a80, 0x0084, 0x2fbf, 0x2e27, 0x0230, 0xfecf, 0xe5d9,
	    0x3406, 0x1770, 0x8471, 0x113e, 0x8faf, 0x546d, 0xaae2, 0x4275 },
	  { 0x4348, 0x4986, 0x5b02, 0x315f, 0x8381, 0x7708, 0xb369, 0x3ed6,
	    0xeb95, 0x6a8d, 0x7555, 0xa3a0, 0xc77f, 0x29d5, 0x5980, 0x18ab },
	  { 0x89e9, 0xfd60, 0x2cc5, 0xd82b, 0xe4a4, 0x3282, 0xb4a1, 0x031e,
	    0x8622, 0xb51a, 0x1199, 0x4431, 0xf948, 0xb53d, 0x5522, 0x3dc6 },
	},
	{
	  { 0x7f6d, 0xa200, 0xc222, 0xbf70, 0xdedb, 0xb5bc, 0xb39a, 0xbf84,
	    0xba07, 0xfb07, 0x0e12, 0x537a, 0xf241, 0xc346, 0xd7ee, 0x234f },
	  { 0xbf93, 0x327f, 0x013b, 0x506f, 0x6f6b, 0x9b77, 0xebc9, 0xaefc,
	    0x5968, 0xaaad, 0xb232, 0x9d12, 0x24a7, 0x1760, 0x882d, 0x0267 },
	  { 0xa378, 0x732e, 0xa119, 0x5360, 0xd471, 0xdf8d, 0xe6b1, 0x2437,
	    0xe533, 0x91a7, 0x37f8, 0xa2ef, 0x7863, 0xaa09, 0xa6fd, 0x497b },
	},
	{
	  { 0xeaa0, 0x13cf, 0xcc03, 0x24ce, 0x246d, 0x189c, 0xc28d, 0x8648,
	    0xd4d0, 0xc1f2, 0xbdfa, 0x2dbd, 0xe72b, 0xf12d, 0x2917, 0x61e2 },
	  { 0xcf0b, 0x468c, 0xcd86, 0x040b, 0x10d6, 0x2a99, 0x9ba4, 0xd382,
	    0x5192, 0x07b2, 0x3008, 0x7508, 0x5ebf, 0x18d0, 0xcd42, 0x43b5 },
	  { 0xb516, 0x9bd0, 0x762f, 0x5d9a, 0xdeee, 0x373f, 0xaf4e, 0xeb38,
	    0x4270, 0x93d6, 0x5a7d, 0x032e, 0xd842, 0x0ae4, 0x6121, 0x511d },
	},
};

/*
 * The scalar a, 32 bytes little-endian, as 256 signed digits, each 0 or odd and
 * at most 15 either way, with at least 4 zeros after each that isn't 0 (ref10)
 */
static void
slide(signed char *r, const unsigned char *a)
{
	int i, b, k;

	for (i = 0; i < 256; i++)
		r[i] = 1 & (a[i >> 3] >> (i & 7));
	for (i = 0; i < 256; i++) {
		if (!r[i])
			continue;
		for (b = 1; b <= 6 && i + b < 256; b++) {
			if (!r[i + b])
				continue;
			if (r[i] + (r[i + b] << b) <= 15) {
				r[i] += r[i + b] << b;
				r[i + b] = 0;
			} else if (r[i] - (r[i + b] << b) >= -15) {
				r[i] -= r[i + b] << b;
				for (k = i + b; k < 256; k++) {
					if (!r[k]) {
						r[k] = 1;
						break;
					}
					r[k] = 0;
				}
			} else
				break;
		}
	}
}

/* r = aA + bB, without T, B the base point (ref10) */
static void
mul2(struct point *r, const unsigned char *a, const struct point *A,
	const unsigned char *b)
{
	static signed char as[256], bs[256];
	static struct cached Ai[8];	/* A, 3A, 5A, ... 15A */
	static struct point t, u, A2;
	int i;

	slide(as, a);
	slide(bs, b);
	cache(&Ai[0], A);
	dbl(&t, A);
	top3(&A2, &t);
	for (i = 0; i < 7; i++) {
		add(&t, &A2, &Ai[i], 0);
		top3(&u, &t);
		cache(&Ai[i + 1], &u);
	}
	set(r->x, gf0);
	set(r->y, gf1);
	set(r->z, gf1);
	for (i = 255; i >= 0 && !as[i] && !bs[i]; i--)
		;
	for (; i >= 0; i--) {
		dbl(&t, r);
		if (as[i]) {
			top3(&u, &t);
			add(&t, &u, &Ai[(as[i] < 0 ? -as[i] : as[i]) / 2], as[i] < 0);
		}
		if (bs[i]) {
			top3(&u, &t);
			madd(&t, &u, &Bi[(bs[i] < 0 ? -bs[i] : bs[i]) / 2], bs[i] < 0);
		}
		top2(r, &t);
	}
}

/* r = minus the point whose encoding is p; -1 if p isn't a point */
static int
unpackneg(struct point *r, const unsigned char p[32])
{
	gf t, chk, num, den, den2, den4, den6;

	set(r->z, gf1);
	unpack25519(r->y, p);
	fe_sq(num, r->y);
	fe_mul(den, num, D);
	fe_sub(num, num, r->z);
	fe_add(den, r->z, den);

	fe_sq(den2, den);
	fe_sq(den4, den2);
	fe_mul(den6, den4, den2);
	fe_mul(t, den6, num);
	fe_mul(t, t, den);

	pow2523(t, t);
	fe_mul(t, t, num);
	fe_mul(t, t, den);
	fe_mul(t, t, den);
	fe_mul(r->x, t, den);

	fe_sq(chk, r->x);
	fe_mul(chk, chk, den);
	if (neq25519(chk, num))
		fe_mul(r->x, r->x, I);
	fe_sq(chk, r->x);
	fe_mul(chk, chk, den);
	if (neq25519(chk, num))
		return -1;
	if (par25519(r->x) == (p[31] >> 7))
		fe_sub(r->x, gf0, r->x);
	fe_mul(r->t, r->x, r->y);
	return 0;
}

/* r = x mod L, x 64 bytes little-endian (a SHA-512 hash) */
static void
reduce(unsigned char r[32], const unsigned char h[64])
{
	int32_t x[64], c;
	int i, j;

	for (i = 0; i < 64; i++)
		x[i] = h[i];
	for (i = 63; i >= 32; i--) {
		c = 0;
		for (j = i - 32; j < i - 12; j++) {
			x[j] += c - 16 * x[i] * L[j - (i - 32)];
			c = (x[j] + 128) >> 8;
			x[j] -= c * 256;
		}
		x[j] += c;
		x[i] = 0;
	}
	c = 0;
	for (j = 0; j < 32; j++) {
		x[j] += c - (x[31] >> 4) * L[j];
		c = x[j] >> 8;
		x[j] &= 255;
	}
	for (j = 0; j < 32; j++)
		x[j] -= c * L[j];
	for (i = 0; i < 32; i++) {
		x[i + 1] += x[i] >> 8;
		r[i] = (unsigned char)(x[i] & 255);
	}
}

/* s < L, as RFC 8032 requires (otherwise signatures are malleable) */
static int
below_l(const unsigned char *s)
{
	int i;

	for (i = 31; i >= 0; i--) {
		if (s[i] < L[i])
			return 1;
		if (s[i] > L[i])
			return 0;
	}
	return 0;
}

int
ed25519_verify(const unsigned char sig[64], const void *msg, size_t n,
	const unsigned char pk[32])
{
	static struct point a, r;
	unsigned char h[64], k[32], t[32];
	sha512_ctx c;

	if (!below_l(sig + 32) || unpackneg(&a, pk))
		return -1;
	sha512_init(&c);
	sha512_update(&c, sig, 32);
	sha512_update(&c, pk, 32);
	sha512_update(&c, msg, n);
	sha512_final(&c, h);
	reduce(k, h);
	mul2(&r, k, &a, sig + 32);
	pack(t, &r);
	return memcmp(t, sig, 32) ? -1 : 0;
}

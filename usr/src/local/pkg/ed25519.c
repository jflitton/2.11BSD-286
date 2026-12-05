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
 * A signature is checked with one pass over the bits of its two scalars: a doubling
 * for each bit, and an addition of the base point, the key, or their sum, where a
 * bit is set. About 4,000 multiplications in all, where TweetNaCl's two ladders and
 * its inversion take some 10,000.
 */
#include "ed25519.h"
#include "sha.h"

typedef uint16_t gf[16];

/* a point: x = X/Z, y = Y/Z, and xy = T/Z */
struct point {
	gf x, y, z, t;
};

/* a point ready to be added to another: Y+X, Y-X, 2dT and Z */
struct cached {
	gf yplusx, yminusx, t2d, z;
};

void fe_mul(gf o, const gf a, const gf b);
void fe_sq(gf o, const gf a);

static const gf gf0, gf1 = { 1 };

/* the curve's d and 2d, the base point (X, Y), and sqrt(-1), the low limb first */
static const gf D = {
	0x78a3, 0x1359, 0x4dca, 0x75eb, 0xd8ab, 0x4141, 0x0a4d, 0x0070,
	0xe898, 0x7779, 0x4079, 0x8cc7, 0xfe73, 0x2b6f, 0x6cee, 0x5203,
};
static const gf D2 = {
	0xf159, 0x26b2, 0x9b94, 0xebd6, 0xb156, 0x8283, 0x149a, 0x00e0,
	0xd130, 0xeef3, 0x80f2, 0x198e, 0xfce7, 0x56df, 0xd9dc, 0x2406,
};
static const gf X = {
	0xd51a, 0x8f25, 0x2d60, 0xc956, 0xa7b2, 0x9525, 0xc760, 0x692c,
	0xdc5c, 0xfdd6, 0xe231, 0xc0a4, 0x53fe, 0xcd6e, 0x36d3, 0x2169,
};
static const gf Y = {
	0x6658, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666,
	0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666,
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

/* r = 2p (ref10's doubling, with a = -1) */
static void
dbl(struct point *r, const struct point *p)
{
	gf a, b, c, e, f, g, h;

	fe_sq(a, p->x);
	fe_sq(b, p->y);
	fe_sq(c, p->z);
	fe_add(c, c, c);
	fe_add(e, p->x, p->y);
	fe_sq(e, e);
	fe_add(g, b, a);
	fe_sub(f, b, a);
	fe_sub(e, e, g);
	fe_sub(h, c, f);
	fe_mul(r->x, e, h);
	fe_mul(r->y, g, f);
	fe_mul(r->z, f, h);
	fe_mul(r->t, e, g);
}

/* r = p + q (ref10's addition) */
static void
add(struct point *r, const struct point *p, const struct cached *q)
{
	gf a, b, c, d, t;

	fe_add(t, p->y, p->x);
	fe_mul(a, t, q->yplusx);
	fe_sub(t, p->y, p->x);
	fe_mul(b, t, q->yminusx);
	fe_mul(c, q->t2d, p->t);
	fe_mul(d, p->z, q->z);
	fe_add(d, d, d);
	fe_sub(t, a, b);		/* e */
	fe_add(a, a, b);		/* h */
	fe_add(b, d, c);		/* g */
	fe_sub(c, d, c);		/* f */
	fe_mul(r->x, t, c);
	fe_mul(r->y, b, a);
	fe_mul(r->z, b, c);
	fe_mul(r->t, t, a);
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

static int
bit(const unsigned char *s, int i)
{
	return (s[i >> 3] >> (i & 7)) & 1;
}

/* r = sB + kA, B the base point */
static void
mul2(struct point *r, const unsigned char *s, const unsigned char *k,
	const struct point *a)
{
	static struct point b, t;
	static struct cached cb, ca, cab;
	int i, sb, kb;

	set(b.x, X);
	set(b.y, Y);
	set(b.z, gf1);
	fe_mul(b.t, X, Y);
	cache(&cb, &b);
	cache(&ca, a);
	add(&t, &b, &ca);
	cache(&cab, &t);
	set(r->x, gf0);
	set(r->y, gf1);
	set(r->z, gf1);
	set(r->t, gf0);
	for (i = 255; i >= 0 && !bit(s, i) && !bit(k, i); i--)
		;
	for (; i >= 0; i--) {
		dbl(r, r);
		sb = bit(s, i);
		kb = bit(k, i);
		if (sb && kb)
			add(r, r, &cab);
		else if (sb)
			add(r, r, &cb);
		else if (kb)
			add(r, r, &ca);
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
	mul2(&r, sig + 32, k, &a);
	pack(t, &r);
	return memcmp(t, sig, 32) ? -1 : 0;
}

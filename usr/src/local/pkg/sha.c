/*
 * SHA-256 and SHA-512 (FIPS 180-4), and hex conversion. The 286's compiler has no 64-bit
 * integer, so SHA-512's words are pairs of 32-bit halves, high first, and the lengths
 * count bytes in 32 bits: nothing pkg hashes is 4 GB.
 */
#include "sha.h"

#define ROR32(x, n)	(((x) >> (n)) | ((x) << (32 - (n))))

#ifdef BSD2_11
/* in assembly (sha256.s) */
void sha256_block(sha256_ctx *c, const unsigned char *p);
#else
static const uint32_t K256[64] = {
	0x428a2f98UL, 0x71374491UL, 0xb5c0fbcfUL, 0xe9b5dba5UL,
	0x3956c25bUL, 0x59f111f1UL, 0x923f82a4UL, 0xab1c5ed5UL,
	0xd807aa98UL, 0x12835b01UL, 0x243185beUL, 0x550c7dc3UL,
	0x72be5d74UL, 0x80deb1feUL, 0x9bdc06a7UL, 0xc19bf174UL,
	0xe49b69c1UL, 0xefbe4786UL, 0x0fc19dc6UL, 0x240ca1ccUL,
	0x2de92c6fUL, 0x4a7484aaUL, 0x5cb0a9dcUL, 0x76f988daUL,
	0x983e5152UL, 0xa831c66dUL, 0xb00327c8UL, 0xbf597fc7UL,
	0xc6e00bf3UL, 0xd5a79147UL, 0x06ca6351UL, 0x14292967UL,
	0x27b70a85UL, 0x2e1b2138UL, 0x4d2c6dfcUL, 0x53380d13UL,
	0x650a7354UL, 0x766a0abbUL, 0x81c2c92eUL, 0x92722c85UL,
	0xa2bfe8a1UL, 0xa81a664bUL, 0xc24b8b70UL, 0xc76c51a3UL,
	0xd192e819UL, 0xd6990624UL, 0xf40e3585UL, 0x106aa070UL,
	0x19a4c116UL, 0x1e376c08UL, 0x2748774cUL, 0x34b0bcb5UL,
	0x391c0cb3UL, 0x4ed8aa4aUL, 0x5b9cca4fUL, 0x682e6ff3UL,
	0x748f82eeUL, 0x78a5636fUL, 0x84c87814UL, 0x8cc70208UL,
	0x90befffaUL, 0xa4506cebUL, 0xbef9a3f7UL, 0xc67178f2UL,
};

static void
sha256_block(sha256_ctx *c, const unsigned char *p)
{
	uint32_t w[64], a, b, d, e, f, g, h, cc, t1, t2;
	int i;

	for (i = 0; i < 16; i++)
		w[i] = (uint32_t)p[4 * i] << 24 | (uint32_t)p[4 * i + 1] << 16 |
			(uint32_t)p[4 * i + 2] << 8 | p[4 * i + 3];
	for (; i < 64; i++)
		w[i] = (ROR32(w[i - 2], 17) ^ ROR32(w[i - 2], 19) ^ (w[i - 2] >> 10)) +
			w[i - 7] + (ROR32(w[i - 15], 7) ^ ROR32(w[i - 15], 18) ^
			(w[i - 15] >> 3)) + w[i - 16];
	a = c->h[0], b = c->h[1], cc = c->h[2], d = c->h[3];
	e = c->h[4], f = c->h[5], g = c->h[6], h = c->h[7];
	for (i = 0; i < 64; i++) {
		t1 = h + (ROR32(e, 6) ^ ROR32(e, 11) ^ ROR32(e, 25)) + ((e & f) ^ (~e & g)) +
			K256[i] + w[i];
		t2 = (ROR32(a, 2) ^ ROR32(a, 13) ^ ROR32(a, 22)) +
			((a & b) ^ (a & cc) ^ (b & cc));
		h = g, g = f, f = e, e = d + t1, d = cc, cc = b, b = a, a = t1 + t2;
	}
	c->h[0] += a, c->h[1] += b, c->h[2] += cc, c->h[3] += d;
	c->h[4] += e, c->h[5] += f, c->h[6] += g, c->h[7] += h;
}
#endif

void
sha256_init(sha256_ctx *c)
{
	static const uint32_t iv[8] = {
	0x6a09e667UL, 0xbb67ae85UL, 0x3c6ef372UL, 0xa54ff53aUL,
	0x510e527fUL, 0x9b05688cUL, 0x1f83d9abUL, 0x5be0cd19UL,
	};

	memcpy(c->h, iv, sizeof(iv));
	c->len = 0;
}

void
sha256_update(sha256_ctx *c, const void *data, size_t n)
{
	const unsigned char *p = data;
	size_t used = (size_t)(c->len % 64);

	c->len += n;
	if (used) {
		size_t take = 64 - used < n ? 64 - used : n;

		memcpy(c->buf + used, p, take);
		p += take, n -= take;
		if (used + take < 64)
			return;
		sha256_block(c, c->buf);
	}
	for (; n >= 64; p += 64, n -= 64)
		sha256_block(c, p);
	memcpy(c->buf, p, n);
}

/* the length in bits, big-endian, in the last 8 bytes of pad */
static void
putbits(unsigned char *pad, uint32_t len)
{
	uint32_t hi = len >> 29, lo = len << 3;
	int i;

	for (i = 0; i < 4; i++) {
		pad[i] = hi >> (24 - 8 * i);
		pad[4 + i] = lo >> (24 - 8 * i);
	}
}

void
sha256_final(sha256_ctx *c, unsigned char out[32])
{
	unsigned char pad[72];
	size_t n = 64 - (size_t)((c->len + 8) % 64);
	uint32_t len = c->len;
	int i;

	memset(pad, 0, sizeof(pad));
	pad[0] = 0x80;
	putbits(pad + n, len);
	sha256_update(c, pad, n + 8);
	for (i = 0; i < 32; i++)
		out[i] = c->h[i / 4] >> (24 - 8 * (i % 4));
}

/*
 * SHA-512's 64-bit words, in halves: x[0] high, x[1] low. sum() adds with the carry
 * from the low half; rot() rotates right and shr() shifts right by n < 64.
 */
/* each constant as its high and low halves */
static const uint32_t K512[160] = {
	0x428a2f98UL, 0xd728ae22UL, 0x71374491UL, 0x23ef65cdUL,
	0xb5c0fbcfUL, 0xec4d3b2fUL, 0xe9b5dba5UL, 0x8189dbbcUL,
	0x3956c25bUL, 0xf348b538UL, 0x59f111f1UL, 0xb605d019UL,
	0x923f82a4UL, 0xaf194f9bUL, 0xab1c5ed5UL, 0xda6d8118UL,
	0xd807aa98UL, 0xa3030242UL, 0x12835b01UL, 0x45706fbeUL,
	0x243185beUL, 0x4ee4b28cUL, 0x550c7dc3UL, 0xd5ffb4e2UL,
	0x72be5d74UL, 0xf27b896fUL, 0x80deb1feUL, 0x3b1696b1UL,
	0x9bdc06a7UL, 0x25c71235UL, 0xc19bf174UL, 0xcf692694UL,
	0xe49b69c1UL, 0x9ef14ad2UL, 0xefbe4786UL, 0x384f25e3UL,
	0x0fc19dc6UL, 0x8b8cd5b5UL, 0x240ca1ccUL, 0x77ac9c65UL,
	0x2de92c6fUL, 0x592b0275UL, 0x4a7484aaUL, 0x6ea6e483UL,
	0x5cb0a9dcUL, 0xbd41fbd4UL, 0x76f988daUL, 0x831153b5UL,
	0x983e5152UL, 0xee66dfabUL, 0xa831c66dUL, 0x2db43210UL,
	0xb00327c8UL, 0x98fb213fUL, 0xbf597fc7UL, 0xbeef0ee4UL,
	0xc6e00bf3UL, 0x3da88fc2UL, 0xd5a79147UL, 0x930aa725UL,
	0x06ca6351UL, 0xe003826fUL, 0x14292967UL, 0x0a0e6e70UL,
	0x27b70a85UL, 0x46d22ffcUL, 0x2e1b2138UL, 0x5c26c926UL,
	0x4d2c6dfcUL, 0x5ac42aedUL, 0x53380d13UL, 0x9d95b3dfUL,
	0x650a7354UL, 0x8baf63deUL, 0x766a0abbUL, 0x3c77b2a8UL,
	0x81c2c92eUL, 0x47edaee6UL, 0x92722c85UL, 0x1482353bUL,
	0xa2bfe8a1UL, 0x4cf10364UL, 0xa81a664bUL, 0xbc423001UL,
	0xc24b8b70UL, 0xd0f89791UL, 0xc76c51a3UL, 0x0654be30UL,
	0xd192e819UL, 0xd6ef5218UL, 0xd6990624UL, 0x5565a910UL,
	0xf40e3585UL, 0x5771202aUL, 0x106aa070UL, 0x32bbd1b8UL,
	0x19a4c116UL, 0xb8d2d0c8UL, 0x1e376c08UL, 0x5141ab53UL,
	0x2748774cUL, 0xdf8eeb99UL, 0x34b0bcb5UL, 0xe19b48a8UL,
	0x391c0cb3UL, 0xc5c95a63UL, 0x4ed8aa4aUL, 0xe3418acbUL,
	0x5b9cca4fUL, 0x7763e373UL, 0x682e6ff3UL, 0xd6b2b8a3UL,
	0x748f82eeUL, 0x5defb2fcUL, 0x78a5636fUL, 0x43172f60UL,
	0x84c87814UL, 0xa1f0ab72UL, 0x8cc70208UL, 0x1a6439ecUL,
	0x90befffaUL, 0x23631e28UL, 0xa4506cebUL, 0xde82bde9UL,
	0xbef9a3f7UL, 0xb2c67915UL, 0xc67178f2UL, 0xe372532bUL,
	0xca273eceUL, 0xea26619cUL, 0xd186b8c7UL, 0x21c0c207UL,
	0xeada7dd6UL, 0xcde0eb1eUL, 0xf57d4f7fUL, 0xee6ed178UL,
	0x06f067aaUL, 0x72176fbaUL, 0x0a637dc5UL, 0xa2c898a6UL,
	0x113f9804UL, 0xbef90daeUL, 0x1b710b35UL, 0x131c471bUL,
	0x28db77f5UL, 0x23047d84UL, 0x32caab7bUL, 0x40c72493UL,
	0x3c9ebe0aUL, 0x15c9bebcUL, 0x431d67c4UL, 0x9c100d4cUL,
	0x4cc5d4beUL, 0xcb3e42b6UL, 0x597f299cUL, 0xfc657e2aUL,
	0x5fcb6fabUL, 0x3ad6faecUL, 0x6c44198cUL, 0x4a475817UL,
};

static void
sum(uint32_t *r, const uint32_t *a)
{
	uint32_t lo = r[1] + a[1];

	r[0] += a[0] + (lo < a[1]);
	r[1] = lo;
}

static void
rot(uint32_t *r, const uint32_t *x, int n)
{
	uint32_t h = x[0], l = x[1], t;

	if (n >= 32) {
		t = h, h = l, l = t;
		n -= 32;
	}
	if (n) {
		r[0] = h >> n | l << (32 - n);
		r[1] = l >> n | h << (32 - n);
	} else
		r[0] = h, r[1] = l;
}

static void
shr(uint32_t *r, const uint32_t *x, int n)
{
	r[0] = x[0] >> n;
	r[1] = x[1] >> n | x[0] << (32 - n);
}

/* r = x rotated by a, b and c (c a shift if shift), xored */
static void
mix(uint32_t *r, const uint32_t *x, int a, int b, int c, int shift)
{
	uint32_t t[2];

	rot(r, x, a);
	rot(t, x, b);
	r[0] ^= t[0], r[1] ^= t[1];
	if (shift)
		shr(t, x, c);
	else
		rot(t, x, c);
	r[0] ^= t[0], r[1] ^= t[1];
}

static void
sha512_block(sha512_ctx *c, const unsigned char *p)
{
	uint32_t w[160], v[16], t1[2], t2[2], s[2];
	int i, j;

	for (i = 0; i < 32; i++)
		w[i] = (uint32_t)p[4 * i] << 24 | (uint32_t)p[4 * i + 1] << 16 |
			(uint32_t)p[4 * i + 2] << 8 | p[4 * i + 3];
	for (i = 16; i < 80; i++) {
		uint32_t *r = &w[2 * i];

		mix(r, &w[2 * (i - 2)], 19, 61, 6, 1);
		sum(r, &w[2 * (i - 7)]);
		mix(s, &w[2 * (i - 15)], 1, 8, 7, 1);
		sum(r, s);
		sum(r, &w[2 * (i - 16)]);
	}
	memcpy(v, c->h, sizeof(v));	/* a b c d e f g h, at 0 2 4 ... 14 */
	for (i = 0; i < 80; i++) {
		/* t1 = h + S1(e) + ch(e, f, g) + K[i] + w[i] */
		t1[0] = v[14], t1[1] = v[15];
		mix(s, &v[8], 14, 18, 41, 0);
		sum(t1, s);
		for (j = 0; j < 2; j++)
			s[j] = (v[8 + j] & v[10 + j]) ^ (~v[8 + j] & v[12 + j]);
		sum(t1, s);
		sum(t1, &K512[2 * i]);
		sum(t1, &w[2 * i]);
		/* t2 = S0(a) + maj(a, b, c) */
		mix(t2, &v[0], 28, 34, 39, 0);
		for (j = 0; j < 2; j++)
			s[j] = (v[j] & v[2 + j]) ^ (v[j] & v[4 + j]) ^ (v[2 + j] & v[4 + j]);
		sum(t2, s);
		for (j = 15; j >= 2; j--)	/* h = g, g = f, ..., b = a */
			v[j] = v[j - 2];
		sum(&v[8], t1);			/* e = d + t1 */
		v[0] = t1[0], v[1] = t1[1];	/* a = t1 + t2 */
		sum(&v[0], t2);
	}
	for (i = 0; i < 16; i += 2)
		sum(&c->h[i], &v[i]);
}

void
sha512_init(sha512_ctx *c)
{
	static const uint32_t iv[16] = {
	0x6a09e667UL, 0xf3bcc908UL, 0xbb67ae85UL, 0x84caa73bUL,
	0x3c6ef372UL, 0xfe94f82bUL, 0xa54ff53aUL, 0x5f1d36f1UL,
	0x510e527fUL, 0xade682d1UL, 0x9b05688cUL, 0x2b3e6c1fUL,
	0x1f83d9abUL, 0xfb41bd6bUL, 0x5be0cd19UL, 0x137e2179UL,
	};

	memcpy(c->h, iv, sizeof(iv));
	c->len = 0;
}

void
sha512_update(sha512_ctx *c, const void *data, size_t n)
{
	const unsigned char *p = data;
	size_t used = (size_t)(c->len % 128);

	c->len += n;
	if (used) {
		size_t take = 128 - used < n ? 128 - used : n;

		memcpy(c->buf + used, p, take);
		p += take, n -= take;
		if (used + take < 128)
			return;
		sha512_block(c, c->buf);
	}
	for (; n >= 128; p += 128, n -= 128)
		sha512_block(c, p);
	memcpy(c->buf, p, n);
}

void
sha512_final(sha512_ctx *c, unsigned char out[64])
{
	unsigned char pad[144];
	size_t n = 128 - (size_t)((c->len + 16) % 128);
	uint32_t len = c->len;
	int i;

	memset(pad, 0, sizeof(pad));
	pad[0] = 0x80;
	putbits(pad + n + 8, len);	/* a 128-bit length: the first 8 bytes stay 0 */
	sha512_update(c, pad, n + 16);
	for (i = 0; i < 64; i++)
		out[i] = c->h[i / 4] >> (24 - 8 * (i % 4));
}

void
hex(const unsigned char *in, size_t n, char *out)
{
	static const char digits[] = "0123456789abcdef";

	while (n--) {
		*out++ = digits[*in >> 4];
		*out++ = digits[*in++ & 15];
	}
	*out = 0;
}

int
unhex(const char *s, unsigned char *out, size_t n)
{
	size_t i;

	for (i = 0; i < 2 * n; i++) {
		int c = s[i], v;

		if (c >= '0' && c <= '9')
			v = c - '0';
		else if (c >= 'a' && c <= 'f')
			v = c - 'a' + 10;
		else if (c >= 'A' && c <= 'F')
			v = c - 'A' + 10;
		else
			return -1;
		if (i & 1)
			out[i / 2] |= v;
		else
			out[i / 2] = v << 4;
	}
	return s[2 * n] ? -1 : 0;
}

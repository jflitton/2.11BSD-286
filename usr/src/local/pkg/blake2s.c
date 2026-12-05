/*
 * BLAKE2s-256 (RFC 7693), with no key. pkg hashes packages with it, and a package list
 * before its signature is checked. On the 286 it is nearly three times as fast as
 * SHA-256: its words are little-endian, as the 286's are, and its rotations by 16 and
 * 8 bits are a swap of words or of bytes. On 2.11BSD the compression function is in
 * assembly (b2s.s).
 */
#include "blake2s.h"

static const uint32_t iv[8] = {
	0x6a09e667UL, 0xbb67ae85UL, 0x3c6ef372UL, 0xa54ff53aUL,
	0x510e527fUL, 0x9b05688cUL, 0x1f83d9abUL, 0x5be0cd19UL,
};

#ifdef BSD2_11
void blake2s_compress(blake2s_ctx *c, const unsigned char *p, int last);
#else
/* the order the message words are taken in, round by round */
static const unsigned char sigma[10][16] = {
	{ 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 },
	{ 14, 10, 4, 8, 9, 15, 13, 6, 1, 12, 0, 2, 11, 7, 5, 3 },
	{ 11, 8, 12, 0, 5, 2, 15, 13, 10, 14, 3, 6, 7, 1, 9, 4 },
	{ 7, 9, 3, 1, 13, 12, 11, 14, 2, 6, 5, 10, 4, 0, 15, 8 },
	{ 9, 0, 5, 7, 2, 4, 10, 15, 14, 1, 11, 12, 6, 8, 3, 13 },
	{ 2, 12, 6, 10, 0, 11, 8, 3, 4, 13, 7, 5, 15, 14, 1, 9 },
	{ 12, 5, 1, 15, 14, 13, 4, 10, 0, 7, 6, 3, 9, 2, 8, 11 },
	{ 13, 11, 7, 14, 12, 1, 3, 9, 5, 0, 15, 4, 8, 6, 2, 10 },
	{ 6, 15, 14, 9, 11, 3, 0, 8, 12, 2, 13, 7, 1, 4, 10, 5 },
	{ 10, 2, 8, 4, 7, 6, 1, 5, 15, 11, 9, 14, 3, 12, 13, 0 },
};

#define ROTR32(x, n)	(((x) >> (n)) | ((x) << (32 - (n))))

#define G(a, b, c, d, x, y) \
	(v[a] += v[b] + (x), v[d] = ROTR32(v[d] ^ v[a], 16), \
	v[c] += v[d], v[b] = ROTR32(v[b] ^ v[c], 12), \
	v[a] += v[b] + (y), v[d] = ROTR32(v[d] ^ v[a], 8), \
	v[c] += v[d], v[b] = ROTR32(v[b] ^ v[c], 7))

/* one 64-byte block into c->h; last marks the final block */
static void
blake2s_compress(blake2s_ctx *c, const unsigned char *p, int last)
{
	uint32_t v[16], m[16];
	const unsigned char *s;
	int i;

	for (i = 0; i < 16; i++)
		m[i] = (uint32_t)p[4 * i] | (uint32_t)p[4 * i + 1] << 8 |
			(uint32_t)p[4 * i + 2] << 16 | (uint32_t)p[4 * i + 3] << 24;
	for (i = 0; i < 8; i++) {
		v[i] = c->h[i];
		v[i + 8] = iv[i];
	}
	v[12] ^= c->t;
	if (last)
		v[14] = ~v[14];
	for (i = 0; i < 10; i++) {
		s = sigma[i];
		G(0, 4, 8, 12, m[s[0]], m[s[1]]);
		G(1, 5, 9, 13, m[s[2]], m[s[3]]);
		G(2, 6, 10, 14, m[s[4]], m[s[5]]);
		G(3, 7, 11, 15, m[s[6]], m[s[7]]);
		G(0, 5, 10, 15, m[s[8]], m[s[9]]);
		G(1, 6, 11, 12, m[s[10]], m[s[11]]);
		G(2, 7, 8, 13, m[s[12]], m[s[13]]);
		G(3, 4, 9, 14, m[s[14]], m[s[15]]);
	}
	for (i = 0; i < 8; i++)
		c->h[i] ^= v[i] ^ v[i + 8];
}
#endif

void
blake2s_init(blake2s_ctx *c)
{
	memcpy(c->h, iv, sizeof(iv));
	c->h[0] ^= 0x01010020UL;	/* a 32-byte hash, with no key */
	c->t = 0;
	c->n = 0;
}

/* A full buffer is compressed only when more comes, as the last block is marked. */
void
blake2s_update(blake2s_ctx *c, const void *data, size_t n)
{
	const unsigned char *p = data;
	size_t take;

	while (n > 0) {
		if (c->n == 64) {
			blake2s_compress(c, c->buf, 0);
			c->n = 0;
		}
		if (c->n == 0 && n > 64) {
			c->t += 64;
			blake2s_compress(c, p, 0);
			p += 64, n -= 64;
			continue;
		}
		take = 64 - c->n < n ? 64 - c->n : n;
		memcpy(c->buf + c->n, p, take);
		c->n += take, c->t += take;
		p += take, n -= take;
	}
}

void
blake2s_final(blake2s_ctx *c, unsigned char out[32])
{
	int i;

	memset(c->buf + c->n, 0, 64 - c->n);
	blake2s_compress(c, c->buf, 1);
	for (i = 0; i < 32; i++)
		out[i] = (unsigned char)(c->h[i / 4] >> (8 * (i % 4)));
}

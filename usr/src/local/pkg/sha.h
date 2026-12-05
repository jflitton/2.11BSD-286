/* SHA-512 (FIPS 180-4), inside Ed25519, and hex conversion */
#ifndef SHA_H
#define SHA_H

#include "sys.h"

typedef struct {
	uint32_t h[16];		/* 8 64-bit words, each high half first */
	uint32_t len;		/* in bytes */
	unsigned char buf[128];
} sha512_ctx;

void sha512_init(sha512_ctx *c);
void sha512_update(sha512_ctx *c, const void *data, size_t n);
void sha512_final(sha512_ctx *c, unsigned char out[64]);

/* out gets 64 hex digits and a 0 */
void hex(const unsigned char *in, size_t n, char *out);
/* 0, or -1 if s isn't exactly 2n hex digits */
int unhex(const char *s, unsigned char *out, size_t n);

#endif

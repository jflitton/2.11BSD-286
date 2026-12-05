/* BLAKE2s-256 (RFC 7693), with no key: package hashes, and what a list's signature signs */
#ifndef BLAKE2S_H
#define BLAKE2S_H

#include "sys.h"

typedef struct {
	uint32_t h[8];		/* first, where b2s.s finds it */
	uint32_t t;		/* bytes taken so far, buf's too: nothing pkg hashes is 4 GB */
	unsigned char buf[64];
	size_t n;		/* bytes in buf */
} blake2s_ctx;

void blake2s_init(blake2s_ctx *c);
void blake2s_update(blake2s_ctx *c, const void *data, size_t n);
void blake2s_final(blake2s_ctx *c, unsigned char out[32]);

#endif

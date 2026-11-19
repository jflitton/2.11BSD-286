/*
 * The Internet checksum of the mlen bytes at w, for the 286.  The bytes
 * are summed as 16-bit words, low byte first, in a long, and the sum is
 * folded to 16 bits.  ../pdp/cksum.c is the PDP-11 version, whose
 * assembly output an ed script finishes.
 */

#include "../globals.h"
#include <protocols/timed.h>

in_cksum(w, mlen)
	register u_short *w;
	register u_int mlen;
{
	register u_long sum = 0;

	while (mlen > 1) {
		sum += *w++;
		mlen -= 2;
	}
	if (mlen == 1)
		sum += *(u_char *)w;
	sum = (sum >> 16) + (sum & 0xffff);
	sum += (sum >> 16);
	return (~(u_short)sum);
}

/*
 * inflate_fast for gunzip: zlib's, with its loop in assembly
 * (fastloop.s).  zlib's own, inffast.c, is compiled as inflate_fast_c,
 * for what the loop does not take: a window that wraps (inflateBack's
 * never does), less than 8 bytes of input, or bits that are not the
 * top of the last byte read.  This port's own file (README.286).
 */
#include "zutil.h"
#include "inftrees.h"
#include "inflate.h"
#include "inffast.h"

/* What fastloop.s reads and leaves: the offsets are its F_ names. */
struct fast {
	unsigned char *in;	/* the byte the next bit is in */
	unsigned off;		/* and the bit, 0 to 7 */
	unsigned char *last;	/* decode while in is before last */
	unsigned char *out;
	unsigned char *end;	/* and out before end */
	unsigned char *beg;	/* where this call's output starts */
	unsigned char *wend;	/* the window's end */
	unsigned whave;		/* bytes in the window from before */
	code const *lcode;
	code const *dcode;
	unsigned lmask;
	unsigned dmask;
};

int	fastloop(struct fast *);
void ZLIB_INTERNAL inflate_fast_c(z_streamp, unsigned);

void ZLIB_INTERNAL
inflate_fast(z_streamp strm, unsigned start)
{
	struct inflate_state *state = (struct inflate_state *)strm->state;
	unsigned char *in = (unsigned char *)strm->next_in;
	unsigned char *inend = in + strm->avail_in;
	unsigned char *outend = strm->next_out + strm->avail_out;
	unsigned bits = state->bits;
	struct fast f;

	if (state->wnext != 0 || !state->sane || strm->avail_in < 8 ||
	    bits >= 8 || (bits != 0 && state->hold != (in[-1] >> (8 - bits)))) {
		inflate_fast_c(strm, start);
		return;
	}
	f.in = bits ? in - 1 : in;
	f.off = bits ? 8 - bits : 0;
	f.last = inend - 7;	/* a code reads at most 8 bytes from in */
	f.out = strm->next_out;
	f.end = outend - 257;	/* and writes at most 258 */
	f.beg = f.out - (start - strm->avail_out);
	f.wend = state->window + state->wsize;
	f.whave = state->whave;
	f.lcode = state->lencode;
	f.dcode = state->distcode;
	f.lmask = (1U << state->lenbits) - 1;
	f.dmask = (1U << state->distbits) - 1;

	switch (fastloop(&f)) {
	case 1:
		state->mode = TYPE;
		break;
	case 2:
		strm->msg = (z_const char *)"invalid distance too far back";
		state->mode = BAD;
		break;
	case 3:
		strm->msg = (z_const char *)"invalid distance code";
		state->mode = BAD;
		break;
	case 4:
		strm->msg = (z_const char *)"invalid literal/length code";
		state->mode = BAD;
		break;
	}

	/* The bits left over, as zlib leaves them: fewer than 8. */
	if (f.off) {
		strm->next_in = f.in + 1;
		state->bits = 8 - f.off;
		state->hold = *f.in >> f.off;
	} else {
		strm->next_in = f.in;
		state->bits = 0;
		state->hold = 0;
	}
	strm->avail_in = (unsigned)(inend - strm->next_in);
	strm->next_out = f.out;
	strm->avail_out = (unsigned)(outend - f.out);
}

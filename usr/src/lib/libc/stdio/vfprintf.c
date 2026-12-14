/*
 * Copyright (c) 2020 Anders Magnusson (ragge@tethuvudet.se).
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR
 * IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
 * OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
 * IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT,
 * INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
 * NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#if defined(LIBC_SCCS) && !defined(lint)
static char sccsid[] = "@(#)wbuf.c      1.0 (2.11BSD) 2025/12/26";
#endif

#include <stdarg.h>
#include <stdlib.h>
#include <stdio.h>
#include <limits.h>
#include <string.h>

#include "local.h"

#define	SZBUF	84	/* Max # of digits (est.) */

/*
 * matchtab[] contains everything that can be matched in a format string.
 * mjump[] corresponds to matchtab to tell which case entry to go to.
 */
char matchtab[] = {
	'-', '+', ' ', '#', '0',			/* flags */
#define	LCBASE	5
	'j', 'z', 't', 'L', 'h', 'l',			/* length/conversion */
#define	NUMBASE	11
	'1', '2', '3', '4', '5', '6', '7', '8', '9', '.', '*', /* prec digits */
#define	IBASE	22
	'o', 'u', 'd', 'i', 'x', 'X', 'p',		/* integer etc */
#define	SPBASE	29
	'c', 'n', 's',					/* specials */
#define	FPBASE	32
	'f', 'F', 'e', 'E', 'g', 'G', 'a', 'A',		/* floating point */
#define	CBASE	40
	'O', 'U', 'D', 0				/* compat */
};

int lmods[] = { FLADJ, FPLUS, FSPC, FALT, FZERO, MLONG, 0, 0, 0, MCHAR, MLONG };
int convtab[] = { 0, CDEC, CSGN+CDEC, CSGN+CDEC, CHEX, CHEX+CUC, FALT };
char _hextab[] = "0123456789ABCDEF";

/*
 * For each character, its index in matchtab plus one, or 0 if it is
 * not in matchtab.  The first printf fills this in.  Searching matchtab
 * took a third of the time of a printf with short conversions: 's' is
 * the 31st entry.
 */
static char mplace[128];
static int mready;

int gnum(char **, struct prinfo *);
void prstr(char *b, char *e, struct prinfo *pi);
void putwth(register struct prinfo *pi);
static int sbprintf(FILE *, const char *, va_list);

int
__svfprintf(FILE *iob, const char *fmt, va_list ap)
{
	struct prinfo pri;
	char *lastw;
	register char *mtab;
	register int ch;
	register char *chp;
	unsigned long l;
	unsigned u;
	char buf[SZBUF];

	if ((iob->_flags & (__SNBF|__SWR|__SRW)) == (__SNBF|__SWR) &&
	    iob->_file >= 0)
		return (sbprintf(iob, fmt, ap));
	if (!mready) {
		for (ch = 0; matchtab[ch]; ch++)
			mplace[matchtab[ch]] = ch + 1;
		mready = 1;
	}
	pri.nwrtn = 0;
	pri.iob = iob;
	pri.app = &ap;
	pri.bend = buf + (pri.nallo = SZBUF);

loop:
	chp = fmt;
	lastw = chp;
	while (*chp && *chp != '%')
		chp++;
	if (chp != lastw)
		prstr(lastw, chp, &pri);
	if (*chp++ == 0)
		return pri.nwrtn;
	fmt = chp;
	pri.ndigit = 1;
	pri.width = pri.flags = 0;
	for (;;) {
		ch = *fmt & 0200 ? 0 : mplace[*fmt];
		ch = ch ? ch - 1 : sizeof matchtab - 1;	/* else matchtab's 0 */
		mtab = &matchtab[ch];
		fmt++;
		if (*mtab == 0) {
			prstr(fmt-1, fmt, &pri);
			goto loop;
		}

		if (ch < NUMBASE) {
			pri.flags += lmods[ch];
			if (pri.flags & FLADJ)
				pri.flags &= ~FZERO;
			continue;

		} else if (ch < IBASE) {
			fmt--;
			if ((pri.width = gnum(&fmt, &pri)) < 0)
				pri.width = -pri.width, pri.flags |= FLADJ;
			pri.ndigit = 1;
			if (*fmt == '.') {
				fmt++;
				pri.ndigit = gnum(&fmt, &pri);
				pri.flags |= NDFND;
			}
			continue;

		} else if (ch < SPBASE) {
intfmt:			mtab = (char *)&pri.flags;
#define	FLAGP *(int *)mtab
			FLAGP |= convtab[ch - IBASE];

			ch = pri.width;
			if ((FLAGP & NDFND) && ch < pri.ndigit)
				ch = pri.ndigit;
			if (ch > pri.nallo)
				pri.bend = (char *)alloca(pri.nallo = ch) + ch;

#ifdef __pdp11__
			if (FLAGP & (MLONG|MLLONG)) {
				l = *(long *)ap; ap += 3;
			} else
				l = *(int *)ap++;
			ap++;
#else
			l = (FLAGP & (MLONG|MLLONG)) ?
			    va_arg(ap, long) : (long)va_arg(ap, int);
#endif

			if (FLAGP & CSGN) {
				FLAGP &= ~FALT;
				if ((long)l < 0)
					l = -(long)l, FLAGP |= ISNEG;
			} else {
				FLAGP &= ~(FSPC|FPLUS);
				if ((FLAGP & (MLONG|MLLONG)) == 0)
					l = (unsigned int)l;
			}

			ch = 8;
			if (FLAGP & CDEC)
				ch = 10;
			if (FLAGP & CHEX) {
				ch <<= 1;
				if (l == 0)
					FLAGP &= ~FALT;
			}
			mtab = chp = pri.bend;

			if (l == 0 && pri.ndigit)
				*--chp = '0';
			/*
			 * Dividing a long calls a library routine, twice
			 * for each digit.  Once the rest fits in an
			 * unsigned, the machine's own division is used.
			 */
			while (l > UINT_MAX) {
				*--chp = _hextab[l % ch];
				l /= ch;
			}
			for (u = l; u; u /= ch)
				*--chp = _hextab[u % ch];
			if ((pri.flags & CUC) == 0)
				for (u = 0; chp + u < mtab; u++)
					chp[u] |= ' '; /* make lowercase */
		} else if (ch < FPBASE) {
			if (*mtab == 'c') {
#ifdef __pdp11__
				chp = ap++;
				mtab = ap++;
#else
				char *cw = va_arg(ap, int);
				mtab = chp = &cw;
				mtab++;
#endif
			} else if (*mtab == 's') { // s
				mtab = chp = va_arg(ap, char *);
				ch = INT_MAX; /* XXX */
				if (pri.flags & NDFND)
					ch = pri.ndigit;
				while (*mtab != 0 && mtab - chp < ch)
					mtab++;
				/*
				 * 80286: with no flags, width or
				 * precision, the string goes out as it
				 * is, without the padding below.
				 */
				if (pri.flags == 0 && pri.width == 0) {
					prstr(chp, mtab, &pri);
					goto loop;
				}
			} else { /* 'n' */
				/* XXX missing char/short/long check */
				*va_arg(ap, int *) = pri.nwrtn;
				goto loop;
			}
			pri.flags &= ~(FALT|FPLUS|FSPC|NDFND);
		} else if (ch < CBASE) {
			chp = __pfcom(*mtab, &pri);
			mtab = pri.bend;
		} else { // compat
			pri.flags |= MLONG;
			ch -= (CBASE-IBASE);
			goto intfmt;
		}
		/*
		 * Input:
		 * bbeg, bend = beginning and end of buffer.
		 * will do width padding and aligning.
		 *
		 *  R-adj0	Z+ width num
		 *
		 *  L-adj	Z+      num width_
		 *  L-adj.p	Z+ prec num width
		 *
		 *  R-adj+	Width Z+ prec num
		 *  R-adj_.p	width Z+ prec num
		 *  R-adj_	width Z+      num
		 *  R-adj	      Z+      num
		 */
		/* mtab == end buffer, chp == beg buffer */
		ch = pri.flags;
		if (ch & NDFND) {
			pri.ndigit -= (mtab - chp);
			while (pri.ndigit-- > 0)
				*--chp = '0';
		} else if (ch & FZERO) {
			pri.width -= (mtab - chp);
			if (ch & (FALT|ISNEG|FPLUS|FSPC)) {
				pri.width--;
				if (ch & CHEX)
					pri.width--;
			}
			if ((ch & (CHEX|CDEC|FALT)) == FALT && pri.width > 0)
				pri.width++;
				
			while (pri.width-- > 0)
				*--chp = '0';
		}
		if (ch & FALT) {
			if (ch & CHEX) {
				*--chp = 'X';
				if ((ch & CUC) == 0)
					*chp = 'x';
			}
			if (*chp != '0')
				*--chp = '0';
		} else if (ch & ISNEG)
			*--chp = '-';
		else if (ch & FPLUS)
			*--chp = '+';
		else if (ch & FSPC)
			*--chp = ' ';
		pri.width -= (mtab - chp);

		if ((ch &= FLADJ) == 0 && pri.width > 0)
			putwth(&pri);
		prstr(chp, mtab, &pri);
		if (ch && pri.width > 0)
			putwth(&pri);

		break;
	}

goto loop;
}

/*
 * Get size of a field.
 */
static int
gnum(char **f, struct prinfo *pi)
{
	register int n = 0;
	register char *fmt = *f;

	if (*fmt == '*') {
		n = va_arg(*pi->app, int);
		fmt++;
	} else {
		while (*fmt >= '0' && *fmt <= '9')
			n = n * 10 + *fmt++ - '0';
	}
	*f = fmt;
	return n;
}

/*
 * Write the characters from b to e.  putc does what fputc does, but
 * without a function call for each character.  80286: when they all fit
 * in the buffer, as they do for sprintf, one memcpy puts them where
 * putc would have.  A line-buffered or unbuffered stream has no room
 * by this count (_w), so its output still goes through putc.
 */
static void
prstr(register char *b, char *e, register struct prinfo *pi)
{
	FILE *fp = pi->iob;
	int n = e - b;

	pi->nwrtn += n;
	if (n <= fp->_w) {
		if (n > 0) {
			memcpy(fp->_p, b, n);
			fp->_p += n;
			fp->_w -= n;
		}
		return;
	}
	while (b < e)
		putc(*b++, fp);
}

static void
putwth(register struct prinfo *pi)
{
	register int w = pi->width;

	while (w-- > 0)
		putc(' ', pi->iob), pi->nwrtn++;
}

/*
 * Characters go out one at a time with putc.  On an unbuffered stream,
 * such as stderr, each one is a write of its own: a getpass prompt
 * came through telnet one character per packet.  So format into a
 * buffer here, as 4.4BSD's __sbprintf and 4.3BSD's fprintf did, and
 * write it all at once.  This is done only for a stream that is
 * written and not read, so that no ungetc data is in the way.
 */
static int
sbprintf(register FILE *fp, const char *fmt, va_list ap)
{
	FILE fake;
	unsigned char buf[256];
	int ret;

	fake = *fp;
	fake._flags = fp->_flags & ~__SNBF;
	fake._bf._base = fake._p = buf;
	fake._bf._size = fake._w = sizeof (buf);
	fake._lbfsize = 0;
	ret = __svfprintf(&fake, fmt, ap);
	if (__sflush(&fake))
		ret = EOF;
	if (fake._flags & __SERR)
		fp->_flags |= __SERR;
	return (ret);
}

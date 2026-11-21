#if	!defined(lint) && defined(DOSCCS)
static	char	sccsid[] = "@(#)cpp.h	1.1 (2.11BSD) 2025/8/29";
#endif

/*
 * Copyright (c) 2004,2010 Anders Magnusson (ragge@ludd.luth.se).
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

#include <stdio.h>	/* for debug/printf */
#if LIBVMF
#include <vmf.h>
#endif

typedef unsigned char usch;

/*
 * The type that #if arithmetic uses.  On the PDP-11 and the 286 the C
 * compiler treats long long as long.  A compiler with a longer long
 * long would call helper routines for the arithmetic, and the C
 * library of a 16-bit machine does not have them.  When cpp is built
 * for another machine to behave as it does on the 286 (i286/Makefile),
 * CPPLONG is set to that machine's 32-bit type.
 */
#ifndef CPPLONG
#if defined(pdp11) || defined(i286)
#define	CPPLONG	long
#else
#define	CPPLONG	long long
#endif
#endif
typedef	CPPLONG cpplong;
typedef	unsigned CPPLONG ucpplong;

extern	int	trulvl;
extern	int	flslvl;
extern	int	elflvl;
extern	int	elslvl;
extern	int	dflag;
extern	int	tflag, Aflag, Cflag, Pflag;
extern	int	Mflag, dMflag, MPflag, MMDflag;
extern	char	*Mfile, *MPfile;
extern	int	defining, inclevel;

/* args for lookup() */
#define FIND    0
#define ENTER   1

/* buffer used internally; the 286's int is 16 bits in any model */
#if SIZEOF_INT_P == 2 || LIBVMF || defined(i286)
#define CPPL2	8
typedef	unsigned short mvtyp;
#else
#define CPPL2	14
typedef	unsigned int mvtyp;
#endif

#define	CPPBUF		(1 << CPPL2)
#define	CPPIBUF		1024	/* bytes read from a file at once: a block */
#define	CPPOBUF		2048	/* bytes written at once */
#define	VALPTR(x)	((x) & (CPPBUF-1))
#define	VALBUF(x)	((x) >> CPPL2)
#define	MKVAL(b, c)	(((b) << CPPL2) + (c))

#define	MAXARGS	128	/* Max # of args to a macro. Should be enough */
#define	MAXIDSZ	63	/* Max length of C99 identifier; 5.2.4.1 */

#define	PBMAX	10	/* min pushbackbuffer size */

#define	FUNLIKE	0
#define	CTRLOC	1	/* __COUNTER__ */
#define	DEFLOC	2	/* defined */
#define	PRAGLOC	3	/* _Pragma */
#define	LINLOC	4	/* __LINE__ */
#define	FILLOC	5	/* __FILE__ */
#define	TIMLOC	6	/* __TIME__ */
#define	DATLOC	7	/* __DATE__ */
#define OBJCT	8
#define VARG	9	/* has varargs */

/* The following must be > MAXARGS since they are following WARN */
#define C99ARG	253	/* C99 vararg */
#define GCCARG	254	/* gcc vararg that may be replaced with 0 */

#define WARN	1	/* SOH, not legal char */
#define CONC	2	/* STX, not legal char */
#define SNUFF	3	/* ETX, not legal char */
#define	BLKID	4	/* EOT, not legal char */
#define	BLKID2	5	/* ENQ, not legal char */

/* Used in macro expansion */
#define	L2MAX	32			/* max index into blocker pages */
#define	MKB(l,h)	(l+((h)<<8))

/* quick checks for some characters */
#define C_SPEC	0001		/* for fastscan() parsing */
#define C_2	0002		/* for yylex() tokenizing */
#define C_WSNL	0004		/* ' ','\t','\r','\n' */
#define C_ID	0010		/* [_a-zA-Z0-9] */
#define C_ID0	0020		/* [_a-zA-Z] */
#define C_Q	0040		/* [\r\\\?] */
#define C_DIGIT	0100		/* [0-9] */
#define C_HEX	0200		/* [0-9a-fA-F] */

extern usch spechr[];

#define ISWSNL(x)	(spechr[x] & (C_WSNL))
#define ISWS(x)		((x) == '\t' || (x) == ' ')
#define ISID(x)		(spechr[x] & C_ID)
#define ISID0(x)	(spechr[x] & C_ID0)
#define	ISDIGIT(x)	(spechr[x] & C_DIGIT)
#define	ISCQ(x)		(spechr[x] & C_Q)

/* buffer definition */
#define	BNORMAL	0	/* standard buffer */
#define	BMAC	1	/* store macro definitions */
#define	BINBUF	2	/* read data from input files */
#define	BUTBUF	3	/* write data to stdout */
struct iobuf {
	usch *buf;
	int cptr;	/* current pointer */
	int bsz;	/* bufsize */
	int ro:1, inuse:1, type:4;
};
struct iobuf *getobuf(int);
void putob(struct iobuf *ob, int ch);
void bufree(struct iobuf *iob);
extern struct iobuf pb;

#define	curptr	ib->cptr
#define	maxread	ib->bsz
#define	buffer	ib->buf+PBMAX
#define	bbuf	ib->buf

#if LIBVMF
extern struct vspace ibspc, macspc;
#endif

/*
 * definition for include file info
 */
struct includ {
	struct includ *next;
	const usch *fname;	/* current fn, changed if #line found */
	const usch *orgfn;	/* current fn, not changed */
	int lineno;
	int escln;		/* escaped newlines, to be added */
	int infil;
	struct iobuf *ib;
	int idx;
	void *incs;
	const usch *fn;
#if LIBVMF
	struct vseg *vseg;
#endif
};
#define INCINC 0
#define SYSINC 1

extern struct includ *ifiles;

/*
 * Symbol table entry.  Entries whose names hash to the same slot of
 * the table are chained through next.  The name itself is in the name
 * space (cpp.c), at offset namep.
 */
struct symtab {
	struct symtab *next;
	unsigned short hash;
	mvtyp namep;
	mvtyp valoff;
	const usch *file;
	int line;
	unsigned char type:4,	/* macro type: up to 9, so unsigned */
	      wraps:1;	/* macro wraps in buffer */
	unsigned char narg;	/* # of args (if feasible) */
};

/*
 * Struct used in parse tree evaluation.
 * op is one of:
 *	- number type (NUMBER, UNUMBER)
 *	- zero (0) if divided by zero.
 */
struct nd {
	int op;
	union {
		cpplong val;
		ucpplong uval;
	} n;
};
extern struct nd yynode;

#define nd_val n.val
#define nd_uval n.uval

enum { NUMBER = 257, UNUMBER, LS, RS, EQ, NE, STRING, WSPACE, CMNT, IDENT,
	OROR, ANDAND, DEFINED, LE, GE };

#define	SLO_IGNOREWS	001

struct symtab *lookup(const usch *namep, int enterf);
struct symtab *lookuph(const usch *key, int len, unsigned h, int enterf);

/*
 * The table of names (cpp.c).  HASHC adds one character to a name's
 * 16-bit hash.  HASHIX gives the slot in the table for a hash.
 */
#define	NHASH		1024
#define	HASHC(h, c)	(((h) << 1) + (c))
#define	HASHIX(h)	(((h) ^ ((h) >> 10)) & (NHASH-1))
struct blocker;
struct iobuf *submac(struct symtab *nl, int, struct iobuf *, int);
struct iobuf *kfind(struct symtab *nl);
void ppdir(void);

void define(void);
void include(void);
void include_next(void);
void line(void);

void pushfile(const usch *fname, const usch *fn, int idx, void *incs);
void prtline(int nl);
int yylex(void);
void cunput(int);
int yyparse(void);
void putch(int);
void putstr(const usch *s);
void putnstr(const usch *s, int n);
usch *sheap(const char *fmt, ...);
struct iobuf *bsheap(struct iobuf *, const char *fmt, ...);
struct iobuf *strtobuf(const usch *str, struct iobuf *iob);
struct iobuf *buftobuf(struct iobuf *in, struct iobuf *iob);
void warning(const char *fmt, ...);
void error(const char *fmt, ...);
int qcchar(void);
#define	cinput()	qcchar()
int inc2(void);
void Ccmnt2(struct iobuf *, int);
usch *bufid(int ch, struct iobuf *);
usch *readid(int ch);
struct iobuf *faststr(int bc, struct iobuf *);
int fastnum(int ch, struct iobuf *);
void *xrealloc(void *p, int sz);
void *xmalloc(int sz);
void fastscan(void);
void cntline(void);
struct iobuf *savln(void);

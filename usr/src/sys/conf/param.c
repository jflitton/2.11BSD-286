/*
 * Copyright (c) 1986 Regents of the University of California.
 * All rights reserved.  The Berkeley software License Agreement
 * specifies the terms and conditions for redistribution.
 *
 *	@(#)param.c	2.3 (2.11BSD) 2018/12/19
 */

#include "../h/param.h"
#include "../h/systm.h"
#include "../h/buf.h"
#include "../h/time.h"
#include "../h/resource.h"
#include "../h/user.h"
#include "../h/proc.h"
#include "../h/text.h"
#include "../h/file.h"
#include "../h/dir.h"
#include "../h/inode.h"
#include "../h/fs.h"
#include "../h/mount.h"
#include "../h/callout.h"
#include "../h/map.h"
#include "../h/clist.h"
#include "../h/namei.h"
#include "../machine/seg.h"

/*
 * System parameter formulae.
 *
 * This file is copied into each directory where we compile the kernel.
 * config fills in the values from the machine's configuration file.
 * They set the sizes of this kernel's tables to suit the machine and
 * its load.  Everything declared near here goes in the kernel's one
 * data segment, 64K in all.  Each thing declared far gets a segment of
 * its own.
 */
#define	MAXUSERS %MAXUSERS%

/*
 * The largest number of buffers, each with 1K of data.  The actual
 * number is nbuf, which the kernel works out at startup from the memory
 * it finds (startup, machdep.c).  The buffer data is outside the
 * kernel's data segment.  The headers are inside it, 28 bytes each, and
 * they are what keeps this number from being larger.
 */
#define	NBUF %NBUF%

/*
 * Slots are places in the kernel's data segment that hold a process's
 * user structure and kernel stack while it runs.  Slot 0 is the
 * swapper's.  Processes that share one of the other slots are copied in
 * and out of it as they take turns.  So more slots run faster, and each
 * slot costs UBYTES bytes.
 */
#define	NSLOT %NSLOT%

int	hz = %LINEHZ%;
int	mshz = (1000000L + %LINEHZ% - 1) / %LINEHZ%;
struct	timezone tz = { %TIMEZONE%, %DST% };

#define	NPROC (10 + 7 * MAXUSERS)
int	nproc = NPROC;
#define NTEXT (26 + MAXUSERS)
int	ntext = NTEXT;
#define NINODE ((NPROC + 16 + MAXUSERS) + 22)
int	ninode = NINODE;
#define NFILE ((8 * NINODE / 10) + 20)
int	nfile = NFILE;
/*
 * 80286: a process that waits with a time limit holds a callout until
 * it wakes (tsleep), and sleep(3) and select(2) wait that way.  So
 * there is a callout for every process, and 16 for the drivers and the
 * network, as in 4.3BSD.  With 2.11BSD's 16 + MAXUSERS, 22 here, a few
 * more than a dozen commands sleeping at once ran the system out of
 * callouts, and the system stopped with "timeout table overflow".
 */
#define NCALL (16 + NPROC)
int	ncallout = NCALL;
int	nbuf;			/* set at startup from the memory found: */
int	bufshare = 16;		/* 1/bufshare of it, 1/16 (patchable), */
int	nbufmax = NBUF;		/* and at most this (patchable, only lower) */
int	nslot = NSLOT;

/*
 * The character blocks for the terminal queues.  Each is 32 bytes and
 * holds 30 characters.  They have a segment of their own (CLSPACE,
 * machparam.h), which could hold 2047.  This many is enough for every
 * terminal to fill its queues at once, so typed input is never lost for
 * lack of a block (ttyinput).  Each of the 8 pseudo-terminals needs 90
 * blocks: 2100 characters of output, which is its high water mark plus
 * one piece of a write past it, and twice TTYHOG (255) of typed input.
 * The four screens and two serial lines, whose high water mark is 650,
 * need 44 each.  That makes 984, and the first block is not used
 * (cinit).
 */
#define NCLIST 1024
int	nclist = NCLIST;

#define	NNCH (NINODE * 11 / 10)
int	nchsize = NNCH;

/*
 * These have to be allocated somewhere; allocating
 * them here forces loader errors if this file is omitted
 * (if they've been externed everywhere else; hah!).
 */
struct	proc proc[NPROC], *procNPROC;
struct	text text[NTEXT], *textNTEXT;
struct	inode inode[NINODE], *inodeNINODE;
struct	file file[NFILE], *fileNFILE;
struct	callout callout[NCALL];
struct	mount mount[NMOUNT];
struct	buf buf[NBUF], bfreelist[BQUEUES];
struct	bufhd bufhash[BUFHSZ];
struct	cblock CLSPACE cfree[NCLIST];
struct	namecache namecache[NNCH];
char	uslot[NSLOT][UBYTES];
struct	proc *slotproc[NSLOT];

/*
 * 80286: the maps of free memory and free swap space.  A map needs an
 * entry for each free piece, and one to mark its end.  There can be
 * about as many free pieces as pieces in use, and here a process is
 * more pieces than the PDP-11's three: its user structure, and each of
 * its segments.  2.11BSD's sizes, NPROC and nine tenths of it, ran out
 * when 30 small processes ended together.  A map that is full loses
 * the memory it is given, with a message.
 *
 * m_limit is the last entry, as map.h says.  2.11BSD gives the address
 * past it.  Then the free piece that fills the map puts the end mark
 * after the array, over the map's own start and limit just below, and
 * the next malloc or mfree goes through memory from address 0.
 */
#define CMAPSIZ	(2 * NPROC)		/* size of core allocation map */
#define SMAPSIZ	(2 * NPROC)		/* size of swap allocation map */

struct mapent	_coremap[CMAPSIZ];
struct map	coremap[1] = {
	_coremap,
	&_coremap[CMAPSIZ - 1],
	"coremap",
};

struct mapent	_swapmap[SMAPSIZ];
struct map	swapmap[1] = {
	_swapmap,
	&_swapmap[SMAPSIZ - 1],
	"swapmap",
};

/*
 * These are outside the kernel's data segment: each process's list of
 * segments and its descriptor table, each mount's device and
 * directory names, and each inode's times (EXTERNALITIMES, inode.h) and
 * generation number.
 */
struct pseg __far	pseg[NPROC * NSEG];
struct segdesc __far	ldt[NPROC * NSEG];
struct xmount __far	xmount[NMOUNT];
struct icommon2 __far	xitimes[NINODE];
u_long __far	xigen[NINODE];

#ifdef QUOTA
#include "../h/quota.h"
/*
 * The quota tables are outside the data segment too.  (The PDP-11 maps
 * them in at SEG5.)  QUOini, called at startup, points quota.h's table
 * pointers at them.
 */
struct quota __far	xquota[NQUOTA];		/* the quotas themselves */
struct dquot __far * __far ixdquot[NINODE];	/* 2.11 equiv of i_dquot */
struct dquot __far	xdquot[NDQUOT];		/* the dquots themselves */
struct qhash __far	xqhash[NQHASH];
struct dqhead __far	xdqhash[NDQHASH];

QUOini()
{
	extern struct qhash __far *qhash;
	extern struct dqhead __far *dqhead;

	quota = xquota;
	dquot = xdquot;
	qhash = xqhash;
	dqhead = xdqhash;
	ndquot = NDQUOT;
	nquota = NQUOTA;
	ix_dquot = ixdquot;
	dquotNDQUOT = &dquot[ndquot];
	quotaNQUOTA = &quota[nquota];
}
#endif

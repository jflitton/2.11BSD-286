/*
 * Copyright (c) 1986 Regents of the University of California.
 * All rights reserved.  The Berkeley software License Agreement
 * specifies the terms and conditions for redistribution.
 *
 *	@(#)vm_proc.c	1.2 (2.11BSD GTE) 12/24/92
 */

#include "param.h"
#include "user.h"
#include "proc.h"
#include "text.h"
#include "map.h"
#include "kernel.h"

/*
 * 80286: will a process fit in memory?  2.11BSD has no need to ask: a
 * process may have 300K, less than any machine's memory, and is three
 * pieces.  Here a process may have 2 MB in up to 31 pieces, and a
 * machine may have less memory than that, in three places: below the
 * kernel, after it, and above 1M.  A process that grew larger than
 * the memory, or into pieces that the three places cannot hold, would
 * swap itself out and never come back.  So exec, sbrk, segalloc and
 * segsize refuse a size that would not fit with every other process
 * swapped out.
 *
 * memhole is the free memory as the system starts, in address order:
 * what a process has when every other process is swapped out.  There
 * are three or four pieces.  If there were more than NHOLE, the rest
 * would not be counted.
 */
#define	NHOLE	8
static u_short memhole[NHOLE];

#define	OWNSEG(sp) \
	(((sp)->ps_flag & (PS_USED|PS_TEXT)) == PS_USED && (sp)->ps_size)

/*
 * Note the free memory.  init_main calls this before any process has
 * memory.
 */
memsave()
{
	register struct mapent *mp;
	register int i;

	for (mp = coremap->m_map, i = 0; mp->m_size && i < NHOLE; mp++, i++)
		memhole[i] = mp->m_size;
}

/*
 * Would pieces of these sizes fit in memory, with a user structure and
 * kernel stack, if every other process were swapped out?  sz holds n
 * sizes in clicks, and is used up.  The pieces are placed as swapin
 * places them (swapmem, vm_swap.c): the biggest first, each in the
 * first free piece that holds it, and the user structure last.
 */
memfits(sz, n)
	register u_short *sz;
	int n;
{
	u_short hole[NHOLE];
	register int i, big;

	for (i = 0; i < NHOLE; i++)
		hole[i] = memhole[i];
	for (;;) {
		big = -1;
		for (i = 0; i < n; i++)
			if (sz[i] && (big < 0 || sz[i] > sz[big]))
				big = i;
		if (big < 0)
			break;
		for (i = 0; i < NHOLE && hole[i] < sz[big]; i++)
			;
		if (i == NHOLE)
			return (0);
		hole[i] -= sz[big];
		sz[big] = 0;
	}
	for (i = 0; i < NHOLE; i++)
		if (hole[i] >= USIZE)
			return (1);
	return (0);
}

/*
 * Would the running process fit in memory if the piece in slots seg to
 * seg + n - 1 of its segment table were c clicks long?  A piece is cut
 * into segments of 64K, with what is left over in the last.  The code
 * is counted even if another process has it in memory now.
 */
segfits(seg, n, c)
	int seg, n;
	long c;
{
	register struct pseg __far *sp;
	register int i, k;
	u_short sz[NSEG + 1];

	sp = PSEG(u.u_procp);
	k = 0;
	for (i = 0; i < NSEG; i++, sp++)
		if ((i < seg || i >= seg + n) && OWNSEG(sp))
			sz[k++] = sp->ps_size;
	for (; c > 0 && k < NSEG; c -= btoc(0x10000L))
		sz[k++] = c > btoc(0x10000L) ? btoc(0x10000L) : c;
	if (c > 0)
		return (0);
	if (u.u_tsize)
		sz[k++] = u.u_tsize;
	return (memfits(sz, k));
}

int	expandswap = 0;		/* (patchable) if not 0, a process that
				   needs new memory for a segment first
				   asks the swapper to put it out
				   (swapask).  For testing */

/*
 * Change the size of one of the running process's own segments.  seg is
 * its slot in the process's segment table (machine/seg.h), and newsize
 * is its new size in clicks.  A segment that did not exist has size 0.
 * If the size is shrinking, it's easy -- just release the extra core.
 * If it's growing, the memory that follows it is taken if that is free.
 * Otherwise, if there is core, just allocate it and copy the image.  If
 * there is no core, arrange for the process to be swapped out after
 * adjusting the size requirement -- when it comes in, enough core will
 * be allocated.
 *
 * The caller sets the segment's limit and flags, clears the new memory,
 * and has the segment's descriptor rebuilt.
 */
expand(newsize, seg)
	int newsize, seg;
{
	register struct proc *p;
	register struct pseg __far *sp;
	register int n;
	memaddr a1, a2;

	p = u.u_procp;
	sp = &PSEG(p)[seg];
	n = sp->ps_size;
	sp->ps_size = newsize;
	if (newsize)
		sp->ps_flag = PS_USED;
	p->p_dsize += newsize - n;
	a1 = sp->ps_addr;
	if (n >= newsize) {
		mfree(coremap, n - newsize, a1 + newsize);
		return;
	}
	if (n && mallocat(coremap, newsize - n, a1 + n))
		return;
	if (setjmp(&u.u_ssave)) {
		/*
		 * The process was swapped out and in again: everything has
		 * moved.
		 */
		sureg();
		return;
	}
	/*
	 * 80286: malloc sleeps when it writes a text segment to the swap
	 * device to use its memory (xuncore).  The swapper must leave
	 * this process alone meanwhile.  The segment already has its new
	 * size and still has its old memory, so the swapper would write
	 * and free newsize clicks at a1.  And when the process came back,
	 * a1 would be memory that had gone to someone else.
	 */
	p->p_flag |= SLOCK;
	if (expandswap)
		swapask(p);
	a2 = malloc(coremap, newsize);
	p->p_flag &= ~SLOCK;
	if (a2 == NULL) {
		swapout(p, X_FREECORE, seg, n);
		p->p_flag |= SSWAP;
		swtch();
		/* NOTREACHED */
	}
	sp->ps_addr = a2;
	if (n) {
		copy(a1, a2, n);
		mfree(coremap, n, a1);
	}
}

/*
 * Remove a segment from the running process's table.  Free its memory if
 * it is the process's own.  Just forget it if it is part of the text.
 */
segfree(seg)
	int seg;
{
	register struct pseg __far *sp;

	sp = &PSEG(u.u_procp)[seg];
	if ((sp->ps_flag & PS_USED) && (sp->ps_flag & PS_TEXT) == 0)
		expand(0, seg);
	sp->ps_flag = 0;
	sp->ps_size = 0;
	setldt(u.u_procp, seg);
}

/*
 * Remove every segment from the running process's table, for exec and
 * exit.  A process uses few of its slots.  A slot that is already as
 * segfree would leave it is passed over, and setldts then sets every
 * descriptor.
 */
segfreeall()
{
	register struct proc *p = u.u_procp;
	register struct pseg __far *sp;
	int n;

	sp = PSEG(p);
	for (n = 1; n < NSEG; n++) {
		sp++;
		if (sp->ps_flag || sp->ps_size)
			segfree(n);
	}
	setldts(p);
}

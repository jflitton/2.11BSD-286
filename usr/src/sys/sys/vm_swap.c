/*
 * Copyright (c) 1986 Regents of the University of California.
 * All rights reserved.  The Berkeley software License Agreement
 * specifies the terms and conditions for redistribution.
 *
 *	@(#)vm_swap.c	1.3 (2.11BSD GTE) 3/10/93
 */

#include "param.h"
#include "../machine/seg.h"
#include "user.h"
#include "proc.h"
#include "text.h"
#include "map.h"
#include "buf.h"
#include "systm.h"
#include "vm.h"

/*
 * Is this slot of a process's segment table a segment of the process's
 * own (not shared text), with memory?
 */
#define	OWNSEG(sp) \
	(((sp)->ps_flag & (PS_USED|PS_TEXT)) == PS_USED && (sp)->ps_size)

/*
 * 80286: get memory for each of process p's own segments, ts clicks at
 * *xa for its text if ts is not 0, and USIZE clicks at *ua for its user
 * structure and kernel stack.  Returns 1, or 0 with none of it kept.
 * The pieces are taken biggest first, the text among them, and the user
 * structure last.  malloc takes the first free piece that is big
 * enough, so the small ones then go where the big ones leave room, not
 * into the 64K that a big one needs.  A segment not yet given memory
 * has a ps_addr of 0, which is never memory's.
 */
static
swapmem(p, ts, xa, ua)
	struct proc *p;
	size_t ts;
	memaddr *xa, *ua;
{
	register struct pseg __far *sp, __far *big;
	register int n;

	*xa = NULL;
	for (sp = PSEG(p), n = 0; n < NSEG; n++, sp++)
		if (OWNSEG(sp))
			sp->ps_addr = 0;
	for (;;) {
		big = NULL;
		for (sp = PSEG(p), n = 0; n < NSEG; n++, sp++)
			if (OWNSEG(sp) && !sp->ps_addr &&
			    (!big || sp->ps_size > big->ps_size))
				big = sp;
		if (ts && !*xa && (!big || ts >= big->ps_size)) {
			if ((*xa = malloc(coremap, ts)) == NULL)
				break;
		} else if (!big) {
			if ((*ua = malloc(coremap, USIZE)) == NULL)
				break;
			return (1);
		} else if ((big->ps_addr = malloc(coremap,
		    (size_t)big->ps_size)) == NULL)
			break;
	}
	for (sp = PSEG(p), n = 0; n < NSEG; n++, sp++)
		if (OWNSEG(sp) && sp->ps_addr) {
			mfree(coremap, (size_t)sp->ps_size, sp->ps_addr);
			sp->ps_addr = 0;
		}
	if (*xa)
		mfree(coremap, ts, *xa);
	return (0);
}

/*
 * Swap a process in.
 * Allocate memory for the text, if it is not in memory, for each of the
 * process's own segments, and for its user structure and kernel stack
 * (swapmem).  If not all of it can be had, empty pipes give their
 * memory back (pipefree), for one more try.  The user structure is read
 * last, as in 2.11BSD.  While the process was out, p_addr was where the
 * structure is on the swap device.
 */
swapin(p)
	register struct proc *p;
{
	register struct text *xp;
	register struct pseg __far *sp;
	register int n;
	memaddr x, ua;
	size_t ts;

	xp = p->p_textp;
	ts = 0;
	if (xp) {
		xlock(xp);
		if (!xp->x_caddr && !xp->x_ccount)
			ts = xp->x_size;
	}
	if (!swapmem(p, ts, &x, &ua) &&
	    (!pipefree() || !swapmem(p, ts, &x, &ua))) {
		if (xp)
			xunlock(xp);
		return(0);
	}
	if (xp) {
		if (x) {
			xp->x_caddr = x;
			if ((xp->x_flag & XLOAD) == 0)
				swap(xp->x_daddr, x, xp->x_size, B_READ);
		}
		xp->x_ccount++;
		xunlock(xp);
	}
	for (sp = PSEG(p), n = 0; n < NSEG; n++, sp++) {
		if (OWNSEG(sp)) {
			swap(sp->ps_swap, sp->ps_addr, (size_t)sp->ps_size,
			    B_READ);
			mfree(swapmap, ctod((size_t)sp->ps_size), sp->ps_swap);
		}
		setldt(p, n);
	}
	swap(p->p_addr, ua, USIZE, B_READ);
	mfree(swapmap, ctod(USIZE), p->p_addr);
	p->p_addr = ua;
	if (p->p_stat == SRUN)
		setrq(p);
	p->p_flag |= SLOAD;
	p->p_time = 0;
#ifdef UCB_METER
	cnt.v_swpin++;
#endif
	return(1);
}

/*
 * Swap out process p.
 * During core expansion swaps, gseg is the process's own segment that
 * is being made larger, and osize is its old size.  Only the segment's
 * old contents are written, into swap space for its new size.
 * Otherwise gseg is -1.
 * The freecore flag causes its core to be freed -- it may be
 * off when called to create an image for a child process
 * in newproc.
 *
 * 80286: the user structure and kernel stack go out last, as in
 * 2.11BSD, and p_addr becomes their place on the swap device.  Their
 * memory is freed whatever freecore says: a new process's user
 * structure and kernel stack are its own, not its parent's.  uout brings
 * the copy at p_addr up to date first.
 * A new process that there was no memory for has its user structure in
 * a buffer, and unewout writes it from there (newproc).
 * A process that swaps itself out is still running in its slot.  It is
 * copied out of the slot and back as usual while the write goes on.
 * After the write nothing more is copied out of the slot (ufree), and
 * the process runs on there until it calls swtch.  The process comes
 * back at u_ssave, which the caller saved before calling here, so what
 * the process does to the slot after the write does not matter.
 *
 * SLOCK is set from the start to the end.  So a process's user
 * structure is in memory while either SLOAD or SLOCK is set, and on the
 * swap device when neither is.
 *
 * panic: out of swap space
 */
swapout(p, freecore, gseg, osize)
	register struct proc *p;
	int freecore, gseg;
	u_int osize;
{
	register struct pseg __far *sp;
	register int n;
	u_int size;
	memaddr a;

	p->p_flag |= SLOCK;
	if (p->p_textp)
		xccdec(p->p_textp);
	for (sp = PSEG(p), n = 0; n < NSEG; n++, sp++) {
		if (!OWNSEG(sp))
			continue;
		if ((a = malloc(swapmap, ctod((size_t)sp->ps_size))) == NULL)
			panic("out of swap space");
		size = n == gseg ? osize : sp->ps_size;
		if (size) {
			swap(a, sp->ps_addr, size, B_WRITE);
			if (freecore == X_FREECORE)
				mfree(coremap, size, sp->ps_addr);
		}
		sp->ps_swap = a;
	}
	if (p == u.u_procp)
		u.u_ru.ru_nswap++;
	if ((a = malloc(swapmap, ctod(USIZE))) == NULL)
		panic("out of swap space");
	if (!unewout(p, a)) {
		uout(p);
		swap(a, p->p_addr, USIZE, B_WRITE);
		ufree(p);
		mfree(coremap, USIZE, p->p_addr);
	}
	p->p_addr = a;
	p->p_flag &= ~(SLOAD|SLOCK);
	p->p_time = 0;

#ifdef UCB_METER
	cnt.v_swpout++;
#endif

	if (runout) {
		runout = 0;
		wakeup((caddr_t)&runout);
	}
}

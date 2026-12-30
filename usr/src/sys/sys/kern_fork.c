/*
 * Copyright (c) 1986 Regents of the University of California.
 * All rights reserved.  The Berkeley software License Agreement
 * specifies the terms and conditions for redistribution.
 *
 *	@(#)kern_fork.c	1.6 (2.11BSD) 1999/8/11
 */

#include "param.h"
#include "../machine/reg.h"
#include "../machine/seg.h"

#include "systm.h"
#include "map.h"
#include "user.h"
#include "proc.h"
#include "buf.h"
#include "inode.h"
#include "acct.h"
#include "file.h"
#include "vm.h"
#include "text.h"
#include "kernel.h"
#ifdef QUOTA
#include "quota.h"
#endif

/*
 * fork --
 *	fork system call
 */
fork()
{
	fork1(0);
}

/*
 * vfork --
 *	vfork system call, fast version of fork
 */
vfork()
{
	fork1(1);
}

fork1(isvfork)
{
	register int a;
	register struct proc *p1, *p2;

	a = 0;
	if (u.u_uid != 0) {
		for (p1 = allproc; p1; p1 = p1->p_nxt)
			if (p1->p_uid == u.u_uid)
				a++;
		for (p1 = zombproc; p1; p1 = p1->p_nxt)
			if (p1->p_uid == u.u_uid)
				a++;
	}
	/*
	 * Disallow if
	 *  No processes at all;
	 *  not su and too many procs owned; or
	 *  not su and would take last slot.
	 */
	p2 = freeproc;
	if (p2==NULL)
		tablefull("proc");
	if (p2==NULL || (u.u_uid!=0 && (p2->p_nxt == NULL || a>MAXUPRC))) {
		u.u_error = EAGAIN;
		goto out;
	}
	if ((p2 = newproc(isvfork)) == NULL) {
		u.u_error = EAGAIN;
		goto out;
	}
	u.u_r.r_val1 = p2->p_pid;

out:
	u.u_r.r_val2 = 0;
}

/*
 * The first thing a new process does.  The child does not return from
 * newproc as its parent does.  It starts on a kernel stack of its own,
 * at the machine's entry point for a new process.  That code calls
 * forkchild, then returns to the program with the child's result from
 * fork.
 */
forkchild()
{
	u.u_start = time.tv_sec;
	/* set forked but preserve suid/gid state */
	u.u_acflag = AFORK | (u.u_acflag & ASUGID); 
	bzero(&u.u_ru, sizeof(u.u_ru));
	bzero(&u.u_cru, sizeof(u.u_cru));
}

/*
 * Is this slot of a process's segment table a segment of the process's
 * own (not shared text), with memory?
 */
#define	OWNSEG(sp) \
	(((sp)->ps_flag & (PS_USED|PS_TEXT)) == PS_USED && (sp)->ps_size)

int	forkswap = 0;		/* (patchable) if not 0, every new process
				   is made on the swap device, as when
				   there is no memory for its user
				   structure.  For testing */

/*
 * newproc --
 *	Create a new process -- the internal version of system call fork.
 *	It returns the new process to the old one, or NULL if the
 *	process table filled while it waited for memory or a buffer.
 */
struct proc *
newproc(isvfork)
	int isvfork;
{
	register struct proc *rpp, *rip;
	register int n;
	static int pidchecked = 0;
	struct file *fp;
	int s, swapped;
	memaddr a, a2;
	struct buf *bp;
	register struct pseg __far *sp;
	struct pseg __far *psp, __far *csp;

	/*
	 * 80286: the new process's user structure and kernel stack need
	 * memory of their own: they are not a copy of this process's, as
	 * they are in 2.11BSD.  If there is none, the structure is made
	 * in a buffer (unew), and the process is put on the swap device,
	 * the structure written from the buffer (swapout).  Meanwhile
	 * p_addr is the buffer's data, for anything that reads the
	 * structure.  Another process may take the last place in the
	 * process table while this process waits for the memory or the
	 * buffer: malloc sleeps when it writes a text segment to the swap
	 * device to use its memory (xuncore).
	 *
	 * From here until the new process has its memory, this process
	 * must stay where it is.  Its segments are copied, or written to
	 * the swap device, from the addresses they have now, and both
	 * can sleep.  So the swapper is kept off this process (SLOCK), as
	 * physio keeps it off.  2.11BSD made the new process the running
	 * one while it was written, which left this process in a state
	 * the swapper passes over (SIDL).  Here this process stays the
	 * running one, and its first sleep ends that state.
	 */
	rip = u.u_procp;
	rip->p_flag |= SLOCK;
	bp = NULL;
	if ((forkswap && rip != &proc[0]) ||
	    (a = malloc(coremap, USIZE)) == NULL) {
		bp = geteblk();
		a = bftopaddr(bp);
	}
	if (freeproc == NULL) {
		if (bp != NULL)
			brelse(bp);
		else
			mfree(coremap, USIZE, a);
		rip->p_flag &= ~SLOCK;
		return (NULL);
	}

	/*
	 * First, just locate a slot for a process
	 * and copy the useful info from this process into it.
	 * The panic "cannot happen" because fork has already
	 * checked for the existence of a slot.
	 */
	mpid++;
retry:
	if (mpid >= 30000) {
		mpid = 100;
		pidchecked = 0;
	}
	if (mpid >= pidchecked) {
		int doingzomb = 0;

		pidchecked = 30000;
		/*
		 * Scan the proc table to check whether this pid
		 * is in use.  Remember the lowest pid that's greater
		 * than mpid, so we can avoid checking for a while.
		 */
		rpp = allproc;
again:
		for (; rpp != NULL; rpp = rpp->p_nxt) {
			if (rpp->p_pid == mpid || rpp->p_pgrp == mpid) {
				mpid++;
				if (mpid >= pidchecked)
					goto retry;
			}
			if (rpp->p_pid > mpid && pidchecked > rpp->p_pid)
				pidchecked = rpp->p_pid;
			if (rpp->p_pgrp > mpid && pidchecked > rpp->p_pgrp)
				pidchecked = rpp->p_pgrp;
		}
		if (!doingzomb) {
			doingzomb = 1;
			rpp = zombproc;
			goto again;
		}
	}
	if ((rpp = freeproc) == NULL)
		panic("no procs");

	freeproc = rpp->p_nxt;			/* off freeproc */

	/*
	 * Make a proc table entry for the new process.
	 */
	rip = u.u_procp;
#ifdef QUOTA
	QUOTAMAP();
	u.u_quota->q_cnt++;
	QUOTAUNMAP();
#endif
	rpp->p_stat = SIDL;
	rpp->p_realtimer.it_value = 0;
	rpp->p_flag = SLOAD;
	rpp->p_uid = rip->p_uid;
	rpp->p_pgrp = rip->p_pgrp;
	rpp->p_nice = rip->p_nice;
	rpp->p_textp = rip->p_textp;
	rpp->p_pid = mpid;
	rpp->p_ppid = rip->p_pid;
	rpp->p_pptr = rip;
	rpp->p_time = 0;
	/*
	 * 80286: a new process starts with its parent's count of
	 * processor time, as in 4.4BSD, and not with none.  With none,
	 * each new process had the best priority a program can have.  A
	 * process that kept starting short programs, as a shell does in
	 * a loop, then kept every process that computes from running,
	 * for as long as the loop went on.  exit passes the count back
	 * to the parent.
	 */
	rpp->p_cpu = rip->p_cpu;
	rpp->p_sigmask = rip->p_sigmask;
	rpp->p_sigcatch = rip->p_sigcatch;
	rpp->p_sigignore = rip->p_sigignore;
	/* take along any pending signals like stops? */
#ifdef UCB_METER
	if (isvfork) {
		forkstat.cntvfork++;
		forkstat.sizvfork += rip->p_dsize;
	} else {
		forkstat.cntfork++;
		forkstat.sizfork += rip->p_dsize;
	}
#endif
	rpp->p_wchan = 0;
	rpp->p_slptime = 0;
	{
	struct proc **hash = &pidhash[PIDHASH(rpp->p_pid)];

	rpp->p_hash = *hash;
	*hash = rpp;
	}
	/*
	 * some shuffling here -- in most UNIX kernels, the allproc assign
	 * is done after grabbing the struct off of the freeproc list.  We
	 * wait so that if the clock interrupts us and vmtotal walks allproc
	 * the text pointer isn't garbage.
	 */
	rpp->p_nxt = allproc;			/* onto allproc */
	rpp->p_nxt->p_prev = &rpp->p_nxt;	/*   (allproc is never NULL) */
	rpp->p_prev = &allproc;
	allproc = rpp;

	/*
	 * Increase reference counts on shared objects.
	 */
	for (n = 0; n <= u.u_lastfile; n++) {
		fp = u.u_ofile[n];
		if (fp == NULL)
			continue;
		fp->f_count++;
	}
	if ((rip->p_textp != NULL) && !isvfork) {
		rip->p_textp->x_count++;
		rip->p_textp->x_ccount++;
	}
	u.u_cdir->i_count++;
	if (u.u_rdir)
		u.u_rdir->i_count++;

	/*
	 * The new process's memory.  A vfork child takes the parent's
	 * memory, and the parent goes without until the child is done with
	 * it.  Any other child gets a copy of each of the parent's own
	 * segments.  If there is not enough memory for all of them, the
	 * copies are made on the swap device and the child starts out
	 * swapped out.  So it does if there was none for its user
	 * structure.  A vfork child is then written from the parent's
	 * memory, which is freed, as in 2.11BSD.
	 */
	rpp->p_addr = a;
	psp = PSEG(rip);
	csp = PSEG(rpp);
	bcopy(psp, csp, NSEG * sizeof (struct pseg));
	rpp->p_dsize = rip->p_dsize;
	swapped = bp != NULL;
	if (!isvfork && !swapped) {
		for (sp = csp, n = 0; n < NSEG; n++, sp++) {
			if (!OWNSEG(sp))
				continue;
			a2 = malloc(coremap, (size_t)sp->ps_size);
			if (a2 == NULL)
				break;
			copy(sp->ps_addr, a2, (u_int)sp->ps_size);
			sp->ps_addr = a2;
		}
		if (n < NSEG) {
			while (--n >= 0) {
				--sp;
				if (OWNSEG(sp)) {
					mfree(coremap, (size_t)sp->ps_size,
					    sp->ps_addr);
					sp->ps_addr = psp[n].ps_addr;
				}
			}
			swapped = 1;
		}
	}
	setldts(rpp);

	/*
	 * The child's user structure is a copy of this one.  The child
	 * starts with the registers this process had when it entered the
	 * kernel.
	 */
	unew(rpp, bp != NULL);

	if (swapped) {
		/*
		 * There was not enough core for the new process.  Write its
		 * image to swap from this process's memory.
		 */
		rip->p_stat = SIDL;
		rpp->p_stat = SRUN;
		swapout(rpp, isvfork ? X_FREECORE : X_DONTFREE, X_OLDSIZE,
		    X_OLDSIZE);
		rip->p_stat = SRUN;
	} else {
		s = splhigh();
		rpp->p_stat = SRUN;
		setrq(rpp);
		splx(s);
	}
	rip->p_flag &= ~SLOCK;
	rpp->p_flag |= SSWAP;
	if (isvfork) {
		/*
		 *  Empty the parent's table, since the child now
		 *  has the segments.
		 *  Then wait for the child to finish with them.
		 */
		bzero(psp, NSEG * sizeof (struct pseg));
		rip->p_dsize = 0;
		rip->p_textp = NULL;
		rpp->p_flag |= SVFORK;
		rip->p_flag |= SVFPRNT;
		while (rpp->p_flag & SVFORK)
			sleep((caddr_t)rpp,PSWP+1);
		if ((rpp->p_flag & SLOAD) == 0)
			panic("newproc vfork");
		bcopy(csp, psp, NSEG * sizeof (struct pseg));
		bzero(csp, NSEG * sizeof (struct pseg));
		setldts(rpp);
		u.u_dsize = rip->p_dsize = rpp->p_dsize;
		/*
		 * 80286: the child may have moved the break, by calling
		 * sbrk before exec.  It is where the segment ends.
		 */
		if (u.u_dseg)
			u.u_break = psp[u.u_dseg].ps_limit + 1;
		rpp->p_dsize = 0;
		rip->p_textp = rpp->p_textp;
		rpp->p_textp = NULL;
		rpp->p_flag |= SVFDONE;
		wakeup((caddr_t)rip);
		/* everything may have moved while the child had it */
		sureg();
		rip->p_flag &= ~SVFPRNT;
	}
	return (rpp);
}

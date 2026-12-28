/*
 * Machine-dependent parts of the kernel that are not the trap handler:
 * start-up, memory outside the kernel's data segment, a process's
 * descriptors, slots and the switch between processes, interrupts and
 * their priority, the 287, signal delivery, and stopping.
 */
#include "param.h"
#include "../machine/psl.h"
#include "../machine/reg.h"
#include "../machine/frame.h"
#include "../machine/trap.h"
#include "../machine/boot.h"
#include "signalvar.h"
#include "user.h"
#include "proc.h"
#include "buf.h"
#include "conf.h"
#include "map.h"
#include "text.h"
#include "inode.h"
#include "file.h"
#include "fs.h"
#include "mount.h"
#include "clist.h"
#include "callout.h"
#include "reboot.h"
#include "systm.h"
#include "kernel.h"
#include "namei.h"
#include "vm.h"
#include "ioctl.h"
#include "tty.h"
#include "sysctl.h"
#include "../machine/cpu.h"
#include "lp.h"
#include "npx.h"
#include "psm.h"
#include "rd.h"
#include "sd.h"
#include "wd.h"

struct user *uptr;		/* the running process's user structure */
/*
 * The offset of the program name in a user structure, the structure's
 * size, and the size of a slot.  Nothing in the kernel uses them.  Tools
 * outside the machine do: a profiler reads the running program's name
 * from memory at each sample (tools/kprof.py), and tools/kstack.py reads
 * how much of each kernel stack has been used.
 */
int	ucomm = (int)((struct user *)0)->u_comm;
int	usize = sizeof (struct user);
int	ubytes = UBYTES;
extern char uslot[][UBYTES];	/* param.c */
extern struct proc *slotproc[];	/* the process in each slot */
extern int nslot;
extern short intguard;		/* below the interrupt stack (mch_trap.s) */
extern short intstack[];	/* and its top */

/*
 * The value of the guard word just below each kernel stack: u_stack[0]
 * at the end of the user structure, and the word below the interrupt
 * stack.  A stack that grows too far overwrites its guard word (uswitch
 * checks).  The stacks also start out filled with STKGUARD, so the
 * deepest word that holds another value shows how much of a stack has
 * been used.
 */
#define	STKGUARD	0x5ac3

size_t	physmem;		/* clicks of memory in the machine */
extern memaddr bpaddr;		/* where the buffers' data is */
dev_t	bootdev;		/* what the system was loaded from */
extern dev_t diskroot;		/* conf.c */
extern caddr_t nofault;		/* mch_copy.s */
extern char initflags[];	/* init's argument, "-00000" (mch_start.s) */
extern dev_t consdev;		/* cons.c */
u_int	extlimit = 0;		/* (patchable) if not 0, the most memory
				   above 1M to use, in K.  For testing
				   with less than the machine has */
caddr_t	bootcsr;		/* not used: a PDP-11 device address */
long	kdbase;			/* physical address of the kernel's data */
long	ldtbase;		/* and of every process's descriptor tables */
struct proc *ldtproc;		/* whose table the processor has loaded */
#if NNPX > 0
extern struct proc *npxproc;	/* npx.c */
#endif

/*
 * Machine dependent startup code
 */
startup()
{
	register int i;
	register struct bootseg *bs;
	memaddr first, last, rdinit();
	long end, e;
	register short *w;
	short *top;
	char *cp;

	/*
	 * Fill each slot's kernel stack, and the word below it, with
	 * STKGUARD, and the same for the interrupt stack.  The first slot's
	 * stack is the one this code runs on, so only the part well below
	 * this function's variables is filled.  Every other user structure
	 * is copied from process 0's, which is in the first slot, and so
	 * gets its u_stack[0] from process 0's.  Interrupts are off.
	 */
	for (i = 0; i < nslot; i++) {
		w = ((struct user *)uslot[i])->u_stack;
		top = i ? (short *)(uslot[i] + UBYTES) : (short *)&end - 128;
		while (w < top)
			*w++ = STKGUARD;
	}
	for (w = &intguard; w < intstack; )
		*w++ = STKGUARD;
	/*
	 * The options typed at /boot's prompt.  init gets them in decimal,
	 * as its argument.
	 */
	if (bootinfo.bi_howtochk == (u_short)~bootinfo.bi_howto)
		boothowto = bootinfo.bi_howto;
	for (cp = initflags + 6, i = boothowto; i; i /= 10)
		*--cp = i % 10 + '0';
	cninit();
	printf("\n%s\n", version);
	/*
	 * The root is the RAM disk the boot program loaded, if any.
	 * Otherwise the root is the disk the boot program says it loaded
	 * the kernel from.  If the boot program does not say, the root is
	 * diskroot.
	 */
#if NRD > 0
	if (bootinfo.bi_rdsize)
		bootdev = makedev(0, 0);
	else
#endif
	if (bootinfo.bi_root)
		bootdev = bootinfo.bi_root;
	else
		bootdev = diskroot;
	/* (not a null pointer: converted to far, it is still null) */
	kdbase = fartophys(&kdbase) - (u_int)&kdbase;
	ldtbase = fartophys(ldt);

	/*
	 * Memory: the space below the kernel from 4K up, what is left
	 * below 640K after the kernel, and all memory from 1M to 16M
	 * (mch_start.s).  The boot program loaded the kernel from 64K
	 * up.  The first 4K is left alone: the BIOS keeps its data
	 * there, and click 0 could not be in the map anyway.
	 */
	end = 0;
	for (bs = bootinfo.bi_seg, i = 0; i < bootinfo.bi_nseg; i++, bs++) {
		e = ((long)bs->bs_para << 4) + bs->bs_limit + 1;
		if (e > end)
			end = e;
	}
	if (extlimit && extmem > extlimit)
		extmem = extlimit;
	first = btoc(end);
	last = (memaddr)basemem * 2;
	mfree(coremap, bootinfo.bi_seg[0].bs_para / 32 - 8, 8);
	mfree(coremap, last - first, first);
	if (extmem) {
#if NRD > 0
		first = rdinit((memaddr)2048);
#else
		first = 2048;
#endif
		mfree(coremap, 2048 + (memaddr)extmem * 2 - first, first);
	}
	/* the amount of memory, not where it ends: none is at 640K to 1M */
	physmem = last + (memaddr)extmem * 2;
	maxmem = MAXMEM;

	procNPROC = proc + nproc;
	textNTEXT = text + ntext;
	inodeNINODE = inode + ninode;
	fileNFILE = file + nfile;

	/*
	 * The buffers: a sixteenth of the memory (bufshare), rounded to
	 * the nearest buffer.  No fewer than NBUFMIN, which is what a
	 * machine with 1 MB gets.  No more than nbufmax, which is the
	 * number of headers unless it has been patched lower.  So there
	 * are 128 buffers with 2 MB, and 256 with 4 MB or more.
	 */
	nbuf = (physmem + bufshare * btoc(1024) / 2) /
	    (bufshare * btoc(1024));
	if (nbuf < NBUFMIN)
		nbuf = NBUFMIN;
	if (nbuf > nbufmax)
		nbuf = nbufmax;

	/*
	 * The buffers' data.  binit gives each 64K of the data a segment.
	 */
	if ((bpaddr = malloc(coremap, btoc((long)nbuf * MAXBSIZE))) == 0)
		panic("buffers");

#ifdef QUOTA
	/*
	 * The quotas' tables, which are far data (param.c).
	 */
	QUOini();
#endif

	/*
	 * The first slot is the swapper's, and the swapper is running in
	 * it.
	 */
	slotproc[0] = &proc[0];

	loginit();
	cnattach();
#if NLP > 0
	lpattach();		/* after loginit, so its message is kept */
#endif
#if NPSM > 0
	psmattach();
#endif
#if NNPX > 0
	npxattach();
#else
	fpemulate();		/* no 287 driver: every 287 instruction traps */
#endif

	/*
	 * Initialize callouts
	 */
	callfree = callout;
	for (i = 1; i < ncallout; i++)
		callout[i-1].c_next = &callout[i];
}

/*
 * The physical address of something the kernel has a far pointer to.
 */
long
fartophys(p)
	void __far *p;
{
	register struct segdesc *dp;

	dp = &gdt[USEL((uaddr_t)p) >> 3];
	return (((long)dp->sd_basehi << 16 | dp->sd_base) + UOFF((uaddr_t)p));
}

/*
 * Give a piece of memory a permanent kernel segment.  limit is its size
 * minus one.  Returns the selector.
 */
u_int
gdtalloc(paddr, limit)
	long paddr;
	u_int limit;
{
	static int next = GDT_DYN;
	register struct segdesc *dp;

	if (next >= NGDT)
		panic("gdtalloc");
	dp = &gdt[next];
	dp->sd_limit = limit;
	dp->sd_base = paddr;
	dp->sd_basehi = paddr >> 16;
	dp->sd_access = SD_DATA;
	return (SEL(next++));
}

/*
 * Move count bytes between the place uio describes and the memory at
 * click addr, from off bytes into it.  A pipe keeps its data there
 * (sys_pipe.c).  The memory is reached through one descriptor, which
 * is pointed at the memory for each move.  Only system calls use the
 * descriptor, and a move cannot sleep, so no other move can come
 * between.
 */
pipemove(addr, off, count, uio)
	memaddr addr;
	u_int off, count;
	struct uio *uio;
{
	static u_int sel;
	register struct segdesc *dp;
	long base;

	if (count == 0)
		return (0);
	if (sel == 0)
		sel = gdtalloc(0L, 0);
	base = ctob((long)addr) + off;
	dp = &gdt[sel >> 3];
	dp->sd_limit = count - 1;
	dp->sd_base = base;
	dp->sd_basehi = base >> 16;
	return (uiomove((void __far *)UADDR(sel, 0), count, uio));
}

/*
 * pcopy for an interrupt handler.  The code that was interrupted may be
 * in pcopy, pclear or copy itself, with the two descriptors those
 * routines share pointing at the memory they work on.  So the
 * descriptors are put back as they were.  The interrupted code's segment
 * registers are loaded from the descriptors again when the interrupt
 * returns.
 */
void
ipcopy(from, to, count)
	long from, to;
	u_int count;
{
	struct segdesc was[2];

	bcopy((caddr_t)&gdt[GDT_TMP1], (caddr_t)was, sizeof (was));
	pcopy(from, to, count);
	bcopy((caddr_t)was, (caddr_t)&gdt[GDT_TMP1], sizeof (was));
}

/*
 * Copy count clicks of memory from one place to another, and clear
 * count clicks.  The places are click numbers, and must not overlap.
 */
copy(from, to, count)
	memaddr from, to;
	register u_int count;
{
	register u_int n;

	while (count) {
		n = count > 64 ? 64 : count;
		pcopy(ctob((long)from), ctob((long)to), n * NBPG);
		from += n;
		to += n;
		count -= n;
	}
}

clear(addr, count)
	memaddr addr;
	register u_int count;
{
	register u_int n;

	while (count) {
		n = count > 64 ? 64 : count;
		pclear(ctob((long)addr), n * NBPG);
		addr += n;
		count -= n;
	}
}

/*
 * A process's descriptors.  Its segments are listed in its part of pseg.
 * setldt updates the descriptor for one of them to match the list.
 * setldts does that for all of a process's segments, and sureg for all of
 * the running process's.  These three are called whenever a segment has
 * been created, moved, resized or removed.  That is also when the
 * processor's cached copy of a descriptor goes out of date.  The cached
 * copy is replaced when the segment register is next loaded, and every
 * return to the process loads all four segment registers.
 */
setldt(p, n)
	register struct proc *p;
	int n;
{
	register struct pseg __far *sp;
	register struct segdesc __far *dp;
	long base;

	/*
	 * Work out the slot's index in both tables once.  The system's
	 * own compiler, like upstream's, does not see that PSEG and PLDT
	 * divide by the same value.  And setldt is called for every slot
	 * of a process that forks or execs.
	 */
	n += (p - proc) * NSEG;
	sp = &pseg[n];
	dp = &ldt[n];
	if ((sp->ps_flag & PS_USED) == 0) {
		dp->sd_access = 0;
		return;
	}
	if (sp->ps_flag & PS_TEXT) {
		base = ctob((long)(p->p_textp->x_caddr + sp->ps_addr));
		dp->sd_access = sp->ps_flag & PS_WTEXT ? SD_UDATA : SD_UCODE;
	} else {
		base = ctob((long)sp->ps_addr);
		dp->sd_access = sp->ps_flag & PS_CODE ? SD_UCODE : SD_UDATA;
	}
	dp->sd_limit = sp->ps_limit;
	dp->sd_base = base;
	dp->sd_basehi = base >> 16;
	dp->sd_zero = 0;
}

/*
 * A process uses few of its NSEG slots: two for a small-model program.
 * fork, exec and exit each go through all of them.  So setldts walks
 * the two tables itself.  An unused slot gets what setldt would give it,
 * without the call.
 */
setldts(p)
	register struct proc *p;
{
	register struct pseg __far *sp;
	register struct segdesc __far *dp;
	int n;

	n = (p - proc) * NSEG;
	sp = &pseg[n];
	dp = &ldt[n];
	for (n = 0; n < NSEG; n++, sp++, dp++)
		if (sp->ps_flag & PS_USED)
			setldt(p, n);
		else
			dp->sd_access = 0;
}

sureg()
{
	setldts(u.u_procp);
}

/*
 * Slots.  While a process runs, its user structure and kernel stack are
 * in the kernel's data segment, in the slot the process was given when
 * it was created (uslot, in param.c).  The kernel stack holds pointers
 * into itself and into the user structure, so a process can only ever
 * run in its own slot.  Several processes may share a slot.  Then the
 * process that was in the slot is copied out, and the one whose turn it
 * is is copied in from p_addr.  Processes in different slots switch
 * without any copying, and the swapper has the first slot to itself.
 *
 * longjmp calls uswitch to make process p the running one.  The caller
 * is about to continue from the label that is off bytes into p's user
 * structure.  That label says how much of p's stack is in use.  Either p
 * or the calling process is the swapper, because swtch always goes
 * through the swapper.  That is what makes it safe to overwrite a slot
 * here.  If the slot is to be overwritten, it is not the swapper's, so
 * the stack this code runs on is not in it.
 *
 * swtch comes here at the level sleep raised, splhigh.  Copying two
 * pieces of up to 3.5K each takes a millisecond or more.  That is longer
 * than a character takes to arrive at a serial port at 9600 baud, and the
 * port holds only one character.  So the terminal and clock interrupts
 * are let in meanwhile.  Their handlers run on a stack of their own, and
 * touch neither the slot nor the memory at p_addr.
 *
 * Every switch from one process to another comes here, so this is also
 * where the kernel stacks are checked.  Each stack has the word just
 * below it set to STKGUARD: the last word of the user structure, and the
 * word below the interrupt stack.  If the running process's stack or the
 * interrupt stack has grown too far, the guard word has changed, and
 * the system panics.  This check finds an overflow only after the
 * overflow has happened, and only if something was written to the guard
 * word.  A function whose local variables lie across the guard word may
 * write past it without touching it.
 */
uswitch(p, off)
	register struct proc *p;
	u_int off;
{
	register struct user *nu;
	int s, x;
	long base;

	if (u.u_stack[0] != STKGUARD)
		panic("kernel stack overflow");
	if (intguard != STKGUARD)
		panic("interrupt stack overflow");
	if (p == u.u_procp)
		return;
	s = p->p_slot;
	nu = (struct user *)uslot[s];
	if (slotproc[s] != p) {
		x = _splimp();
		if (slotproc[s])
			usave(slotproc[s]);
		uload(p, off);
		slotproc[s] = p;
		splx(x);
	}
	s = intsoff();
	uptr = nu;
	ktss.ts_sp0 = (u_int)nu + UBYTES;
	if (p != &proc[0]) {
		if (p != ldtproc) {
			base = ldtbase + (long)(p - proc) *
			    (NSEG * sizeof (struct segdesc));
			gdt[GDT_LDT].sd_limit =
			    NSEG * sizeof (struct segdesc) - 1;
			gdt[GDT_LDT].sd_base = base;
			gdt[GDT_LDT].sd_basehi = base >> 16;
			gdt[GDT_LDT].sd_access = SD_LDT;
			lgdtldt();
			ldtproc = p;
		}
#if NNPX > 0
		if (p == npxproc)
			fpclts();
		else
#endif
			fpts();
	}
	intson(s);
}

/*
 * Return the offset in a slot where the used part of the stack begins,
 * for a process that will continue from the given label.
 */
static u_int
ustack(su, lp)
	register struct user *su;
	label_t *lp;
{
	register u_int sp;

	sp = lp->val[3];
	if (sp < (u_int)su + sizeof (struct user) || sp > (u_int)su + UBYTES)
		panic("ustack");
	return ((sp - (u_int)su) & ~1);
}

/*
 * Copy process q out of its slot.  q left by way of swtch, so q will
 * continue from u_rsave or from somewhere higher on the stack.
 */
usave(q)
	register struct proc *q;
{
	register struct user *su;
	register u_int off;
	long kb, base;

	su = (struct user *)uslot[q->p_slot];
#if NNPX > 0
	if (q == npxproc)
		npxsave(q);
#endif
	kb = kdbase + (u_int)su;
	base = ctob((long)q->p_addr);
	off = ustack(su, &su->u_rsave);
	pcopy(kb, base, sizeof (struct user));
	pcopy(kb + off, base + off, UBYTES - off);
}

/*
 * Copy process p into its slot, to continue from the label off bytes
 * into its user structure.
 */
uload(p, off)
	register struct proc *p;
	u_int off;
{
	register struct user *su;
	long kb, base;

	su = (struct user *)uslot[p->p_slot];
	kb = kdbase + (u_int)su;
	base = ctob((long)p->p_addr);
	pcopy(base, kb, sizeof (struct user));
	off = ustack(su, (label_t *)((caddr_t)su + off));
	pcopy(base + off, kb + off, UBYTES - off);
}

/*
 * Put the frame that the running process entered the kernel with just
 * below the physical address top.  That frame is all there is on the
 * kernel stack of a process that the running process creates.
 */
static
uframe(top)
	long top;
{
	top -= sizeof (struct trapframe);
	if (u.u_procp == &proc[0])
		pclear(top, sizeof (struct trapframe));
	else
		pcopy(kdbase + (u_int)u.u_ar0, top, sizeof (struct trapframe));
}

/*
 * Set up a new process, created by the running one.  Give it the slot
 * with the fewest processes.  At its p_addr, put a copy of the running
 * process's user structure, changed to be the new process's.  With it
 * goes a kernel stack that holds only the frame the running process
 * entered the kernel with.  Nothing more of the parent's stack can be
 * copied, because it is full of pointers into the parent's slot.  The
 * new process starts at forkret (mch_swtch.s) with that frame, as if it
 * had called setjmp(&u.u_ssave) there.
 *
 * If inbuf is not 0, there was no memory for the user structure and
 * kernel stack, and p_addr is the data of a buffer (newproc).  The
 * buffer has room for the user structure only.  The frame is written to
 * the swap device with the user structure later (unewout).
 */
unew(rpp, inbuf)
	register struct proc *rpp;
	int inbuf;
{
	extern int forkret();
	register struct proc *p;
	register int i;
	int best, n[32];
	struct user *cu;
	struct proc *sproc;
	int *sar0, *sap;
	label_t ssave;
	long base, entry;

	for (i = 0; i < nslot; i++)
		n[i] = 0;
	for (p = allproc; p; p = p->p_nxt)
		if (p != rpp)
			n[p->p_slot]++;
	best = 1;
	for (i = 2; i < nslot; i++)
		if (n[i] < n[best])
			best = i;
	rpp->p_slot = best;
	cu = (struct user *)uslot[best];

	fpsync();
	sproc = u.u_procp;
	sar0 = u.u_ar0;
	sap = u.u_ap;
	ssave = u.u_ssave;
	entry = (long)(int (__far *)())forkret;
	u.u_procp = rpp;
	u.u_ar0 = (int *)((caddr_t)cu + UBYTES - sizeof (struct trapframe));
	u.u_ap = cu->u_arg;
	u.u_ssave.val[0] = u.u_ssave.val[1] = u.u_ssave.val[2] = 0;
	u.u_ssave.val[3] = (int)u.u_ar0;
	u.u_ssave.val[4] = (u_int)entry;
	u.u_ssave.val[5] = (u_int)(entry >> 16);
	base = ctob((long)rpp->p_addr);
	if (inbuf) {
		if (sizeof (struct user) > MAXBSIZE)
			panic("unew");
		pclear(base, MAXBSIZE);
	}
	pcopy(kdbase + (u_int)uptr, base, sizeof (struct user));
	u.u_procp = sproc;
	u.u_ar0 = sar0;
	u.u_ap = sap;
	u.u_ssave = ssave;
	if (!inbuf)
		uframe(base + UBYTES);
}

/*
 * Process p is being swapped out, and a is the place on the swap device
 * for its user structure and kernel stack (swapout).  If p is a new
 * process whose user structure is in a buffer (unew), write the user
 * structure and kernel stack from buffers, give the buffer back, and
 * return 1: the running process is p's parent, in newproc.  Otherwise
 * return 0.
 *
 * The first clicks written hold the structure, and the last ones the
 * frame, from a second buffer.  Those between are not written: they are
 * the part of the stack that is not in use, which nothing reads, on the
 * swap device or in the memory they are read back to.  The structure
 * goes last, so that it is in its buffer until p_addr is changed.
 */
unewout(p, a)
	register struct proc *p;
	memaddr a;
{
	register struct buf *tp;
	long top;

	if (p->p_addr < bpaddr ||
	    p->p_addr >= bpaddr + btoc((long)nbuf * MAXBSIZE))
		return (0);
	tp = geteblk();
	top = bfpaddr(tp);
	pclear(top, MAXBSIZE);
	uframe(top + MAXBSIZE);
	swap(a + USIZE - btoc(MAXBSIZE), bftopaddr(tp), btoc(MAXBSIZE),
	    B_WRITE);
	brelse(tp);
	swap(a, p->p_addr, btoc(MAXBSIZE), B_WRITE);
	brelse(&buf[(p->p_addr - bpaddr) / btoc(MAXBSIZE)]);
	return (1);
}

/*
 * Process 1 has no program to copy.  It gets icode, the few
 * instructions in mch_start.s that execute /etc/init.  It has one code
 * segment, which also holds icode's strings, and one click of data to
 * hold the stack.
 */
icodestart(tf)
	register struct trapframe *tf;
{
	register struct proc *p = u.u_procp;
	register struct pseg __far *sp;

	sp = &PSEG(p)[1];
	expand(1, 1);
	sp->ps_limit = szicode - 1;
	setldt(p, 1);
	clear(sp->ps_addr, 1);
	(void) copyout((caddr_t)icode, UADDR(LSEL(1), 0), szicode);
	sp->ps_flag |= PS_CODE;
	setldt(p, 1);
	sp++;
	expand(1, 2);
	sp->ps_limit = NBPG - 1;
	setldt(p, 2);
	clear(sp->ps_addr, 1);
	u.u_model = A_SMALL;
	u.u_dseg = 2;
	u.u_break = NBPG;
	bzero((caddr_t)tf, sizeof (*tf));
	tf->tf_cs = LSEL(1);
	tf->tf_ds = tf->tf_es = tf->tf_ss = LSEL(2);
	tf->tf_sp = NBPG;
	tf->tf_flags = PSL_USERSET;
}

/*
 * Copy count bytes from off bytes into the user structure of a process,
 * which need not be the running one, to somewhere in the kernel's data.
 * The process must not be swapped out: then p_addr is a place on the
 * swap device (fill_from_u, kern_sysctl.c).
 */
ucopy(p, off, to, count)
	register struct proc *p;
	u_int off, count;
	caddr_t to;
{
	if (slotproc[p->p_slot] == p)
		bcopy((caddr_t)uslot[p->p_slot] + off, to, count);
	else
		pcopy(ctob((long)p->p_addr) + off, kdbase + (u_int)to, count);
}

/*
 * Process p is being swapped out, and its user structure and kernel stack
 * are about to be written to the swap device from p_addr (swapout).  The
 * copy there is out of date if p is in its slot, so copy p out of the
 * slot.  usave copies the stack from where u_rsave was saved.  For the
 * running process, u_rsave is saved by the setjmp below.  The process
 * never continues from that setjmp: swtch saves u_rsave again before
 * anything goes back to it.
 */
uout(p)
	register struct proc *p;
{
	if (slotproc[p->p_slot] != p)
		return;
	if (p == u.u_procp)
		(void) setjmp(&u.u_rsave);
	usave(p);
}

/*
 * A process is finished, or its user structure has been written to the
 * swap device and p_addr is no longer memory.  Nothing of the process
 * is to be copied out of its slot or out of the 287.
 */
ufree(p)
	register struct proc *p;
{
	if (slotproc[p->p_slot] == p)
		slotproc[p->p_slot] = NULL;
#if NNPX > 0
	npxexit(p);
#endif
	if (p == ldtproc)
		ldtproc = NULL;
}

/*
 * Put the running process's 287 registers in its user structure, for a
 * core dump, ptrace or fork.  The emulator keeps them there already.
 */
fpsync()
{
#if NNPX > 0
	if (npxproc == u.u_procp)
		npxsave(npxproc);
#endif
}

/*
 * Forget the running process's 287 registers: it is starting a new
 * program.
 */
fpdrop()
{
#if NNPX > 0
	npxexit(u.u_procp);
#endif
	u.u_fpsaved = 0;
}

/*
 * Interrupts.  Each of the 16 request lines has a priority level and a
 * handler, given to setirq.  cpl is the kernel's current level.  A
 * request whose level is above cpl is serviced at once, at its own
 * level.  Any other request is noted in ipending and its line is
 * masked, until splx or spl0 lowers cpl far enough and calls spllower.
 * The clock's and the network's deferred work is requested in spending
 * and done the same way.
 */
int	cpl;
u_int	ipending;		/* deferred requests, one bit per line */
int	intrcpl;		/* the level the last interrupt arrived at,
				   which the clock needs (clock.c) */
u_int	spending;		/* software interrupts requested */
#define	SP_CLOCK	1
#define	SP_NET		2		/* setsoftnet (mch_net.s) */
#ifdef INET
int	netintr();			/* in the network: KScall it */
#endif
static u_int imask = 0xFFFB;	/* masked; line 2 is the second controller */
static char irqlevel[16];
static int (*irqhand[16])();
static int irqarg[16];
static u_int softpc;		/* what the clock interrupted, */
static int softps;		/*   for softclock */

#define	PIC1		0x20
#define	PIC2		0xA0
#define	PIC_EOI		0x20

static
setmask(irq)
	int irq;
{
	if (irq < 8)
		outb(PIC1 + 1, imask);
	else
		outb(PIC2 + 1, imask >> 8);
}

/*
 * The I/O ports that drivers have found cards at, so that one driver's
 * probe leaves another's card alone, as NetBSD's ISA drivers map ports
 * from one table.  The network's drivers reach these with SKcall
 * (net_mac.h).
 */
static struct ioport {
	int	ip_port, ip_n;
} ioports[8];

int
portbusy(int port, int n)
{
	register struct ioport *ip;

	for (ip = ioports; ip < &ioports[8] && ip->ip_n; ip++)
		if (port < ip->ip_port + ip->ip_n && ip->ip_port < port + n)
			return (1);
	return (0);
}

void
portclaim(int port, int n)
{
	register struct ioport *ip;

	for (ip = ioports; ip < &ioports[8]; ip++)
		if (ip->ip_n == 0) {
			ip->ip_port = port;
			ip->ip_n = n;
			return;
		}
}

/*
 * Return register reg of the card in a Micro Channel slot, numbered from
 * 0, or -1 if the machine's bus is not Micro Channel.  A card has these
 * registers in place of jumpers.  0 and 1 hold the card's ID, and both
 * read 0xFF in an empty slot.  Bit 0 of register 2 is set if the card is
 * switched on.  The rest of 2 to 5 is what the machine's setup program
 * chose for the card, and the card's driver knows what each bit means.
 *
 * Port 0x96 puts one slot's card in setup mode, where its registers are
 * at 0x100.  Port 0x94 does the same for the system board, which must not
 * be in setup mode at the same time (Linux's mca.c).  The network's
 * drivers reach this with SKcall (net_mac.h).
 */
#define	MCA_BOARD	0x94
#define	MCA_SLOT	0x96
#define	MCA_POS		0x100

int
mcapos(int slot, int reg)
{
	extern u_short mcabus;
	register int s, v;

	if (!mcabus)
		return (-1);
	s = intsoff();
	outb(MCA_BOARD, 0xFF);
	outb(MCA_SLOT, 8 | slot);
	v = inb(MCA_POS + reg);
	outb(MCA_SLOT, 0);
	intson(s);
	return (v);
}

/*
 * Find the disks, before the network's drivers look for their cards
 * (main).  An installed system has already found the disk its root is
 * on.
 */
void
devattach()
{
#if NSD > 0
	sdattach();
#endif
#if NWD > 0
	wdattach();
#endif
}

/*
 * Arrange for handler(arg, frame) to be called at the given level when
 * the line requests an interrupt.  frame is 0 if the call was deferred.
 * A handler in the network is marked with SUPERFUN, and is called with
 * KScall and only its arg (callirq).  Returns -1 if the line already
 * has a handler.
 */
setirq(irq, level, handler, arg)
	int irq, level, arg;
	int (*handler)();
{
	register int s;

	if (irqhand[irq])
		return (-1);
	s = intsoff();
	irqlevel[irq] = level;
	irqhand[irq] = handler;
	irqarg[irq] = arg;
	imask &= ~(1 << irq);
	setmask(irq);
	intson(s);
	return (0);
}

static
callirq(irq, tf)
	int irq;
	struct trapframe *tf;
{
	register int (*f)() = irqhand[irq];

#ifdef INET
	if (ISSUPERFUN(f)) {
		KScall(KERNELFUN(f), sizeof(int), irqarg[irq]);
		return;
	}
#endif
	(*f)(irqarg[irq], tf);
}

/*
 * Called by mch_trap.s with interrupts off, and returns with them off.
 * They are on while the handler runs.
 */
intr(tf)
	register struct trapframe *tf;
{
	register int irq = tf->tf_vec - T_IRQ0;
	register u_int bit = 1 << irq;
	int s;
	caddr_t nf;

	imask |= bit;
	setmask(irq);
	if (irq >= 8)
		outb(PIC2, PIC_EOI);
	outb(PIC1, PIC_EOI);
	if (irqhand[irq] == 0)
		return;			/* and its line stays masked */
#ifdef UCB_METER
	cnt.v_intr++;
#endif
	if (irqlevel[irq] <= cpl) {
		ipending |= bit;
		return;
	}
	s = cpl;
	intrcpl = s;
	cpl = irqlevel[irq];
	/*
	 * The code interrupted may be a copy routine that has set
	 * nofault (mch_copy.s).  The handler must not see nofault set: a
	 * fault in the handler is not that routine's.  And the routine
	 * must find nofault set again when it resumes: bcopy and pcopy,
	 * which a handler may call, clear nofault as they return.
	 */
	nf = nofault;
	nofault = 0;
	enable();
	callirq(irq, tf);
	disable();
	imask &= ~bit;
	setmask(irq);
	cpl = s;
	if (ipending | spending)
		spllower();
	nofault = nf;
}

/*
 * cpl has dropped.  Run the deferred work that the new level allows.
 * Called with interrupts off, and returns with them off.
 */
spllower()
{
	register int irq;
	register u_int bit;
	int s;

again:
	if (ipending)
		for (irq = 0, bit = 1; irq < 16; irq++, bit <<= 1)
			if ((ipending & bit) && irqlevel[irq] > cpl) {
				ipending &= ~bit;
				s = cpl;
				cpl = irqlevel[irq];
				enable();
				callirq(irq, (struct trapframe *)0);
				disable();
				imask &= ~bit;
				setmask(irq);
				cpl = s;
				goto again;
			}
#ifdef INET
	if ((spending & SP_NET) && cpl < IPL_NET) {
		spending &= ~SP_NET;
#ifdef UCB_METER
		cnt.v_soft++;
#endif
		s = cpl;
		cpl = IPL_NET;
		enable();
		KScall(netintr, 0);
		disable();
		cpl = s;
		goto again;
	}
#endif
	if ((spending & SP_CLOCK) && cpl < IPL_SOFTCLOCK) {
		spending &= ~SP_CLOCK;
#ifdef UCB_METER
		cnt.v_soft++;
#endif
		s = cpl;
		cpl = IPL_SOFTCLOCK;
		enable();
		softclock(softpc, softps);
		disable();
		cpl = s;
		goto again;
	}
}

/*
 * hardclock asks for softclock to be called once the level allows.
 */
setsoftclock(pc, ps)
	u_int pc;
	int ps;
{
	softpc = pc;
	softps = ps;
	spending |= SP_CLOCK;
}

/*
 * Send an interrupt to process.
 *
 * The process continues in the trampoline code it named in
 * u.u_pcb.pcb_sigc (its library's, for its memory model).  The address of
 * its handler is in DX:AX.  On its stack are the signal number, the code,
 * the far address of a signal context, and the context itself.  The
 * trampoline calls the handler and then calls sigreturn with the context,
 * which restores the registers as they are here.
 */
struct sigframe {
	int	sf_signum;
	int	sf_code;
	struct	sigcontext __far *sf_scp;
	struct	sigcontext sf_sc;
};

sendsig(p, sig, mask)
	int (*p)(), sig;
	long mask;
{
	struct sigframe sf;
	register struct sigcontext *scp = &sf.sf_sc;
	register struct trapframe *tf = (struct trapframe *)u.u_ar0;
	int oonstack;
	uaddr_t n;

	/*
	 * The trampoline is whatever far address the process gave
	 * sigaction, and the return to the process loads it into CS.  It
	 * must be in a code segment of the process's own.  A selector of
	 * the kernel's code there would make that return one within ring
	 * 0, to an offset the process chose.
	 */
	if (!selok(USEL((uaddr_t)u.u_pcb.pcb_sigc), 1)) {
		fatalsig(SIGILL);
		return;
	}
	oonstack = u.u_sigstk.ss_flags & SA_ONSTACK;
	/*
	 * Allocate space for the signal frame.
	 */
	if ((u.u_psflags & SAS_ALTSTACK) &&
	    !(u.u_sigstk.ss_flags & SA_ONSTACK) &&
	    (u.u_sigonstack & sigmask(sig))) {
		n = u.u_sigstk.ss_base + u.u_sigstk.ss_size - sizeof (sf);
		u.u_sigstk.ss_flags |= SA_ONSTACK;
	} else if (tf->tf_sp < sizeof (sf)) {
		/*
		 * The frame would wrap past offset 0 to the top of the
		 * segment, which is the program's heap when the stack is at
		 * the bottom of its data segment (sys/kern_exec.c).
		 */
		fatalsig(SIGILL);
		return;
	} else
		n = UADDR(tf->tf_ss, tf->tf_sp - sizeof (sf));
	/*
	 * Build the argument list for the signal handler.
	 */
	sf.sf_signum = sig;
	if (sig == SIGILL || sig == SIGFPE) {
		sf.sf_code = u.u_code;
		u.u_code = 0;
	} else
		sf.sf_code = 0;
	sf.sf_scp = (struct sigcontext __far *)
	    (n + ((caddr_t)scp - (caddr_t)&sf));
	/*
	 * Build the signal context to be used by sigreturn.
	 */
	scp->sc_onstack = oonstack;
	scp->sc_mask = mask;
	scp->sc_ax = tf->tf_ax;
	scp->sc_bx = tf->tf_bx;
	scp->sc_cx = tf->tf_cx;
	scp->sc_dx = tf->tf_dx;
	scp->sc_si = tf->tf_si;
	scp->sc_di = tf->tf_di;
	scp->sc_bp = tf->tf_bp;
	scp->sc_ds = tf->tf_ds;
	scp->sc_es = tf->tf_es;
	scp->sc_ip = tf->tf_ip;
	scp->sc_cs = tf->tf_cs;
	scp->sc_flags = tf->tf_flags;
	scp->sc_sp = tf->tf_sp;
	scp->sc_ss = tf->tf_ss;
	if (copyout((caddr_t)&sf, n, sizeof (sf))) {
		/*
		 * Process has trashed its stack; give it an illegal
		 * instruction violation to halt it in its tracks.
		 */
		fatalsig(SIGILL);
		return;
	}
	tf->tf_ax = UOFF((uaddr_t)p);
	tf->tf_dx = USEL((uaddr_t)p);
	tf->tf_ss = USEL(n);
	tf->tf_sp = UOFF(n);
	tf->tf_cs = USEL((uaddr_t)u.u_pcb.pcb_sigc);
	tf->tf_ip = UOFF((uaddr_t)u.u_pcb.pcb_sigc);
	tf->tf_flags &= ~(PSL_T | PSL_D);
}

/*
 * Return true if the process may have this selector in a segment
 * register.  what is 0 for any segment it can read, 1 for code, and 2
 * for a writable data segment.
 */
selok(sel, what)
	u_int sel;
	int what;
{
	register int a;

	if (!ISLSEL(sel) || (a = lar(sel)) < 0 || (a & SD_S) == 0)
		return (0);
	switch (what) {
	case 1:
		return ((a & 0x08) != 0);
	case 2:
		return ((a & 0x0A) == 0x02);
	}
	return ((a & 0x0A) != 0x08);	/* not code that cannot be read */
}

/*
 * System call to cleanup state after a signal
 * has been taken.  Reset signal mask and
 * stack state from context left by sendsig (above).
 * Return to the registers the context specifies.  Check carefully to
 * make sure that the user has not modified them to gain improper
 * priviledges or to cause a machine fault.  The selectors must be ones
 * the process could have loaded itself.  The flags may not give it
 * access to the I/O ports or turn interrupts off.
 */
sigreturn()
{
	struct a {
		struct sigcontext __far *scp;
	};
	struct sigcontext sc;
	register struct sigcontext *scp = &sc;
	register struct trapframe *tf = (struct trapframe *)u.u_ar0;

	u.u_error = copyin((uaddr_t)((struct a *)u.u_ap)->scp, (caddr_t)scp,
	    sizeof (*scp));
	if (u.u_error)
		return;
	if (!selok(scp->sc_cs, 1) || !selok(scp->sc_ss, 2) ||
	    (scp->sc_ds && !selok(scp->sc_ds, 0)) ||
	    (scp->sc_es && !selok(scp->sc_es, 0))) {
		u.u_error = EINVAL;
		return;
	}
	u.u_error = EJUSTRETURN;
	if (scp->sc_onstack & SA_ONSTACK)
		u.u_sigstk.ss_flags |= SA_ONSTACK;
	else
		u.u_sigstk.ss_flags &= ~SA_ONSTACK;
	u.u_procp->p_sigmask = scp->sc_mask & ~sigcantmask;
	tf->tf_ax = scp->sc_ax;
	tf->tf_bx = scp->sc_bx;
	tf->tf_cx = scp->sc_cx;
	tf->tf_dx = scp->sc_dx;
	tf->tf_si = scp->sc_si;
	tf->tf_di = scp->sc_di;
	tf->tf_bp = scp->sc_bp;
	tf->tf_ds = scp->sc_ds;
	tf->tf_es = scp->sc_es;
	tf->tf_ip = scp->sc_ip;
	tf->tf_cs = scp->sc_cs;
	tf->tf_flags = (scp->sc_flags & ~PSL_USERCLR) | PSL_USERSET;
	tf->tf_sp = scp->sc_sp;
	tf->tf_ss = scp->sc_ss;
}

int waittime = -1;
extern int todrstale;		/* clock.c */

boot(dev, howto)
	register dev_t dev;
	register int howto;
{
	register struct fs *fp;

	/*
	 * Force the root filesystem's superblock to be updated,
	 * so the date will be as current as possible after
	 * rebooting.
	 */
	if (fp = getfs(rootdev))
		fp->fs_fmod = 1;
	if ((howto&RB_NOSYNC)==0 && waittime < 0 && bfreelist[0].b_forw) {
		waittime = 0;
		printf("syncing disks... ");
		(void) _splnet();
		/*
		 * Enable interrupts, for the disks.  A trap in the kernel
		 * comes here with interrupts off (trap.c), and lowering
		 * the level alone does not let them in.
		 */
		enable();
		/*
		 * Release inodes held by texts before update.
		 */
		xumount(NODEV);
		fsclean();
		{ register struct buf *bp;
		  int iter, nbusy;

		  for (iter = 0; iter < 20; iter++) {
			nbusy = 0;
			for (bp = &buf[nbuf]; --bp >= buf; )
				if (bp->b_flags & B_BUSY)
					nbusy++;
			if (nbusy == 0)
				break;
			printf("%d ", nbusy);
			delay(40000L * iter);
		  }
		}
		printf("done\n");
	}
	/*
	 * Set the clock chip if adjtime has moved the time since the
	 * chip was last set: ntpd and timed correct the time that way.
	 * Otherwise the chip's own count is left as it is.  Not after
	 * a panic.  NetBSD's rule (kern_reboot.c).
	 */
	if ((howto&RB_NOSYNC)==0 && todrstale && panicstr == 0)
		resettodr();
	(void) _splhigh();
	/*
	 * Have the disks write their caches, and at a halt park the
	 * heads of those that do not park them themselves (wd.c).  This
	 * comes after the last write to them, a crash dump's included.
	 */
	if (howto & RB_HALT) {
#if NWD > 0
		wdshutdown(howto);
#endif
		printf("halting\n");
		halt();
		/*NOTREACHED*/
	}
	if (howto & RB_DUMP)
		dumpsys();
#if NWD > 0
	wdshutdown(howto);
#endif
	if (panicstr)
		panicwait();
	doboot();
	/*NOTREACHED*/
}

#define	PANICWAIT	15	/* seconds before restarting after a panic */

/*
 * 80286: after a panic, wait before restarting, so that the panic message
 * can be read on the screen, which the restart clears.  A key stops the
 * wait, and another then restarts.  FreeBSD's i386 boot() does the same.
 * Interrupts are off: the timer and the keyboard are asked in turn.
 */
panicwait()
{
	register int i;
	long n;

	for (i = 0; i < 16; i++)
		(void) kbdcheckc();	/* keys pressed before the panic */
	printf("Rebooting in %d seconds - press a key to stop\n",
	    PANICWAIT);
	clkset();
	for (n = (long)PANICWAIT * 2 * hz; n > 0; n -= clkreloaded())
		if (kbdcheckc()) {
			printf("--> Press a key on the console to reboot <--\n");
			while (!kbdcheckc())
				;
			return;
		}
}

#define	DUMPCHUNK	64		/* sectors per write of a dump */

/*
 * Write a crash dump: all memory from address 0 to the end of memory,
 * with a header in its first bytes that says how to read the dump
 * (seg.h).  The driver's d_dump writes the dump to dumpdev, starting
 * dumplo sectors in, a piece at a time.  savecore saves it at the next
 * start.  Whatever does not fit in the partition is left out.  That is
 * acceptable because the kernel's own segments are in the first 640K.
 * The dump is taken only once, in case the dump itself panics.
 */
dumpsys()
{
	static struct dumphdr dh;
	static int dumping;
	register int (*dump)();
	register int n, error;
	long addr, size;
	daddr_t bn;

	if (dumpdev == NODEV || dumping++)
		return;
	dump = bdevsw[major(dumpdev)].d_dump;
	printf("\ndumping to dev %o off %D\ndump ", dumpdev, dumplo);
	size = extmem ? 0x100000L + ((long)extmem << 10) : (long)basemem << 10;
	bn = (*bdevsw[major(dumpdev)].d_psize)(dumpdev) - dumplo;
	if (bn <= 0)
		error = EINVAL;
	else {
		if (size > ctob(bn))
			size = ctob(bn);
		(void) setjmp(&dh.dh_regs);
		dh.dh_magic = DH_MAGIC;
		dh.dh_gdt = fartophys(gdt);
		dh.dh_size = size;
		pcopy(fartophys(&dh), 0L, sizeof (dh));
		error = 0;
		for (addr = 0, bn = dumplo; addr < size; addr += ctob(n),
		    bn += n) {
			n = size - addr < ctob(DUMPCHUNK) ?
			    (int)btoc(size - addr) : DUMPCHUNK;
			if (error = (*dump)(dumpdev, bn, addr, n))
				break;
		}
	}
	switch (error) {

	case EFAULT:
		printf("dev !ready:EFAULT\n");
		break;
	case EINVAL:
		printf("args:EINVAL\n");
		break;
	case EIO:
		printf("err:EIO\n");
		break;
	default:
		printf("unknown err:%d\n", error);
		break;
	case 0:
		printf("succeeded\n");
		break;
	}
}

/*
 * Halt the processor for good.
 */
halt()
{
	for (;;)
		cpustop();
}

/*
 * Restart the machine.  The keyboard controller can pulse the
 * processor's reset line.
 */
doboot()
{
	register int i;

	disable();
	for (i = 0; i < 10; i++) {
		outb(0x64, 0xFE);
		delay(100000L);
	}
	halt();
}

delay(n)
	long n;
{
	while (--n > 0)
		;
}

/*
 * Clear a buffer of the pool.
 */
clrbuf(bp)
	register struct buf *bp;
{
	bzero(mapin(bp), MAXBSIZE);
}

/*
 * Return the number of the lowest set bit in mask, counting from 1, or
 * 0 if no bit is set.
 */
ffs(mask)
	register long mask;
{
	register int i;

	if (mask == 0)
		return (0);
	for (i = 1; (mask & 1) == 0; i++)
		mask >>= 1;
	return (i);
}

/*
 * Set every attribute to "no value".
 */
vattr_null(vp)
	register struct vattr *vp;
{
	vp->va_mode = VNOVAL;
	vp->va_uid = VNOVAL;
	vp->va_gid = VNOVAL;
	vp->va_size = VNOVAL;
	vp->va_atime = VNOVAL;
	vp->va_mtime = VNOVAL;
	vp->va_flags = VNOVAL;
	vp->va_vaflags = 0;
}

/*
 * Profiling: add ticks to the count for address pc in the running
 * process's profile buffer.  Profiling stops if the buffer cannot be
 * written.
 */
addupc(pc, up, ticks)
	u_int pc;
	register struct uprof *up;
	int ticks;
{
	register u_int off;
	register int v;
	uaddr_t a;

	if (pc < up->pr_off)
		return;
	off = (((long)((pc - up->pr_off) >> 1) * (up->pr_scale >> 1) >> 14)
	    + 1) & ~1;
	if (off >= up->pr_size)
		return;
	a = (uaddr_t)up->pr_base + off;
	v = fuword(a);
	if (v == -1 && fubyte(a) == -1 || suword(a, v + ticks) < 0)
		up->pr_scale = 0;
}

/*
 * The machine's own part of sysctl.
 */
cpu_sysctl(name, namelen, oldp, oldlenp, newp, newlen)
	int *name;
	u_int namelen;
	void __far *oldp;
	size_t *oldlenp;
	void __far *newp;
	size_t newlen;
{
	switch (name[0]) {
	case CPU_CONSDEV:
		if (namelen != 1)
			return (ENOTDIR);
		return (sysctl_rdstruct(oldp, oldlenp, newp,
		    &consdev, sizeof (consdev)));
#if NSD > 0
	case CPU_AHABUSON:
	case CPU_AHABUSOFF:
	case CPU_AHASPEED:
		if (namelen != 1)
			return (ENOTDIR);
		return (ahasysctl(name[0] - CPU_AHABUSON, oldp, oldlenp,
		    newp, newlen));
#endif
	case CPU_SCROFF:
		if (namelen != 1)
			return (ENOTDIR);
		return (cnsysctl(oldp, oldlenp, newp, newlen));
	default:
		return (EOPNOTSUPP);
	}
	/* NOTREACHED */
}

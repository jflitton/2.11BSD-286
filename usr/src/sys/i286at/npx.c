/*
 * The 287, the numeric processor extension (npx), as an AT-compatible
 * machine wires it: a busy latch cleared by a write to port 0xF0, a
 * reset at port 0xF1, and its error output on interrupt request 13.
 * FreeBSD's driver for the same hardware has the same name.
 *
 * npxattach looks for a 287 when the system starts.  With a 287, a
 * process's registers stay in the 287 until another process uses the
 * 287.
 * Without one, every 287 instruction and every WAIT traps, and trap()
 * gives the instruction to the emulator (fpsim.c), or sends SIGFPE if
 * the kernel has none.
 */
#include "npx.h"
#if NNPX > 0
#include "param.h"
#include "systm.h"
#include "user.h"
#include "proc.h"
#include "../machine/trap.h"

#define	NPX_IRQ		13	/* the 287's errors (npxintr) */
#define	NPX_BUSY	0xF0	/* a write ends the busy state they cause */
#define	NPX_RESET	0xF1	/* a write resets the 287 */

int	npx_exists;		/* a 287 answered the probe */
struct proc *npxproc;		/* whose registers are in the 287 */
static int npxintr();
extern char uslot[][UBYTES];	/* param.c */

/*
 * Look for a 287.  The checks are FreeBSD's (npxprobe1): after fninit
 * the control word must read back as 0x033F in the bits that matter,
 * and the status word as 0 in them.  Each is read into memory that
 * holds 0x5A5A first, so a store that never happens fails the check.
 * The order is the PS/2 Model 30 286's own BIOS's, which runs on every
 * such machine with or without a 287: fninit, then fnstcw, then the
 * status only if the control word was right.  fnstsw has no wait, and
 * fpstw waits a moment before the word is read, since the 287 stores
 * it after the instruction ends.
 */
npxattach()
{
	u_short w;

	outb(NPX_RESET, 0);
	outb(NPX_BUSY, 0);
	DELAY(1000);
	w = 0x5A5A;
	fpcw(&w);
	if ((w & 0x1F3F) == 0x033F) {
		w = 0x5A5A;
		fpstw(&w);
		if ((w & 0xB8FF) == 0)
			npx_exists = 1;
	}
	if (npx_exists) {
		fpsetpm();
		setirq(NPX_IRQ, IPL_CLOCK, npxintr, 0);
		printf("npx0: at 0xf0 irq %d\n", NPX_IRQ);
		return;
	}
	fpemulate();
#ifdef FPSIM
	printf("npx0: not found, emulated\n");
#else
	printf("npx0: not found, no emulator\n");
#endif
}

/*
 * Save the registers of npxproc, the last process to use the 287, in its
 * user structure, which must be in its slot.  An error still pending in
 * the registers goes with them: saving clears the error from the 287, and
 * loading the registers raises the error again, for their owner
 * (npxintr).  So npxproc changes first.
 */
npxsave(p)
	register struct proc *p;
{
	register struct user *su;

	su = (struct user *)uslot[p->p_slot];
	npxproc = NULL;
	fpclts();
	fpsave((caddr_t)&su->u_fps);
	su->u_fpsaved = 1;
	fpts();
}

/*
 * The trap that a 287 instruction takes when the registers in the 287
 * are not the running process's.  The kernel tells the processor to
 * trap so at every switch to a process other than npxproc.  So the
 * registers move only when a different process really uses the 287.
 * Returns 0 if there is no 287, and the instruction is the emulator's.
 */
npxdna()
{
	register struct proc *p = u.u_procp;

	if (!npx_exists)
		return (0);
	fpclts();
	if (npxproc == p)
		return (1);
	if (npxproc) {
		npxsave(npxproc);
		fpclts();
	}
	npxproc = p;
	if (u.u_fpsaved)
		fprestore((caddr_t)&u.u_fps);
	else
		fpinit();
	return (1);
}

/*
 * A process is finished, or is starting a new program.  Nothing of it
 * is to be saved from the 287.
 */
npxexit(p)
	struct proc *p;
{
	if (p == npxproc) {
		npxproc = NULL;
		fpts();
	}
}

/*
 * A 287 error: an exception that the control word leaves unmasked.  On
 * an AT-compatible machine, the PS/2 included, the 287's error output is
 * wired to interrupt request 13, not to the processor, so exception 16
 * never comes.  The machine also holds the 287 busy until port 0xF0 is
 * written, and until then the next 287 instruction, whoever runs it,
 * waits.  So that write comes first: fpclex is a 287 instruction too.
 *
 * The error is npxproc's, which need not be the running process.  With
 * no npxproc, the registers holding the error have been saved, and
 * loading them raises it again, or their process has gone.  The
 * exception flags are cleared, so that the process can go on using the
 * 287 and its next error interrupts again.  It gets SIGFPE, with the
 * code that exception 16 gives.  If it is the running process, runrun
 * makes the return to it deliver the signal at once (allintr).
 */
static
npxintr()
{
	register struct proc *p = npxproc;

	outb(NPX_BUSY, 0);
	if (p == NULL)
		return;
	fpclex();
	((struct user *)uslot[p->p_slot])->u_code = T_FPUERR;
	psignal(p, SIGFPE);
	if (p == u.u_procp)
		runrun++;
}
#endif

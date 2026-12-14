/*
 * Exceptions and system calls.  mch_trap.s calls trap and syscall with
 * the interrupted code's registers, saved as a struct trapframe on the
 * kernel stack.
 */
#include "param.h"
#include "../machine/psl.h"
#include "../machine/reg.h"
#include "../machine/frame.h"
#include "../machine/trap.h"
#include "systm.h"
#include "user.h"
#include "proc.h"
#include "signalvar.h"
#include "vm.h"
#include "npx.h"
#include <syscall.h>

extern caddr_t nofault;
extern int sctrace;
extern int cpl;				/* machdep.c */
extern u_int ipending, spending;
#if NNPX > 0
extern int npx_exists;			/* npx.c */
#endif
int	nosys();			/* mch_copy.s */
extern int trapret(), tr_popes(), tr_popds(), tr_iret();

/*
 * Called from mch_trap.s when the processor takes an exception.  The
 * frame's tf_vec says which one.  An exception in a process usually
 * becomes a signal to it.  In the kernel only two kinds are expected.
 * One is a fault in a routine that copies to or from a process.  Those
 * routines leave a recovery address in nofault.  The other is a fault
 * while returning from the kernel, to a process or to the kernel itself
 * after an interrupt, when a selector being loaded is no longer valid.
 */
trap(tf)
	register struct trapframe *tf;
{
	register struct proc *p;
	register int i;
	time_t syst;

#ifdef UCB_METER
	cnt.v_trap++;
#endif
	if (!USERMODE(tf->tf_cs)) {
		ktrap(tf);
		return;
	}
	enable();
	syst = u.u_ru.ru_stime;
	p = u.u_procp;
	u.u_ar0 = (int *)tf;
	switch (tf->tf_vec) {

	/*
	 * A 287 instruction, or a WAIT, while TS or EM is set.  With a
	 * 287, npxdna gives the process its registers.  Without one, the
	 * emulator runs the instruction, and any 287 instructions right
	 * after it (fpsim.c).  fptrap returns 0, or a signal for the
	 * process.  Without an emulator, the process gets SIGFPE, as on
	 * FreeBSD.
	 */
	case T_NOFPU:
#if NNPX > 0
		if (npxdna())
			goto out;
#endif
#ifdef FPSIM
		i = fptrap(tf);
#ifdef UCB_METER
		if (i != SIGILL)
			cnt.v_fpsim++;
#endif
		if (i == 0)
			goto out;
		if (i == SIGTRAP)
			tf->tf_flags &= ~PSL_T;
		break;
#else
		i = SIGFPE;
		u.u_code = T_NOFPU;
		break;
#endif

	case T_DIVIDE:
	case T_OFLOW:
	case T_BOUND:
		i = SIGFPE;
		u.u_code = tf->tf_vec;
		break;

	case T_DEBUG:
	case T_BPT:
		i = SIGTRAP;
		tf->tf_flags &= ~PSL_T;
		break;

	case T_BADOP:
		i = SIGILL;
		u.u_code = tf->tf_vec;
		break;

	case T_FPUSEG:
		/* the 287 cannot continue from this state */
		fpdrop();
		i = SIGSEGV;
		break;

	case T_SEGNP:
		i = SIGBUS;
		break;

	case T_STACK:
	case T_PROT:
		i = SIGSEGV;
		break;

	case T_FPUERR:
		i = SIGFPE;
		u.u_code = tf->tf_vec;
		break;

	default:
		printf("trap type %d from a process\n", tf->tf_vec);
		i = SIGILL;
		break;
	}
	if (sctrace)
		printf("%s[%d]: trap %d at %x:%x\n", u.u_comm, p->p_pid,
		    tf->tf_vec, tf->tf_cs, tf->tf_ip);
	psignal(p, i);
out:
	userret(tf, syst);
}

/*
 * The return path to a process from a trap or a system call.  Deliver
 * the signals waiting for the process, and switch to another process if
 * one should run.
 */
static
userret(tf, syst)
	register struct trapframe *tf;
	time_t syst;
{
	register struct proc *p = u.u_procp;
	register int i;

	while (i = CURSIG(p))
		postsig(i);
	/*
	 * curpri = setpri(p), done in line because every system call
	 * returns through here.
	 */
	i = (p->p_cpu & 0377) / 16 + PUSER + p->p_nice;
	if (i > 127)
		i = 127;
	if (i < curpri)
		runrun++;
	curpri = p->p_pri = i;
	if (runrun) {
		setrq(p);
		u.u_ru.ru_nivcsw++;
		swtch();
	}
	if (u.u_prof.pr_scale)
		addupc(tf->tf_ip, &u.u_prof, (int)(u.u_ru.ru_stime - syst));
	/*
	 * A process runs at priority level 0.  On the PDP-11, the return
	 * to user mode sets this by restoring the PS.  Here the level is
	 * a variable, and swtch leaves it at whatever the switching
	 * process set.  Without this, a new process, or one that was
	 * preempted, would run with every interrupt deferred until the
	 * kernel next lowered the level.  Usually the level is already 0
	 * and nothing is waiting for it to drop.  Then there is no need
	 * to call spl0, since nothing that arrives at level 0 is deferred.
	 */
	if (cpl | ipending | spending)
		spl0();
}

/*
 * Called from mch_trap.s on the way back to a process from an interrupt,
 * when another process should run.
 */
ast(tf)
	struct trapframe *tf;
{
	u.u_ar0 = (int *)tf;
	userret(tf, u.u_ru.ru_stime);
}

/*
 * A new process starts here.  forkret in mch_swtch.s calls childret on
 * the new process's own kernel stack, with the frame that will take it
 * to its program.  The first process is given a program to run.  Any
 * other process has a copy of its parent's frame, from the middle of
 * fork, and gets what fork returns in a child: the parent's process
 * ID, and 1 in DX to mark it as the child.
 */
childret(tf)
	register struct trapframe *tf;
{
	u.u_ar0 = (int *)tf;
	if (u.u_procp->p_pid == 1)
		icodestart(tf);
	else {
		tf->tf_ax = u.u_procp->p_ppid;
		tf->tf_dx = 1;
		tf->tf_flags &= ~PSL_C;
	}
	forkchild();
	userret(tf, u.u_ru.ru_stime);
}

/*
 * An exception in the kernel.
 */
static
ktrap(tf)
	register struct trapframe *tf;
{
	register struct trapframe *utf;
	register int ip = tf->tf_ip;

	switch (tf->tf_vec) {

	case T_SEGNP:
	case T_STACK:
	case T_PROT:
		/*
		 * The return from the kernel is looked at before nofault.
		 * An interrupt may arrive while a copy routine has set
		 * nofault but not yet loaded ES, and ES may be stale then.
		 * The fault at tr_popes is that interrupt's return, on its
		 * frame: sent to nofault it would pop the same selector
		 * and fault again, for ever, with interrupts off.  For
		 * the same reason nofault is for a fault in the copy
		 * routines only (incopy, mch_copy.s).
		 *
		 * A selector the process left in its frame could not be
		 * loaded.  The processor's frame for this fault lies
		 * directly below the word being popped, so tf_sp here is
		 * that word of the process's frame.  For a data segment
		 * register, put the null selector there instead, which
		 * always loads, and send the process a signal.  If the
		 * return itself (IRET) failed, there is nowhere to send
		 * the process, and it exits.
		 */
		if (ip == (u_int)tr_popes) {
			utf = (struct trapframe *)
			    ((caddr_t)&tf->tf_sp - offsetof(struct trapframe, tf_es));
			utf->tf_es = 0;
			/*
			 * The frame may be the kernel's own, from an
			 * interrupt that arrived while the kernel ran.
			 * The kernel leaves in ES whatever its last far
			 * pointer put there, often a process's selector.
			 * The kernel may then switch to another process,
			 * or exec a new program in the same one, where
			 * that segment does not exist.  The interrupted
			 * kernel code was not using ES, or it would have
			 * loaded ES since.  So the interrupted code goes
			 * on with the null selector in ES.
			 * The process gets no signal, as it did nothing
			 * wrong.
			 */
			if (!USERMODE(utf->tf_cs))
				return;
		} else if (ip == (u_int)tr_popds) {
			utf = (struct trapframe *)
			    ((caddr_t)&tf->tf_sp - offsetof(struct trapframe, tf_ds));
			utf->tf_ds = 0;
		} else if (ip == (u_int)tr_iret) {
			enable();
			exit(SIGSEGV);
			/* NOTREACHED */
		} else if (nofault && incopy(tf->tf_cs, ip)) {
			tf->tf_ip = (u_int)nofault;
			return;
		} else
			break;
		psignal(u.u_procp, SIGSEGV);
		return;

	case T_NOFPU:
		/* the kernel itself touched the 287, to save or load it */
#if NNPX > 0
		if (npx_exists) {
			fpclts();
			return;
		}
#endif
		break;
	}
	disable();
	printf("trap type %d err %x in the kernel\n", tf->tf_vec, tf->tf_err);
	printf("cs:ip %x:%x flags %x ds %x es %x\n", tf->tf_cs, tf->tf_ip,
	    tf->tf_flags, tf->tf_ds, tf->tf_es);
	printf("ax %x bx %x cx %x dx %x si %x di %x bp %x sp %x\n",
	    tf->tf_ax, tf->tf_bx, tf->tf_cx, tf->tf_dx, tf->tf_si, tf->tf_di,
	    tf->tf_bp, (u_int)&tf->tf_sp);
	panic("trap");
}

/*
 * Called from mch_trap.s when a process makes a system call.  The call
 * number is in AX.  Up to six words of arguments are in BX, CX, DX,
 * SI, DI and BP, which are next to each other in the frame.  A call
 * with more than six words of arguments instead passes the far address
 * of them all, in CX:BX.  The words are copied to u.u_arg.  So the
 * frame still holds the process's registers if the call must be
 * restarted.
 *
 * sctrace (set with tools/kpatch.py) helps when bringing up programs.
 * When it is set, every call that fails, every exit and every program
 * executed prints its process, call number and result.  With sctrace
 * set to 2, every call prints them.
 */
int	sctrace = 0;

/* The argument registers as a struct, so one assignment copies them. */
struct argreg {
	int	a[NARGREG];
};

syscall(tf)
	register struct trapframe *tf;
{
	extern int nsysent;
	register int code;
	register struct sysent *callp;
	time_t syst;
	int i;

#ifdef UCB_METER
	cnt.v_syscall++;
#endif
	syst = u.u_ru.ru_stime;
	u.u_ar0 = (int *)tf;
	u.u_error = 0;
	code = tf->tf_ax;
	if ((u_int)code >= nsysent)
		callp = &sysent[0];	/* indir (illegal) */
	else
		callp = &sysent[code];
	if (callp->sy_narg <= NARGREG)
		*(struct argreg *)u.u_arg = *(struct argreg *)tf_arg(tf);
	else
		u.u_error = copyin(UADDR(tf->tf_cx, tf->tf_bx),
		    (caddr_t)u.u_arg, callp->sy_narg * sizeof (int));
	u.u_ap = u.u_arg;
	u.u_r.r_val1 = 0;
	u.u_r.r_val2 = tf->tf_dx;
	if (sctrace)
		sctrace1(code, callp);
	if (u.u_error == 0 && setjmp(&u.u_qsave) == 0)
		(*callp->sy_call)();
	switch (u.u_error) {
	case 0:
		tf->tf_flags &= ~PSL_C;
		tf->tf_ax = u.u_r.r_val1;
		tf->tf_dx = u.u_r.r_val2;
		break;
	case ERESTART:
		tf->tf_ip -= 2;		/* back to the INT instruction */
		break;
	case EJUSTRETURN:
		break;
	default:
		tf->tf_flags |= PSL_C;
		tf->tf_ax = u.u_error;
		break;
	}
	if (sctrace)
		sctrace2(code);
	userret(tf, syst);
}

/*
 * What sctrace prints before and after a call.  These are separate
 * functions to keep them out of syscall, which every call goes through.
 */
static
sctrace1(code, callp)
	int code;
	register struct sysent *callp;
{
	if (code == SYS_exit)
		printf("%s[%d]: exit %d\n", u.u_comm, u.u_procp->p_pid, u.u_arg[0]);
	if (callp->sy_call == nosys)
		printf("%s[%d]: call %d is not in this kernel\n", u.u_comm,
		    u.u_procp->p_pid, code);
}

static
sctrace2(code)
	int code;
{
	if (sctrace > 1 || u.u_error && u.u_error != EJUSTRETURN ||
	    code == SYS_execve && u.u_error == EJUSTRETURN)
		printf("%s[%d]: call %d: %s %d\n", u.u_comm, u.u_procp->p_pid,
		    code, u.u_error ? "error" : "result",
		    u.u_error ? u.u_error : u.u_r.r_val1);
}

/*
 * nonexistent system call-- signal process (may want to handle it)
 * flag error if process won't see signal immediately
 * Q: should we do that all the time ??
 */
nosys()
{
	if (u.u_signal[SIGSYS] == SIG_IGN || u.u_signal[SIGSYS] == SIG_HOLD)
		u.u_error = EINVAL;
	psignal(u.u_procp, SIGSYS);
}

/*
 * Machine dependent constants for the 80286.
 */
#ifndef ENDIAN
/*
 * Definitions for byte order,
 * according to byte significance from low address to high.
 */
#define	LITTLE	1234		/* least-significant byte first (vax, 286) */
#define	BIG	4321		/* most-significant byte first */
#define	PDP	3412		/* LSB first in word, MSW first in long (pdp) */
#define	ENDIAN	LITTLE		/* byte order on the 286 */

/*
 * Macros for network/external number representation conversion.  The
 * kernel gets them in line, written for whichever compiler compiles it.
 * mch_cksum.s has them for assembly.
 */
#include <sys/types.h>
#ifdef KERNEL
u_short	ntohs(u_short), htons(u_short);
u_long	ntohl(u_long), htonl(u_long);
#ifdef __WATCOMC__
#pragma aux ntohs = "xchg al,ah" parm [ax] value [ax] modify exact [ax];
#pragma aux htons = "xchg al,ah" parm [ax] value [ax] modify exact [ax];
#pragma aux ntohl = "xchg al,ah" "xchg dl,dh" "xchg ax,dx" \
	parm [dx ax] value [dx ax] modify exact [ax dx];
#pragma aux htonl = "xchg al,ah" "xchg dl,dh" "xchg ax,dx" \
	parm [dx ax] value [dx ax] modify exact [ax dx];
#else
/*
 * The system's own compiler expands a function declared __inline at
 * each call.  Here the body is assembly.  The argument is in AX, or in
 * DX:AX if it is a long, and the result is returned the same way
 * (docs/toolchain.md).
 */
__inline u_short ntohs(u_short x) { asm("xchg al,ah"); }
__inline u_short htons(u_short x) { asm("xchg al,ah"); }
__inline u_long ntohl(u_long x)
{
	asm("xchg al,ah");
	asm("xchg dl,dh");
	asm("xchg ax,dx");
}
__inline u_long htonl(u_long x)
{
	asm("xchg al,ah");
	asm("xchg dl,dh");
	asm("xchg ax,dx");
}
#endif
#else
u_short	ntohs(), htons();
u_long	ntohl(), htonl();
#endif

#include <machine/limits.h>

#define	NBPG		512		/* bytes/page */
#define	PGOFSET		(NBPG-1)	/* byte offset into page */
#define	PGSHIFT		9		/* LOG2(NBPG) */

#define	DEV_BSIZE	1024
#define	DEV_BSHIFT	10		/* log2(DEV_BSIZE) */
#define	DEV_BMASK	0x3ffL		/* DEV_BSIZE - 1 */

#define	CLSIZE		2
#define	CLSIZELOG2	1

/*
 * Memory is counted in clicks of 512 bytes.  16M is 32,768 clicks, so a
 * click number fits in 16 bits.  A click is also one sector of the swap
 * device.  A segment is at most 128 clicks, which is 65,536 bytes, one
 * more than an unsigned can hold.  So ctob gives a long.
 */
#define	ctob(x)		((long)(x) << 9)
#define	btoc(x)		((unsigned)(((unsigned long)(x) + 511) >> 9))
#define	ctod(x)		(x)		/* clicks to sectors */

#define	btodb(bytes)		/* calculates (bytes / DEV_BSIZE) */ \
	((long)(bytes) >> DEV_BSHIFT)
#define	dbtob(db)		/* calculates (db * DEV_BSIZE) */ \
	((long)(db) << DEV_BSHIFT)

/* clicks to kilobytes */
#define	ctok(x)		((x) >> 1)

/*
 * A process's user structure and kernel stack are one piece of USIZE
 * clicks.  The structure is at the bottom, and the stack grows down
 * toward it from the top.  While the process runs, the user structure
 * and stack are in one of the kernel's slots (param.c).  Otherwise they
 * are kept at p_addr.
 */
#define	USIZE		7
#define	UBYTES		(USIZE * NBPG)

/*
 * Routines that the machine-independent code has in C, but that are in
 * assembly here (mch_xxx.s).
 */
#define	MCH_NAMECOMP		/* namecomp, for namei */

/*
 * Interrupt priority levels.  The 286 has no priority levels of its
 * own.  Here the level is a variable.  An interrupt that arrives while
 * the level is too high is deferred until the level drops (machdep.c).
 * The spl routines only change the variable.  mch_defs.inc repeats
 * these for the assembler.
 */
#define	IPL_SOFTCLOCK	1	/* the clock's deferred work */
#define	IPL_NET		2	/* protocol processing */
#define	IPL_BIO		3	/* disks */
#define	IPL_IMP		4	/* network interfaces */
#define	IPL_TTY		5	/* terminals */
#define	IPL_CLOCK	6
#define	IPL_HIGH	7

#ifdef KERNEL
/*
 * The spl routines, in line.  They are called from some hundreds of
 * places in the kernel, and are among its most frequent calls.  A far
 * call and its return would take five times as long as the work.  Each
 * routine raises the level if it is lower, and returns the old level.
 * splx and spl0 set the level.  If anything was deferred meanwhile,
 * they call splpend (mch_trap.s), which runs what the new level allows
 * and changes no register but BX and ES.
 *
 * The variables are addressed through SS, which is always the kernel's
 * data segment.  This is because the network code uses these routines
 * too, and its DS is its own data segment.  (tools/netcheck.py lets
 * the network code address these three variables this way, and no
 * others.)  mch_trap.s has the same routines, under the same names, for
 * assembly code to call.
 */
extern int	cpl;
extern unsigned	ipending, spending;
int	splpend(void);
int	_splraise(int);
int	_splset(int);
#ifdef __WATCOMC__
#pragma aux _splraise = \
	"mov ax,ss:cpl" \
	"cmp ax,bx" \
	"jae done" \
	"mov ss:cpl,bx" \
	"done:" \
	parm [bx] value [ax] modify exact [ax];
#pragma aux _splset = \
	"xchg ax,ss:cpl" \
	"mov bx,ss:ipending" \
	"or bx,ss:spending" \
	"jz done" \
	"call far ptr splpend" \
	"done:" \
	parm [ax] value [ax] modify exact [ax bx es];
#else
/*
 * The same for the system's own compiler.  The new level is in AX on
 * entry, and the old level is in AX on return.
 */
__inline int
_splraise(int ipl)
{
	asm("mov bx,ax");
	asm("mov ax,[ss:_cpl]");
	asm("cmp ax,bx");
	asm("jae %%done");
	asm("mov [ss:_cpl],bx");
	asm("%%done:");
}

__inline int
_splset(int ipl)
{
	asm("xchg ax,[ss:_cpl]");
	asm("mov bx,[ss:_ipending]");
	asm("or bx,[ss:_spending]");
	asm("jz %%done");
	asm("call far _splpend");
	asm("%%done:");
}
#endif
#define	splsoftclock()	_splraise(IPL_SOFTCLOCK)
#define	splnet()	_splraise(IPL_NET)
#define	splbio()	_splraise(IPL_BIO)
#define	splimp()	_splraise(IPL_IMP)
#define	spltty()	_splraise(IPL_TTY)
#define	spl5()		_splraise(IPL_TTY)
#define	splclock()	_splraise(IPL_CLOCK)
#define	splhigh()	_splraise(IPL_HIGH)
#define	splx(s)		_splset(s)
#define	spl0()		_splset(0)
#endif

/*
 * What the clock interrupted, as passed to hardclock and softclock.
 */
#define	CLK_USER	1	/* a process */
#define	CLK_BASE	2	/* code at priority level 0 */

/* machine dependent stuff for core files */
#define	TXTRNDSIZ	512L


#define	DELAY(n)	{ long N = ((long)(n))<<1; while (--N > 0); }

/*
 * The halves of a long, for code that takes one apart.
 */
#define	loint(long)	(((int *)&(long))[0])
#define	hiint(long)	(((int *)&(long))[1])
#ifdef KERNEL
/*
 * The network has a data segment of its own and runs on the kernel's
 * stacks (docs/network.md).  So it reaches the kernel's data through
 * SS.  KSPACE makes such an SS-based pointer in the network's code.  In
 * the kernel's own code it makes an ordinary pointer.
 *
 * Addresses the kernel keeps for the network, as on the PDP-11.  SUPERADD
 * makes a sleep channel that cannot match any of the kernel's own.
 * SUPERFUN marks a network function for softclock to call with KScall.
 * SUPERFUN sets bit 0 of the selector, which is otherwise 0 for the
 * kernel's code.
 */
#ifdef SUPERVISOR
#ifdef __WATCOMC__
#define	KSPACE		__based(__segname("_STACK"))
#else
#define	KSPACE		__ss		/* for the system's own compiler */
#endif
#else
#define	KSPACE
#endif
/*
 * A pointer in the network's code must be far if it may point either
 * at a local variable, on the kernel's stack, or at the network's own
 * data.  An example is a pointer that starts at a list's head and walks
 * down its links.
 */
#ifdef SUPERVISOR
#define	ANYSPACE	__far
#else
#define	ANYSPACE
#endif
/*
 * The character blocks of the terminal queues (clist.h) are in a segment
 * of their own, CLIST.  A pointer to a block, or to a character in one,
 * is CLSPACE: a 16-bit offset in that segment.  Wherever such a pointer
 * is followed, the compiler loads ES with the CLIST segment.  The
 * compiler gives no warning when a CLSPACE pointer is assigned to an
 * ordinary pointer, which then points at whatever is at that offset in
 * the kernel's data.  To a program, a queue's pointers are just numbers,
 * like any other kernel pointer.
 */
#ifdef KERNEL
#ifdef __WATCOMC__
#define	CLSPACE		__based(__segname("CLIST"))
#else
#define	CLSPACE		__based(CLIST)	/* for the system's own compiler */
#endif
#else
#define	CLSPACE
#endif
#define	SUPERADD(add)	((int)(add)|01)
#define	KERNELADD(add)	((int)(add)&~01)
#define	ISSUPERADD(add)	((int)(add)&01)
#define	SUPERFUN(f)	((int (*)())((long)(f) | 0x10000L))
#define	KERNELFUN(f)	((int (*)())((long)(f) & ~0x10000L))
#define	ISSUPERFUN(f)	((long)(f) & 0x10000L)

#include "../machine/seg.h"
#endif

#endif /* ENDIAN */

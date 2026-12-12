/*
 * Segments: the global descriptor table, a process's segments, and how
 * the kernel reaches memory outside its own data segment.
 * mch_defs.inc repeats some of this for the assembler.  Change both
 * together.
 */
#ifndef _SEG_
#define	_SEG_

/*
 * The global descriptor table.  The kernel's own segments have fixed
 * slots in it, because tools/ne2aout.py writes their selectors into the
 * kernel when it is linked (--gdt GDT_KERNEL).  Segment N of the
 * executable, counting from 1, is slot GDT_KERNEL + N - 1.
 */
#define	GDT_NULL	0	/* the processor wants this one empty */
#define	GDT_TSS		1	/* the task state segment */
#define	GDT_LDT		2	/* the running process's descriptor table */
#define	GDT_TMP1	3	/* copy and clear point these two at the */
#define	GDT_TMP2	4	/*   memory they are working on */
#define	GDT_BIO		5	/* for a disk driver's transfers */
				/* 6 to 15: kept for later */
#define	GDT_KERNEL	16	/* the first of the kernel's segments */
#define	NKSEG		16	/* how many of them there may be */
#define	GDT_DYN		(GDT_KERNEL + NKSEG)	/* handed out by gdtalloc */
#define	NGDT		64

#define	SEL(slot)	((slot) << 3)	/* slot to selector, ring 0 */

/*
 * A process's segments are in its own local descriptor table.  Their
 * selectors are written into the program when it is linked.  Segment N
 * of the executable, counting from 1, is slot N.  Slot 0 is not used.
 */
#define	NSEG		32	/* slots in a process's table */
#define	LSEL(slot)	(((slot) << 3) | 7)	/* in the LDT, ring 3 */
#define	LSLOT(sel)	((unsigned)(sel) >> 3)
#define	ISLSEL(sel)	(((sel) & 7) == 7)	/* could be a process's own */

/*
 * An address in a process: a selector and an offset.  The kernel's own
 * pointers are near, so only this far type can hold such an address.
 * Do not dereference it.  copyin and copyout do that, with the
 * process's privilege and ready to recover from a fault.  A kernel
 * address converts to a uaddr_t by assignment.  This lets a struct uio
 * point at either kind of memory.
 */
typedef	char __far	*uaddr_t;
#define	UADDR(sel, off)	((uaddr_t)(((unsigned long)(sel) << 16) | (unsigned)(off)))
#define	USEL(ua)	((unsigned)((unsigned long)(ua) >> 16))
#define	UOFF(ua)	((unsigned)(unsigned long)(ua))

/*
 * A segment descriptor, in the 286's format.
 */
struct segdesc {
	unsigned short	sd_limit;	/* size in bytes, less one */
	unsigned short	sd_base;	/* physical address, low 16 bits */
	unsigned char	sd_basehi;	/* and bits 16 to 23 */
	unsigned char	sd_access;
	unsigned short	sd_zero;	/* must be zero for the 386's sake */
};

/* sd_access */
#define	SD_P		0x80		/* present */
#define	SD_DPL		0x60		/* ring that may use it */
#define	SD_S		0x10		/* code or data, not a system segment */
#define	SD_EXEC		0x08		/* with SD_S: code */
#define	SD_CODE		0x9B		/* ring 0 code, readable */
#define	SD_DATA		0x93		/* ring 0 data, writable */
#define	SD_UCODE	0xFB		/* ring 3 code, readable */
#define	SD_UDATA	0xF3		/* ring 3 data, writable */
#define	SD_TSS		0x81		/* task state segment, not busy */
#define	SD_LDT		0x82		/* local descriptor table */
#define	SD_INTGATE	0x86		/* gate that turns interrupts off */
#define	SD_TRAPGATE	0x87		/* gate that leaves them as they were */

/*
 * A crash dump (machdep.c, dumpsys) holds all memory from address 0,
 * including the hole from 640K to 1M.  So a byte's offset in the dump is
 * its physical address.  The kernel has no use for the first bytes,
 * which hold the real-mode interrupt vectors.  dumpsys writes this
 * header there, as the PDP-11's kernel puts its registers in low memory
 * for a dump.  A symbol in the kernel's segment N is in the dump at its
 * offset plus the base of the descriptor in slot GDT_KERNEL + N - 1 of
 * the dumped GDT (savecore, adb).
 */
struct dumphdr {
	long	dh_magic;	/* DH_MAGIC */
	long	dh_gdt;		/* physical address of the GDT */
	long	dh_size;	/* bytes in the dump */
	label_t	dh_regs;	/* dumpsys's registers, as setjmp saves
				   them.  adb's $c starts its stack
				   trace from the frame there */
};
#define	DH_MAGIC	0x55AA0286L

/*
 * The task state segment.  The kernel has one and never switches tasks.
 * The processor takes the kernel stack pointer from it when a process
 * traps into the kernel.
 */
struct tss {
	unsigned short	ts_link;
	unsigned short	ts_sp0, ts_ss0;	/* stack for ring 0 */
	unsigned short	ts_sp1, ts_ss1;
	unsigned short	ts_sp2, ts_ss2;
	unsigned short	ts_ip, ts_flags;
	unsigned short	ts_ax, ts_cx, ts_dx, ts_bx;
	unsigned short	ts_sp, ts_bp, ts_si, ts_di;
	unsigned short	ts_es, ts_cs, ts_ss, ts_ds;
	unsigned short	ts_ldt;
};

/*
 * What the kernel keeps for each slot of a process's descriptor table.
 * A process's memory is this list of segments.  A program's code
 * segments are shared.  They lie one after another in the memory of the
 * program's text structure (text.h), and ps_addr is the segment's offset
 * in that memory.  Every other segment is a separate piece of memory
 * owned by the process.
 */
struct pseg {
	unsigned short	ps_addr;	/* address in memory, in clicks */
	unsigned short	ps_swap;	/* where on the swap device, while
					   the process is swapped out */
	unsigned short	ps_limit;	/* size in bytes, less one */
	unsigned char	ps_flag;
	unsigned char	ps_size;	/* size in clicks */
};

/* ps_flag */
#define	PS_USED		0x01		/* the slot holds a segment */
#define	PS_TEXT		0x02		/* shared code, part of p_textp */
#define	PS_WTEXT	0x04		/* code that is writable for now,
					   while being loaded or traced */
#define	PS_CODE		0x08		/* code, private to the process */
#define	PS_ALLOC	0x10		/* allocated by segalloc, not loaded
					   with the program */
#define	PS_MORE		0x20		/* with PS_ALLOC: the next slot
					   continues the same piece of
					   memory, which is over 64K */

#if defined(KERNEL) && !defined(LOCORE)
extern struct segdesc	gdt[NGDT];
extern struct tss	ktss;

/*
 * The segment and descriptor tables of every process, NSEG entries per
 * process.  Each table is outside the kernel's data segment, in a
 * segment of its own (param.c).
 */
extern struct pseg __far	pseg[];
extern struct segdesc __far	ldt[];
#define	PSEG(p)		(&pseg[((p) - proc) * NSEG])
#define	PLDT(p)		(&ldt[((p) - proc) * NSEG])

/*
 * Memory outside the kernel's data segment is reached through far
 * pointers.  A buffer's data is at the far pointer in its header, so
 * nothing needs to be mapped in or out.
 */
#define	mapin(bp)	((bp)->b_kaddr)
#define	mapout(bp)

/*
 * These take far pointers, so every caller must see these prototypes.
 * param.h includes this file for that reason.  The process address is
 * the "from" argument of copyin and copyinstr, the "to" argument of
 * copyout and copyoutstr, and the "addr" argument of the fetch and
 * store routines.  bcopy, bzero and bcmp are for the kernel's own
 * memory, inside its data segment or outside it.
 */
int	copyin(void __far *from, void __far *to, unsigned n);
int	copyout(void __far *from, void __far *to, unsigned n);
int	copyinstr(void __far *from, void __far *to, unsigned max,
	    unsigned *done);
int	copyoutstr(void __far *from, void __far *to, unsigned max,
	    unsigned *done);
int	copystr(void __far *from, void __far *to, unsigned max,
	    unsigned *done);
int	fubyte(void __far *addr);
int	fuword(void __far *addr);
int	subyte(void __far *addr, int c);
int	suword(void __far *addr, int w);
void	bcopy(void __far *from, void __far *to, unsigned n);
void	bzero(void __far *p, unsigned n);
int	bcmp(void __far *a, void __far *b, unsigned n);
long	fartophys(void __far *p);
int	incopy(unsigned cs, unsigned ip);
void	pcopy(long from, long to, unsigned count);
void	ipcopy(long from, long to, unsigned count);
void	pclear(long addr, unsigned count);
void	pinsw(int port, long addr, unsigned count);
void	poutsw(int port, long addr, unsigned count);
void	pinsb(int port, long addr, unsigned count);
void	poutsb(int port, long addr, unsigned count);
void	pinsw2(int port, int hiport, long addr, unsigned count);
void	poutsw2(int port, int hiport, long addr, unsigned count);
void	insb(int port, void __far *buf, unsigned count);
void	insw(int port, void __far *buf, unsigned count);
void	outsb(int port, void __far *buf, unsigned count);
void	outsw(int port, void __far *buf, unsigned count);
unsigned gdtalloc(long paddr, unsigned limit);
#endif

#endif /* _SEG_ */

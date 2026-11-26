/*
 *
 *      UNIX debugger - common definitions
 *
 *	1998/4/21 - remove local redefinitions used with ptrace
 *	2026/11/25 - 80286: segmented addresses, 286 registers and
 *		     instructions, no overlays
 *
 *      Layout of a.out file (fsym):
 *
 *	This has changed over time - see a.out.h, sys/exec.h and nlist.h
 *	for the current a.out definition and format.
 */

#include <sys/param.h>
#include <sys/user.h>
#include <machine/reg.h>
#include <machine/frame.h>
#include <machine/seg.h>
#include <sgtty.h>
#include <setjmp.h>
#include <unistd.h>
#include <a.out.h>
#include <sys/ptrace.h>

#define	MAXSYMLEN	32
#define MAXCOM	64
#define MAXARG	32
#define LINSIZ	512

#define BEGIN	{
#define END	}

#define IF	if(
#define THEN	){
#define ELSE	} else {
#define ELIF	} else if (
#define FI	}

#define FOR	for(
#define WHILE	while(
#define DO	){
#define OD	}
#define REP	do{
#define PER	}while(
#define DONE	);
#define LOOP	for(;;){
#define POOL	}

#define ANDF	&&
#define ORF	||

#define LPRMODE "%X"
#define OFFMODE "+%x"

/*
 * An address has the layout of a far pointer: the segment's selector in
 * the high word and the offset in the low word.  An address whose
 * selector is 0 is in the default segment for its space: the code
 * segment for `?' and the data segment for `/' (map.def1 and def2).  So
 * in a small-model program a 16-bit address means what it does on a
 * PDP-11 with separate instruction and data spaces.  In a file of no
 * format adb knows, an address is an offset in the file.
 */
#define	ADDR(s, o)	(((long)(u_int)(s) << 16) | (u_int)(o))
#define	ASEL(a)		((u_int)((u_long)(a) >> 16))
#define	AOFF(a)		((u_int)(a))

/*
 * Whether two selectors name the same segment.  The low two bits (the
 * RPL, requested privilege level) do not change which segment a
 * selector names.  The kernel uses them to mark a far pointer
 * (SUPERFUN, machine/machparam.h).
 */
#define	SAMESEG(a, b)	((((a) ^ (b)) & ~3) == 0)

/*
 * This is the memory resident portion of a symbol.  The only difference
 * between this and a 'nlist' entry is the size of the string offset   By
 * restricting the string table to be less than 64kb we save 2 bytes per
 * symbol - approximately 7.5kb of D space in the case of /unix's symbol
 * table.  In practice this restriction is unlikely to be reached since
 * even the kernel's symbol table of ~28kb only has a strings table of 21kb.
 * On the 286 ovno is the symbol's segment, counting from 1.
*/

	struct	SYMbol
		{
		u_short	value;
		char	type;
		char	ovno;
		u_short	soff;		/* low order of string table offset */
		};

#define SYMTYPE(symflag) (( symflag>=041 || (symflag>=02 && symflag<=04))\
				?  ((symflag&07)>=3 ? DSYM : (symflag&07))\
				: NSYM)

typedef	char		MSG[];
typedef	struct map	MAP;
typedef	MAP		*MAPPTR;
typedef	struct bkpt	BKPT;
typedef	BKPT		*BKPTR;
typedef	struct user	U;

/*
 * File address maps.  A program, a core file or the kernel's memory is
 * mapped with one struct seg for each selector.  Offsets b to e of the
 * segment are in the file starting at f.  Offsets e to z are zero, like
 * the end of a data segment that is not stored in the file.  A file of
 * no format adb knows uses upstream's two ranges instead: b1 to e1 is at
 * f1 in the file, and b2 to e2 is at f2.
 */
struct seg {
	u_short	sel;
	u_short	type;		/* XS_CODE or XS_DATA */
	long	b;
	long	e;
	long	f;
	long	z;
};

struct map {
	long	b1;
	long	e1;
	long	f1;
	long	b2;
	long	e2;
	long	f2;
	int	nseg;		/* 0 for a file of no known format */
	struct	seg seg[NSEG];
	u_short	def1;		/* the segment of selector 0 */
	u_short	def2;		/*   and with a star after ? or / */
	int	ufd;
};

/* a breakpoint is an INT 3 in place of the first byte of an instruction */
struct bkpt {
	long	loc;
	int	ins;		/* the byte it took the place of */
	int	count;
	int	initcnt;
	char	flag;
	char	inproc;		/* the INT 3 is in the process */
	char	comm[MAXCOM];
	BKPT	*nxtbkpt;
};

typedef	struct reglist	REGLIST;
typedef	REGLIST		*REGPTR;
struct reglist {
	char	*rname;
	int	roffs;
};

/*
 * Internal variables ---
 *  They are addressed by name. (e.g. (`0'-`9', `a'-`b'))
 *  thus there can only be 36 of them.
 */

#define VARB    11
#define VARD    13
#define VARE    14
#define VARM    22
#define VARS    28
#define VART    29

#define RD      0
#define WT      1
#define NSP     0
#define ISP     1
#define DSP     2
#define STAR    4
#define DSYM    7
#define ISYM    2
#define ASYM    1
#define NSYM    0
#define ESYM    0177
#define BKPTSET 1
#define BKPTEXEC 2

#define BPT     0xcc		/* INT 3 */

#define NOREG   32767           /* impossible return from getreg() */
#define NREG    14		/* frame registers except tf_vec, tf_err */

/*
 * A process's registers are in the trap frame (machine/frame.h) at the
 * top of its kernel stack.  The top of that stack is the top of the
 * user structure's USIZE clicks, wherever the kernel has put them: the
 * processor takes the stack pointer from the task state segment, which
 * points at the top of the user structure's slot.  u.u_ar0 also points
 * at the frame, but as an address in the kernel's data segment, not as
 * an offset in the file.
 */
#define	UAR0	((ctob(USIZE) - sizeof (struct trapframe)) / sizeof (u_int))

#define MAXOFF  255
#define MAXPOS  80
#define MAXLIN  128

#define TRUE	 (-1)
#define FALSE	0
#define LOBYTE	0377
#define HIBYTE	0177400
#define STRIP	0177

/* <machine/reg.h>'s SP, the stack pointer's place in the frame, is RSP */
#undef	SP
#define	RSP	(offsetof(struct trapframe, tf_sp) / sizeof (u_int))
#define SP	' '
#define TB	'\t'
#define EOR     '\n'
#define QUOTE   0200
#define EVEN    (~1)

/* long to ints and back (puns) */
union {
	int     I[2];
	long   L;
} itolws;

#define leng(a)         ((long)((unsigned)(a)))
#define shorten(a)      ((int)(a))
#define itol(a,b)       (itolws.I[0]=(a), itolws.I[1]=(b), itolws.L)

/*
 * ptrace takes a far address in the process, whatever adb's own memory
 * model, so the address is a long here.  (The C library's ptrace takes
 * it as an offset and a selector.)
 */
int	ptrace(int, int, long, int);

/*
 * Functions that take or return an address, which is a long.  They are
 * declared with prototypes so that a 16-bit value passed as an address
 * is converted to a long.
 */
long	inkdot(int);
long	fulladr(long, int);
long	pcaddr(void);
u_int	segsel(int);
u_int	get(long, int);
u_int	chkget(long, int);
int	put(long, int, int);
int	psymoff(long, int, char *);
int	valpr(long, int);
u_int	findsym(long, int);
int	localsym(long);
int	firstframe(long, int);
int	printins(int, u_int);
long	round(long, long);
BKPTR	scanbkpt(long);

/* result type declarations */
struct	SYMbol	*lookupsym();
struct	SYMbol	*symget();
char	*exform();
char	*cache_sym(), *no_cache_sym();

struct sgttyb adbtty, usrtty;
jmp_buf erradb;

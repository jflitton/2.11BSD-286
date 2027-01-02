/*
 * For the kernel's test programs.
 */
struct ksigaction {
	int	(*sa_handler)();	/* a far address, in two halves */
	unsigned sa_seg;
	long	sa_mask;
	int	sa_flags;
};

struct sigcontext {
	int	sc_onstack;
	long	sc_mask;
	int	sc_ax, sc_bx, sc_cx, sc_dx, sc_si, sc_di, sc_bp;
	int	sc_ds, sc_es;
	int	sc_ip, sc_cs, sc_flags, sc_sp, sc_ss;
};

extern int errno;
extern int checks, failed;
extern char **environ;
int	sigtramp();
long	signal();
char	*sbrk();
long	lseek();
char __far *segalloc(long);
int	segsize(char __far *, long);
int	segfree(char __far *);

/* a far address and its two halves */
#define	FARP(sel, off) \
	((char __far *)(((unsigned long)(sel) << 16) | (unsigned)(off)))
#define	SELOF(p)	((unsigned)((unsigned long)(p) >> 16))
#define	OFFOF(p)	((unsigned)(unsigned long)(p))

#define	SIGHUP	1
#define	SIGINT	2
#define	SIGILL	4
#define	SIGFPE	8
#define	SIGKILL	9
#define	SIGSEGV	11
#define	SIGPIPE	13
#define	SIGTERM	15
#define	SIGCHLD	20
#define	SIGUSR1	30

#define	WNOHANG	1

#define	CTL_HW		6
#define	HW_MODEL	2

#define	O_RDONLY	0
#define	O_WRONLY	1
#define	O_RDWR		2
#define	O_CREAT		0x0200
#define	O_TRUNC		0x0400

#define	ENOENT	2
#define	ENXIO	6
#define	ENOEXEC	8
#define	EBADF	9
#define	ECHILD	10
#define	EFAULT	14
#define	ENOMEM	12
#define	EBUSY	16
#define	EINVAL	22
#define	ENOSPC	28
#define	ENOTCONN	57

#define	AF_UNIX		1
#define	AF_INET		2
#define	SOCK_STREAM	1
#define	SOCK_DGRAM	2

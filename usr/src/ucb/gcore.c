/*
 * Rewritten to look like the more modern versions of gcore on other systems.
 * The -s option for stopping the process was added, the ability to name
 * the core file was added, and to follow changes to the kernel the default 
 * corefile name was changed to be 'pid.core' rather than simply 'core'.
 * Only one process may be gcore'd at a time now however.  4/15/94 - sms.
 *
 * Originally written for V7 Unix, later changed to handle 2.9BSD, later
 * still brought up on 2.10BSD.  Pretty close the 4.XBSD except for
 * handling swapped out processes (it doesn't). - sms
 */

#if     defined(DOSCCS) && !defined(lint)
static char sccsid[] = "@(#)gcore.c    1.4 (2.11BSD) 2025/12/26";
#endif

#include <sys/param.h>
#include <sys/user.h>
#include <sys/proc.h>
#include <sys/file.h>
#include <stdio.h>
#include <nlist.h>
#include <stdlib.h>
#include <strings.h>
#ifdef i286
#include <machine/seg.h>
#endif

#define NLIST	"/unix"
#define MEM	"/dev/mem"
#define KMEM	"/dev/kmem"

struct nlist nl[] = {
	{ "_proc" },
#define	X_PROC	0
	{ "_nproc" },
#define	X_NPROC	1
#ifdef i286
	{ "_slotproc" },
#define	X_SLOTPROC	2
	{ "_uslot" },
#define	X_USLOT	3
	{ "_pseg" },
#define	X_PSEG	4
#endif
	{ 0 },
};

	int	mem, kmem, cor, nproc, sflag;
	struct	proc	*pbuf;
	char	*corefile, *program_name;

main(argc, argv)
	int	argc;
	char	**argv;
{
	register int	pid, c;
	char	fname[32];

	if	(program_name = rindex(argv[0], '/'))
		program_name++;
	else
		program_name = argv[0];

	opterr = 0;
	while	((c = getopt(argc, argv, "c:s")) != EOF)
		{
		switch	(c)
			{
			case	'c':
				corefile = optarg;
				break;
			case	's':
				sflag++;
				break;
			default:
				usage();
				break;
			}
		}
	argv += optind;
	argc -= optind;
	if	(argc != 1)
		usage();
	pid = atoi(argv[0]);
	if	(corefile == 0)
		{
		sprintf(fname, "%d.core", pid);
		corefile = fname;
		}

	openfiles();
	getkvars();
	(void)lseek(kmem, (long)nl[X_NPROC].n_value, L_SET);
	(void)read(kmem, &nproc, sizeof nproc);
	pbuf = (struct proc *)calloc(nproc, sizeof (struct proc));
	if (pbuf == NULL)
		error("not enough core");
	(void)lseek(kmem, (long)nl[X_PROC].n_value, L_SET);
	(void)read(kmem, pbuf, nproc * sizeof (struct proc));

	core(pid);
	exit(0);
}

void
core(pid)
	register int	pid;
{
	register int i;
	register struct proc *pp;
	uid_t uid, getuid();
#ifndef i286
	char ubuf[USIZE*64];
#endif

	for (i = 0, pp = pbuf;; pp++) {
		if (i++ == nproc)
			error("%d: not found", pid);
		if (pp->p_pid == pid)
			break;
	}
	if (pp->p_uid != (uid = getuid()) && uid != 0)
		error("%d: not owner", pid);
	if ((pp->p_flag & SLOAD) == 0)
		error("%d: swapped out", pid);
	if (pp->p_stat == SZOMB)
		error("%d: zombie", pid);
	if (pp->p_flag & SSYS)
		error("%d: system process", pid);
	if (sflag && kill(pid, SIGSTOP) < 0)
		warning("%d: could not send stop signal", pid);
#ifdef i286
	core286(pp);
#else
	if (lseek(mem, (long)pp->p_addr << 6, L_SET) < 0)
		error("bad mem seek");
	if (read(mem, &ubuf, sizeof ubuf) != sizeof ubuf)
		error("bad mem read");
	if ((cor = open(corefile, O_RDWR|O_CREAT|O_TRUNC, 0666)) < 0) {
		perror(corefile);
		exit(1);
	}
	(void)write(cor, &ubuf, sizeof ubuf);
	(void)lseek(mem, (long)pp->p_daddr << 6, L_SET);
	dump(pp->p_dsize);
	(void)lseek(mem, (long)pp->p_saddr << 6, L_SET);
	dump(pp->p_ssize);
#endif

	if (sflag && kill(pid, SIGCONT) < 0)
		warning("%d: could not send continue signal", pid);
	(void)close(cor);
}

void
dump(size)
	register u_int size;
{
	register int blocks, i;
	int bytes;
	char buffer[BUFSIZ * 2];

	size <<= 6;
	blocks = size / sizeof (buffer);
	bytes = size % sizeof (buffer);

	for (i = 0; i < blocks; i++) {
		(void)read(mem, buffer, sizeof (buffer));
		(void)write(cor, buffer, sizeof (buffer));
	}
	if (bytes) {
		(void)read(mem, buffer, bytes);
		(void)write(cor, buffer, bytes);
	}
}

#ifdef i286
/*
 * Write the core of a process in the layout the kernel uses (core() in
 * kern_sig.c).  First come the user structure and kernel stack, UBYTES
 * bytes.  Then comes the process's segment table, NSEG entries.  Then
 * comes each of the process's own segments (not the shared code), in
 * table order, with as many bytes as the segment's limit gives.
 *
 * While the process is the one in its slot, the user structure is in
 * that slot in the kernel.  Otherwise it is at p_addr in memory.  The
 * segment table is in a segment of the kernel's own.  The segments are
 * in memory at their click addresses.  ps finds them the same way.
 */
void
core286(pp)
	register struct proc *pp;
{
	static char ubuf[UBYTES], buffer[BUFSIZ * 2];
	struct pseg segs[NSEG];
	register struct pseg *sp;
	struct proc *inslot;
	register int fd, n;
	off_t addr;
	long size;

	(void)lseek(kmem, (off_t)nl[X_SLOTPROC].n_value +
	    pp->p_slot * sizeof (inslot), L_SET);
	if (read(kmem, &inslot, sizeof (inslot)) != sizeof (inslot))
		error("bad kmem read");
	if (inslot == (struct proc *)nl[X_PROC].n_value + (pp - pbuf)) {
		fd = kmem;
		addr = (off_t)nl[X_USLOT].n_value + pp->p_slot * (off_t)UBYTES;
	} else {
		fd = mem;
		addr = ctob((off_t)pp->p_addr);
	}
	if (lseek(fd, addr, L_SET) < 0)
		error("bad mem seek");
	if (read(fd, ubuf, sizeof ubuf) != sizeof ubuf)
		error("bad mem read");
	(void)lseek(kmem, ((off_t)nl[X_PSEG].n_ovly << 16) +
	    nl[X_PSEG].n_value + (pp - pbuf) * (off_t)sizeof (segs), L_SET);
	if (read(kmem, segs, sizeof (segs)) != sizeof (segs))
		error("bad kmem read");
	if ((cor = open(corefile, O_RDWR|O_CREAT|O_TRUNC, 0666)) < 0) {
		perror(corefile);
		exit(1);
	}
	(void)write(cor, ubuf, sizeof ubuf);
	(void)write(cor, segs, sizeof (segs));
	for (sp = segs; sp < &segs[NSEG]; sp++) {
		if ((sp->ps_flag & (PS_USED|PS_TEXT)) != PS_USED)
			continue;
		if (lseek(mem, ctob((off_t)sp->ps_addr), L_SET) < 0)
			error("bad mem seek");
		for (size = (long)sp->ps_limit + 1; size > 0; size -= n) {
			n = size > sizeof (buffer) ? sizeof (buffer) : size;
			if (read(mem, buffer, n) != n)
				error("bad mem read");
			(void)write(cor, buffer, n);
		}
	}
}
#endif

void
openfiles()
{
	mem = open(MEM, 0);
	if (mem < 0) {
		perror(MEM);
		exit(1);
	}
#ifdef i286
	kmem = open(KMEM, 0);
	if (kmem < 0) {
		perror(KMEM);
		exit(1);
	}
#else
	kmem = mem;
#endif
}

void
getkvars()
{
	nlist(NLIST, nl);
	if (nl[0].n_type == 0)
		error("%s: no namelist\n", NLIST);
}

void
usage()
	{
	fprintf(stderr, "usage: %s [ -s ] [ -c core ] pid\n", program_name);
	exit(1);
	}

/* VARARGS */
void
error(char *fmt, ...)
	{
	va_list ap;
	register char	*cp;

	(void)fprintf(stderr, "%s: ", program_name);

	va_start(ap, fmt);
	cp = fmt;
	(void)vfprintf(stderr, fmt, ap);
	va_end(ap);
	if	(*cp)
		{
		cp += strlen(cp);
		if	(cp[-1] != '\n')
			(void)fputc('\n', stderr);
		}
	exit(1);
	/* NOTREACHED */
	}

/* VARARGS */
void
warning(char *fmt, ...)
	{
	va_list ap;
	register char *cp;

	(void)fprintf(stderr, "%s: warning: ", program_name);

	va_start(ap, fmt);
	cp = fmt;
	(void)vfprintf(stderr, cp, ap);
	va_end(ap);
	if	(*cp)
		{
		cp += strlen(cp);
		if	(cp[-1] != '\n')
			(void)fputc('\n', stderr);
		}
	}

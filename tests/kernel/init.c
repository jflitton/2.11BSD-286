/*
 * The first program the kernel runs in its test: /etc/init.  It makes
 * the kernel do the things a system starting up does, checks what comes
 * back, and reports on the console.  The line "@exit NN" at the end is
 * for tests/harness/runtest.py.
 */
#include "lib.h"

int	caught, caughtcode;
long	work();
char	buf[2048];

catch(sig, code, scp)
	int sig, code;
	struct sigcontext *scp;
{
	caught = sig;
	caughtcode = scp->sc_cs;
}

/*
 * For a fault: continue after the two-byte instruction that faulted.
 */
skip(sig, code, scp)
	int sig, code;
	struct sigcontext *scp;
{
	caught = sig;
	scp->sc_ip += 2;
}

/*
 * For a 287 error: count it, and keep its code.
 */
fpcatch(sig, code, scp)
	int sig, code;
	struct sigcontext *scp;
{
	caught++;
	caughtcode = code;
}

/*
 * Wait up to secs seconds for process pid to finish, and kill it if it
 * has not.  Returns pid if it finished by itself.
 */
waitsec(pid, status, secs)
	int pid, *status, secs;
{
	long tv[2];
	int n;

	for (n = secs * 10; n > 0; n--) {
		if (wait4(pid, status, WNOHANG, (char *)0) == pid)
			return (pid);
		tv[0] = 0;
		tv[1] = 100000;
		_select(0, (char *)0, (char *)0, (char *)0, (char *)tv);
	}
	kill(pid, SIGKILL);
	wait4(pid, status, 0, (char *)0);
	return (0);
}

main(argc, argv, envp)
	int argc;
	char **argv, **envp;
{
	int fd, pid, status, n, i, pfd[2];
	unsigned u;
	char *p, *q;
	long l;

	/* Nothing is open yet.  Open the console as 0, 1 and 2. */
	fd = open("/dev/console", O_RDWR, 0);
	dup(fd);
	dup(fd);
	printf("init: started, pid %d, %d arguments\n", getpid(), argc);
	check(fd == 0, "the console opened as descriptor 0");
	check(getpid() == 1, "init is process 1");
	check(argc == 2 && strcmp(argv[0], "init") == 0,
	    "init was given its name");
	check(argv[1][0] == '-', "and its flags");
	check(envp[0] == 0, "and an empty environment");

	/* The processor.  run.sh compares the name with the machine's. */
	pfd[0] = CTL_HW;
	pfd[1] = HW_MODEL;
	n = sizeof (buf);
	check(sysctl(pfd, 2, buf, &n, (char *)0, 0) != -1,
	    "ask which processor it is");
	printf("init: hw.model is %s\n", buf);

	/* Files. */
	fd = open("/etc/motd", O_RDONLY, 0);
	check(fd == 3, "open a file");
	n = read(fd, buf, sizeof (buf));
	check(n > 0 && n < sizeof (buf), "read it");
	if (n > 0)
		write(1, buf, n);
	check(read(fd, buf, sizeof (buf)) == 0, "end of file");
	check(lseek(fd, 0L, 0) == 0L && read(fd, buf, 4) == 4, "seek and read again");
	check(close(fd) == 0, "close it");
	check(open("/no/such", O_RDONLY, 0) == -1 && errno == ENOENT,
	    "a file that is not there");
	check(read(17, buf, 1) == -1 && errno == EBADF, "a bad descriptor");
	fd = open("/etc/motd", O_RDONLY, 0);
	check(read(fd, (char *)0xFF00, 0) == 0, "nothing read into nowhere");
	check(read(fd, (char *)0xFFF0, 512) == -1 && errno == EFAULT,
	    "a read that would run past the data segment");
	close(fd);

	/*
	 * A file in which every byte encodes its own position
	 * (pattern.py).  On the first boot, the file lies in the part of
	 * the RAM disk where the kernel, as it starts, tests address line
	 * 20.
	 */
	fd = open("/etc/pattern", O_RDONLY, 0);
	u = 0;
	while ((n = read(fd, buf, sizeof (buf))) > 0) {
		for (i = 0; i < n && buf[i] == (char)(u * 7 + (u >> 8)); i++)
			u++;
		if (i < n)
			break;
	}
	if (n != 0)
		printf("init: /etc/pattern is wrong at byte %u\n", u);
	check(n == 0 && u == 40960, "a file is what the file system was made with");
	close(fd);

	check(mkdir("/tmp", 0777) == 0, "make a directory");
	fd = open("/tmp/x", O_RDWR | O_CREAT | O_TRUNC, 0644);
	check(fd >= 0, "create a file");
	for (i = 0; i < sizeof (buf); i++)
		buf[i] = i * 7 + (i >> 8);
	for (i = 0; i < 20; i++)
		if (write(fd, buf, sizeof (buf)) != sizeof (buf))
			break;
	check(i == 20, "write 40K to it, through the indirect block");
	check(lseek(fd, 30000L, 0) == 30000L, "seek in it");
	n = read(fd, buf, 100);
	check(n == 100 && buf[0] == (char)((30000 % 2048) * 7 + ((30000 % 2048) >> 8)),
	    "and read back what was written");
	close(fd);
	check(link("/tmp/x", "/tmp/y") == 0, "link");
	check(unlink("/tmp/x") == 0, "unlink");
	check(open("/tmp/x", O_RDONLY, 0) == -1, "the old name is gone");
	check(unlink("/tmp/y") == 0, "unlink the other name");
	inodes();
	sync();

	/* Memory. */
	p = sbrk(0);
	q = sbrk(3000);
	check(p == q && sbrk(0) == p + 3000, "the break moves");
	for (i = 0; i < 3000 && p[i] == 0; i++)
		;
	check(i == 3000, "new memory is zero");
	for (i = 0; i < 3000; i++)
		p[i] = i;
	check(sbrk(20000) == p + 3000, "the data segment grows");
	check(p[2999] == (char)2999 && p[3000] == 0 && p[22999] == 0,
	    "and keeps what it held");
	check(sbrk(-23000) == p + 23000 && sbrk(0) == p, "the break moves back");
	q = sbrk(100);
	check(q == p && p[50] == 0, "memory given back and taken again is zero");
	sbrk(-100);

	/* Processes. */
	pid = fork();
	if (pid == 0) {
		check(getppid() == 1, "the child's parent is init");
		p = sbrk(0);
		sbrk(512);
		p[0] = 'c';			/* the child's own memory */
		exit(42);
	}
	check(pid > 1, "fork");
	n = wait4(pid, &status, 0, (char *)0);
	check(n == pid, "wait for the child");
	check((status & 0xFF) == 0 && (status >> 8 & 0xFF) == 42,
	    "its exit status");
	check(wait4(-1, &status, 0, (char *)0) == -1 && errno == ECHILD,
	    "no more children");

	/* A pipe from a child. */
	check(pipe(pfd) == 0, "pipe");
	pid = fork();
	if (pid == 0) {
		close(pfd[0]);
		for (i = 0; i < 10; i++)
			write(pfd[1], "0123456789", 10);
		exit(0);
	}
	close(pfd[1]);
	for (n = 0; (i = read(pfd[0], buf, 37)) > 0; n += i)
		;
	check(n == 100, "read what a child wrote to a pipe, to end of file");
	close(pfd[0]);
	wait4(pid, &status, 0, (char *)0);

	/* Another program, with arguments and an environment. */
	pid = fork();
	if (pid == 0) {
		static char *av[] = { "child", "one", "two words", 0 };
		static char *ev[] = { "HOME=/", "TERM=console", 0 };

		execve("/bin/child", av, ev);
		printf("init: exec failed, error %d\n", errno);
		exit(1);
	}
	wait4(pid, &status, 0, (char *)0);
	check(status == (7 << 8), "exec a program, which found its arguments");
	if (status != (7 << 8))
		printf("init: its status was %x\n", status);

	pid = vfork();
	if (pid == 0) {
		static char *av[] = { "child", "one", "two words", 0 };
		static char *ev[] = { "HOME=/", "TERM=console", 0 };

		execve("/bin/child", av, ev);
		_exit(1);
	}
	wait4(pid, &status, 0, (char *)0);
	check(status == (7 << 8), "the same after vfork");
	p = sbrk(0);
	check(sbrk(64) == p && p[0] == 0, "and the parent has its memory back");
	/*
	 * The child of a vfork can move the parent's break, as the C
	 * shell's does when it calls malloc before it runs a program.  The
	 * break starts 16 bytes into a click here, and what the child adds
	 * ends in the same click.  When the parent moves the break again,
	 * the kernel must clear only what the parent adds.  The parent asks
	 * for the break itself: a compiler can keep p in a register, and
	 * then the parent does not get what the child puts in p.
	 */
	sbrk(512 - ((int)sbrk(0) & 511) + 16);
	p = sbrk(0);
	pid = vfork();
	if (pid == 0) {
		sbrk(100);
		for (n = 0; n < 100; n++)
			p[n] = 'v';
		_exit(0);
	}
	wait4(pid, &status, 0, (char *)0);
	check(sbrk(100) == p + 100, "the break is where the vfork child left it");
	for (n = 0; n < 100 && p[n] == 'v' && p[n + 100] == 0; n++)
		;
	check(n == 100, "what the child put there is still there");

	/* Signals. */
	check(signal(SIGUSR1, catch) == 0L, "catch a signal");
	check(kill(getpid(), SIGUSR1) == 0 && caught == SIGUSR1,
	    "a signal to oneself is taken at once");
	check(caughtcode == getcs(), "the handler saw where it interrupted");
	pid = fork();
	if (pid == 0) {
		for (;;)
			;			/* until killed */
	}
	check(kill(pid, SIGTERM) == 0, "signal a child that is computing");
	n = wait4(pid, &status, 0, (char *)0);
	check(n == pid && (status & 0x7F) == SIGTERM, "it died of the signal");
	pid = fork();
	if (pid == 0) {
		*(char *)0xFFFE = 1;		/* past the break */
		exit(0);
	}
	wait4(pid, &status, 0, (char *)0);
	check((status & 0x7F) == SIGSEGV, "a stray store is a segmentation violation");
	pid = fork();
	if (pid == 0) {
		signal(SIGSEGV, skip);
		caught = 0;
		outb();				/* a privileged instruction */
		exit(caught == SIGSEGV ? 3 : 4);
	}
	wait4(pid, &status, 0, (char *)0);
	check(status == (3 << 8), "a fault that is caught goes to its handler, which can step past it");

	/*
	 * A 287 error, which comes as interrupt request 13.  0x37B is the
	 * usual control word with the zero divide exception unmasked.
	 */
	pid = fork();
	if (pid == 0) {
		signal(SIGFPE, fpcatch);
		caught = 0;
		fpdiv(1, 0, 0x37B);
		n = caught == 1 && caughtcode == 16;
		i = fpdiv(6, 3, 0x37B) == 2 && caught == 1;
		fpdiv(1, 0, 0x37B);
		exit(n | i << 1 | (caught == 2) << 2);
	}
	n = waitsec(pid, &status, 10);
	check(n == pid, "a 287 error does not leave the 287 busy");
	check((status & 0xFF) == 0 && (status & 1 << 8),
	    "it is SIGFPE, with code 16");
	check((status & 0xFF) == 0 && (status & 2 << 8),
	    "and the 287 works after it");
	check((status & 0xFF) == 0 && (status & 4 << 8),
	    "and the next error is caught too");
	pid = fork();
	if (pid == 0)
		exit(deep(0));
	wait4(pid, &status, 0, (char *)0);
	check((status & 0x7F) == SIGSEGV,
	    "a stack that runs out is a segmentation violation");
	pid = fork();
	if (pid == 0) {
		signal(SIGSEGV, skip);
		exit(deep(0));
	}
	wait4(pid, &status, 0, (char *)0);
	check((status & 0x7F) == SIGILL,
	    "and with no room on the stack for its handler, it dies");

	/* Many processes at once, more than there are slots. */
	for (i = 0; i < 12; i++) {
		pid = fork();
		if (pid == 0) {
			long sum = 0;
			int j, k;

			for (j = 0; j < 100; j++) {
				for (k = 0; k < 3000; k++)
					sum += k ^ i;
				if (i & 1)
					getpid();
			}
			exit(i + (sum == 100L * work(i) ? 0 : 100));
		}
		if (pid < 0)
			break;
	}
	check(i == 12, "fork twelve children");
	n = 0;
	for (i = 0; i < 12; i++) {
		pid = wait4(-1, &status, 0, (char *)0);
		if (pid > 0 && (status & 0xFF) == 0 && (status >> 8) < 12)
			n |= 1 << (status >> 8);
	}
	check(n == 0xFFF, "each computed the right thing and exited with its number");

	segments();
	hostile();
	nosender();
	hogs();
	disk();
	reopen();
	load();
	execload();

	printf("init: %d checks, %d failed\n", checks, failed);
	printf("@exit %02x\n", failed > 255 ? 255 : failed);
	flush();
	close(0);			/* the last close of the console */
	close(1);			/*   waits for what was written */
	close(2);			/*   to it to go out */
	sync();
	reboot(8);				/* RB_HALT */
	for (;;)
		;
}

/*
 * Make files until the root file system has no free inode for another.
 * open must then fail with ENOSPC.  On the first boot inode 1 is still
 * free at that point (run.sh), and the kernel must not search for ever
 * because of it.
 */
inodes()
{
	static char name[] = "/tmp/i000";
	int fd, n, i;

	for (n = 0; n < 1000; n++) {
		name[6] = '0' + n / 100;
		name[7] = '0' + n / 10 % 10;
		name[8] = '0' + n % 10;
		if ((fd = open(name, O_RDWR | O_CREAT, 0644)) < 0)
			break;
		close(fd);
	}
	check(n > 0 && n < 1000 && errno == ENOSPC,
	    "make files until no inode is free");
	check(unlink("/tmp/i000") == 0 &&
	    (fd = open("/tmp/i000", O_RDWR | O_CREAT, 0644)) >= 0,
	    "remove one, and there is room for another");
	close(fd);
	check(open(name, O_RDWR | O_CREAT, 0644) == -1 && errno == ENOSPC,
	    "but only for one");
	for (i = 0; i < n; i++) {
		name[6] = '0' + i / 100;
		name[7] = '0' + i / 10 % 10;
		name[8] = '0' + i % 10;
		if (unlink(name) != 0)
			break;
	}
	check(i == n, "remove them all");
}

long
work(i)
	int i;
{
	long sum = 0;
	int k;

	for (k = 0; k < 3000; k++)
		sum += k ^ i;
	return (sum);
}

/*
 * Recurse until the stack runs out.  The stack is at the bottom of the
 * data segment, so the stack pointer wraps past offset 0 to the top of
 * the segment, beyond the segment's end, and the processor faults.
 */
deep(n)
	int n;
{
	char buf[100];

	buf[0] = n;
	return (deep(n + 1) + buf[0]);
}

/*
 * Does a child that does this die of a segmentation violation?
 */
#define	FAULTS(what, said) { \
	if ((pid = fork()) == 0) { \
		what; \
		exit(0); \
	} \
	wait4(pid, &status, 0, (char *)0); \
	check((status & 0x7F) == SIGSEGV, said); \
}

/*
 * More segments than the program came with: segalloc, segsize and
 * segfree.
 */
segments()
{
	static char *av[] = { "child", "segment", 0, 0 };
	char __far *p, __far *q, __far *h, __far *r;
	char num[8], *np;
	unsigned k;
	int pid, status, i;

	p = segalloc(1000L);
	check(p != 0 && OFFOF(p) == 0 && (SELOF(p) & 7) == 7 &&
	    SELOF(p) != getds(), "ask for a segment more");
	for (k = 0; k < 1000 && p[k] == 0; k++)
		;
	check(k == 1000, "it is zero");
	for (k = 0; k < 1000; k++)
		p[k] = k * 3;
	/*
	 * (The 64K segment's first and last bytes are stored apart.  Side
	 * by side, the compiler would combine the two stores into one word
	 * store at offset 65535, which faults.)
	 */
	q = segalloc(65536L);
	q[65535U] = 'z';
	check(q != 0 && SELOF(q) != SELOF(p), "and another, of 64K");
	q[0] = 'a';
	check(segsize(p, 40000L) == 0, "the first grows");
	check(p[999] == (char)(999 * 3) && p[1000] == 0 && p[39999U] == 0,
	    "and keeps what it held");
	p[39999U] = 'e';
	check(q[0] == 'a' && q[65535U] == 'z', "the other is as it was");
	check(segsize(p, 600L) == 0 && segsize(p, 1500L) == 0,
	    "it shrinks and grows again");
	for (k = 600; k < 1500 && p[k] == 0; k++)
		;
	check(k == 1500 && p[599] == (char)(599 * 3),
	    "what was given back and taken again is zero");
	FAULTS(p[1500] = 1, "a store past its end is a segmentation violation");

	pid = fork();
	if (pid == 0) {
		if (p[10] != 30 || q[65535U] != 'z')
			exit(1);
		p[10] = 1;
		q[65535U] = 'y';
		exit(segfree(q) == 0 ? 5 : 2);
	}
	wait4(pid, &status, 0, (char *)0);
	check(status == (5 << 8) && p[10] == 30 && q[65535U] == 'z',
	    "a child has copies of them, and the parent still its own");

	/* A piece of three segments, whose selectors go up by eight. */
	h = segalloc(150000L);
	check(h != 0, "a piece of more than 64K");
	for (i = 0; i < 3; i++) {
		r = FARP(SELOF(h) + 8 * i, 0);
		r[0] = 'A' + i;
		r[18927] = 'a' + i;	/* the third segment has 18928 bytes */
	}
	r = FARP(SELOF(h) + 8, 65535U);
	check(h[0] == 'A' && h[18927] == 'a' && r[0] == 0 &&
	    FARP(SELOF(h) + 16, 0)[0] == 'C', "is segments one after another");
	FAULTS(FARP(SELOF(h) + 16, 18928)[0] = 1, "of which the last ends where the piece does");
	check(segsize(h, 70000L) == 0 && h[0] == 'A' &&
	    FARP(SELOF(h) + 8, 0)[0] == 'B', "it shrinks to two");
	FAULTS(FARP(SELOF(h) + 16, 0)[0] = 1, "and the third is gone");
	check(segsize(h, 200000L) == 0 && FARP(SELOF(h) + 24, 0)[0] == 0 &&
	    FARP(SELOF(h) + 8, 18927)[0] == 0 && h[18927] == 'a',
	    "and grows to four");
	r = segalloc(100L);
	check(r != 0 && SELOF(r) == SELOF(h) + 32, "the next is after it");
	check(segsize(h, 300000L) == -1 && errno == ENOMEM,
	    "so it cannot grow to five");

	check(segalloc(0L) == 0 && errno == EINVAL, "no segment of no size");
	check(segalloc(8L << 20) == 0 && errno == ENOMEM,
	    "nor of more than a process may have");
	check(segfree(FARP(getds(), 0)) == -1 && errno == EINVAL,
	    "the program's own data is not to be freed");
	check(segfree(p + 2) == -1 && errno == EINVAL,
	    "nor a segment by an address inside it");
	check(segfree(FARP(SELOF(h) + 8, 0)) == -1 && errno == EINVAL,
	    "nor a long piece from its middle");

	/* Another program has none of this program's segments. */
	np = num + sizeof (num) - 1;
	*np = 0;
	for (k = SELOF(p); k; k /= 10)
		*--np = '0' + k % 10;
	av[2] = np;
	pid = fork();
	if (pid == 0) {
		execve("/bin/child", av, environ);
		exit(1);
	}
	wait4(pid, &status, 0, (char *)0);
	check(status == (9 << 8), "a program the process executes has none of them");

	/*
	 * The selector of what is freed is likely still in ES, where
	 * the last use of the pointer left it.
	 */
	check(h[0] == 'A' && segfree(h) == 0, "free the long piece");
	check(segfree(h) == -1 && errno == EINVAL, "once");
	FAULTS(h[0] = 1, "what was freed is gone");
	FAULTS(FARP(SELOF(h) + 24, 0)[0] = 1, "all of it");
	check(r[0] == 0 && segfree(r) == 0 && segfree(q) == 0 &&
	    p[39999U - 39999U + 599] == (char)(599 * 3) && segfree(p) == 0,
	    "and the others");
	q = segalloc(2000L);
	check(SELOF(q) == SELOF(p) && q[599] == 0,
	    "a slot is used again, and what is in it is zero");
	segfree(q);

	/*
	 * A 386 or a later processor has two more segment registers, FS
	 * and GS, and each keeps the descriptor it was loaded with until
	 * it is loaded again.  The kernel must not leave a process one
	 * that still reaches memory the process has freed.  On a 286,
	 * loading either register is an illegal instruction, and there
	 * is nothing to check.
	 */
	pid = fork();
	if (pid == 0) {
		signal(SIGILL, skip);
		signal(SIGSEGV, skip);
		q = segalloc(100L);
		q[0] = 'F';
		caught = 0;
		loadfs(SELOF(q));
		if (caught == SIGILL)
			exit(6);
		loadgs(SELOF(q));
		segfree(q);
		caught = 0;
		peekfs();
		i = caught;
		caught = 0;
		peekgs();
		exit(i == SIGSEGV && caught == SIGSEGV ? 6 : 7);
	}
	wait4(pid, &status, 0, (char *)0);
	check(status == (6 << 8),
	    "on a 386, what was freed cannot be reached through FS or GS");
}

/*
 * Run the size bytes at m as a program, with the byte at off changed to
 * val.  A child writes them to a file and executes it.  Returns the
 * child's status: the error number of its execve, in the high byte, if
 * the kernel refused the file.
 */
runcopy(m, size, off, val)
	char *m;
	unsigned size, off;
	int val;
{
	static char *av[] = { "copy", 0 };
	int fd, pid, status;
	char old;

	old = m[off];
	m[off] = val;
	unlink("/tmp/copy");
	fd = open("/tmp/copy", O_WRONLY | O_CREAT | O_TRUNC, 0755);
	write(fd, m, size);
	close(fd);
	m[off] = old;
	pid = fork();
	if (pid == 0) {
		execve("/tmp/copy", av, environ);
		exit(errno);
	}
	if (waitsec(pid, &status, 10) != pid)
		return (-1);
	return (status);
}

/*
 * What no program has any business asking for.  Each child here asks
 * for something that must be refused, and the kernel must carry on
 * afterwards.  Each of these once let a program write on the kernel's
 * memory or run the kernel's code:
 *
 *	a signal trampoline that is not in the program's own code;
 *	the name of a socket that has none, asked for just after an
 *	    interface ioctl, which leaves behind a buffer that says it
 *	    holds 1024 bytes;
 *	a socket address longer than an address can be;
 *	a program file whose header gives a segment a size that is
 *	    negative as a long.
 */
#define	SIOCGIFFLAGS	0xC0206911L	/* _IOWR('i', 17, struct ifreq) */
#define	KCODE		0x80		/* the kernel's first code segment */
#define	NTRAMP		4
#define	COPYMAX		8192
#define	XSEG(m, n)	(24 + 12 * (((m)[n] & 0377) - 1))  /* its table entry */

hostile()
{
	static char *tramp[NTRAMP] = {
		"a signal trampoline in the kernel's code is an illegal instruction",
		"so is one there that claims the program's ring",
		"so is one in no segment",
		"so is one in the program's data",
	};
	struct ksigaction sa;
	struct sigcontext sc;
	unsigned sel[NTRAMP], size, dseg, eseg;
	char ifr[32], name[32], *m;
	int pid, status, i, n, s, len, sv[2], fd;

	sel[0] = KCODE;
	sel[1] = KCODE | 3;
	sel[2] = 0;
	sel[3] = getds();
	for (i = 0; i < NTRAMP; i++) {
		pid = fork();
		if (pid == 0) {
			sa.sa_handler = catch;
			sa.sa_seg = getcs();
			sa.sa_mask = 0;
			sa.sa_flags = 0;
			rawsigaction((unsigned)sigtramp, sel[i], SIGUSR1, &sa);
			kill(getpid(), SIGUSR1);
			exit(0);
		}
		n = waitsec(pid, &status, 10);
		check(n == pid && (status & 0x7F) == SIGILL, tramp[i]);
	}

	/*
	 * sigreturn with a context whose segments the program could not
	 * have loaded itself: the kernel's code, data as code, and code as
	 * the stack.
	 */
	pid = fork();
	if (pid == 0) {
		n = 0;
		for (i = 0; i < 3; i++) {
			sc.sc_onstack = 0;
			sc.sc_mask = 0;
			sc.sc_ip = 0;
			sc.sc_flags = 0x200;
			sc.sc_sp = getsp();
			sc.sc_cs = getcs();
			sc.sc_ss = sc.sc_ds = sc.sc_es = getds();
			if (i == 0)
				sc.sc_cs = KCODE;
			else if (i == 1)
				sc.sc_cs = getds();
			else
				sc.sc_ss = getcs();
			if (_sigreturn(&sc) == -1 && errno == EINVAL)
				n |= 1 << i;
		}
		exit(n);
	}
	n = waitsec(pid, &status, 10);
	check(n == pid && status == (7 << 8),
	    "sigreturn refuses segments that are not the program's to use");

	/* Sockets. */
	for (i = 0; i < sizeof (ifr); i++)
		ifr[i] = 0;
	ifr[0] = 'l';
	ifr[1] = 'o';
	ifr[2] = '0';
	pid = fork();
	if (pid == 0) {
		if ((s = socket(AF_INET, SOCK_DGRAM, 0)) < 0)
			exit(1);
		ioctl(s, SIOCGIFFLAGS, ifr);
		for (i = 0; i < sizeof (name); i++)
			name[i] = 'n';
		len = sizeof (name);
		if (getpeername(s, name, &len) != -1 || errno != ENOTCONN)
			exit(2);
		exit(len == sizeof (name) && name[0] == 'n' &&
		    name[31] == 'n' ? 0 : 3);
	}
	n = waitsec(pid, &status, 10);
	check(n == pid && status == 0,
	    "a socket that is not connected has no peer's name to give");
	if (status)
		printf("init: its status was %x\n", status);
	pid = fork();
	if (pid == 0) {
		if ((s = socket(AF_INET, SOCK_DGRAM, 0)) < 0 ||
		    socketpair(AF_UNIX, SOCK_STREAM, 0, sv) < 0)
			exit(1);
		ioctl(s, SIOCGIFFLAGS, ifr);
		len = sizeof (name);
		if (getsockname(sv[0], name, &len) != 0)
			exit(2);
		exit(len == 0 ? 0 : 3);
	}
	n = waitsec(pid, &status, 10);
	check(n == pid && status == 0,
	    "a socket that was given no name has a name of no length");
	if (status)
		printf("init: its status was %x\n", status);
	pid = fork();
	if (pid == 0) {
		if ((s = socket(AF_INET, SOCK_DGRAM, 0)) < 0)
			exit(1);
		m = sbrk(2000);
		exit(sendto(s, "x", 1, 0, m, 2000) == -1 && errno == EINVAL ?
		    0 : 2);
	}
	n = waitsec(pid, &status, 10);
	check(n == pid && status == 0,
	    "an address of 2000 bytes to send to is refused");
	if (status)
		printf("init: its status was %x\n", status);

	/*
	 * Program files.  The header is 24 bytes, and then 12 for each
	 * segment: its type, a word that is 0, its size in the file and
	 * its size in memory.  The header's words at 6 and 10 number the
	 * segment the program starts in and its data segment.
	 */
	m = sbrk(COPYMAX);
	fd = open("/bin/child", O_RDONLY, 0);
	size = read(fd, m, COPYMAX);
	close(fd);
	eseg = XSEG(m, 6);
	dseg = XSEG(m, 10);
	check(size > 48 && size < COPYMAX && runcopy(m, size, 0, m[0]) == 1 << 8,
	    "a copy of a program runs");
	check(runcopy(m, size, 4, 0) == ENOEXEC << 8,
	    "but not one with no segments");
	check(runcopy(m, size, 4, 32) == ENOEXEC << 8,
	    "nor with more than a process has");
	check(runcopy(m, size, 10, m[6]) == ENOEXEC << 8,
	    "nor with code for its data segment");
	check(runcopy(m, size, 14, 0) == ENOEXEC << 8,
	    "nor with its stack above its data");
	check(runcopy(m, size, dseg + 6, 1) == ENOEXEC << 8,
	    "nor with more of a segment in the file than in memory");
	check(runcopy(m, size, dseg + 10, 1) == ENOEXEC << 8,
	    "nor with a data segment of more than 64K");
	check(runcopy(m, size, eseg + 11, 0x80) == ENOEXEC << 8,
	    "nor with a code segment whose size is negative");
	check(runcopy(m, size, dseg + 11, 0x80) == ENOEXEC << 8,
	    "nor with a data segment whose size is negative");
	unlink("/tmp/copy");
	sbrk(-COPYMAX);
}

/*
 * A program that does not want the sender's address gives recvfrom two
 * null pointers.  The PDP-11's kernel read the address's length through
 * the null pointer, because address 0 is in a PDP-11 program's data.
 * Here a null pointer is in no segment.  The length is needed only when
 * there is somewhere to put the address.
 */
nosender()
{
	char got[8], name[32];
	int sv[2], n, len;

	if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) < 0 ||
	    write(sv[0], "hello", 5) != 5) {
		check(0, "a pair of sockets");
		return;
	}
	n = recvfrom(sv[1], got, sizeof (got), 0, name, (int *)0);
	check(n == -1 && errno == EFAULT,
	    "recvfrom with an address but no length for it is refused");
	n = recvfrom(sv[1], got, 2, 0, (char *)0, (int *)0);
	check(n == 2 && got[0] == 'h' && got[1] == 'e',
	    "recvfrom takes null pointers for the sender's address");
	if (n < 0)
		printf("init: its error was %d\n", errno);
	len = -1;
	n = recvfrom(sv[1], got, 1, 0, (char *)0, &len);
	check(n == 1 && len == -1,
	    "and with no address leaves the length as it was");
	len = sizeof (name);
	n = recvfrom(sv[1], got, 1, 0, name, &len);
	check(n == 1 && len == 0,
	    "and gives the length of an address it was asked for");
	close(sv[0]);
	close(sv[1]);
}

/*
 * More memory than the machine has: NHOG processes that each grow to
 * most of a full segment, fill it, and wait until all of them have, then
 * check that what they wrote is still there.  run.sh leaves the kernel
 * too little memory for them all, so some must be swapped out to let the
 * rest in, and back in to finish.
 */
#define	NHOG	24
#define	HOGSIZE	52000

hogs()
{
	int i, pid, status, gate[2], done[2];
	unsigned k;
	long n;
	char __far *m, c;

	pipe(gate);
	pipe(done);
	for (i = 0; i < NHOG; i++) {
		pid = fork();
		if (pid < 0)
			break;
		if (pid == 0) {
			close(gate[1]);
			close(done[0]);
			/* every other child in a segment it asks for */
			if (i & 1)
				m = segalloc((long)HOGSIZE);
			else if ((m = sbrk(HOGSIZE)) == (char *)-1)
				m = 0;
			if (m == 0) {
				/* the parent counts this one too */
				write(done[1], "x", 1);
				exit(101);
			}
			for (k = 0; k < HOGSIZE; k += 61)
				m[k] = k + i;
			write(done[1], "x", 1);
			read(gate[0], &c, 1);		/* until all are ready */
			for (k = 0; k < HOGSIZE; k += 61)
				if (m[k] != (char)(k + i))
					exit(102);
			exit(i);
		}
	}
	check(i == NHOG, "fork processes with more memory in all than there is");
	close(gate[0]);
	close(done[1]);
	for (k = 0; k < i; k++)
		read(done[0], &c, 1);
	for (k = 0; k < i; k++)
		write(gate[1], "g", 1);
	n = 0;
	for (k = 0; k < i; k++) {
		pid = wait4(-1, &status, 0, (char *)0);
		if (pid > 0 && (status & 0xFF) == 0 && (status >> 8) < NHOG)
			n |= 1L << (status >> 8);
		else
			printf("init: process %d ended with status %x\n", pid, status);
	}
	check(n == (1L << NHOG) - 1, "each still had its memory after being swapped");
	if (n != (1L << NHOG) - 1)
		printf("init: of %d, those that finished: %lx\n", i, n);
	close(gate[1]);
	close(done[0]);
}

/*
 * A drive that nothing has open, opened again while blocks for it are
 * still waiting to be written.  run.sh boots from the RAM disk with a
 * hard disk beside it, and names the hard disk's driver in
 * /etc/reopen.  The last close of a drive must wait until the blocks
 * written through it have reached the drive, because the next open
 * reads the drive's partition table and label again, and while it does
 * the driver has no partitions to place a block by.  Blocks that waited
 * across the open once went to the same block numbers of the whole
 * drive, over its first sectors.  run.sh checks those afterwards.
 */
#define	NREOPEN		6
#define	REOPENSIZE	24576		/* three commands' worth for sd */

reopen()
{
	static char blkd[] = "/dev/XX0d", rawd[] = "/dev/rXX0d";
	static char rawa[] = "/dev/rXX0a";
	char two[2], *m;
	int fd, i, n, bad;
	unsigned k;

	if ((fd = open("/etc/reopen", O_RDONLY, 0)) < 0)
		return;
	read(fd, two, 2);
	close(fd);
	blkd[5] = rawd[6] = rawa[6] = two[0];
	blkd[6] = rawd[7] = rawa[7] = two[1];
	m = sbrk(REOPENSIZE);
	bad = 0;
	for (i = 0; i < NREOPEN; i++) {
		for (k = 0; k < REOPENSIZE; k++)
			m[k] = k * 5 + (k >> 9) + i;
		fd = open(blkd, O_WRONLY, 0);
		n = write(fd, m, REOPENSIZE);
		close(fd);			/* the drive's last close */
		fd = open(rawa, O_RDONLY, 0);	/* reads the label again */
		close(fd);
		fd = open(rawd, O_RDONLY, 0);
		if (n != REOPENSIZE || read(fd, m, REOPENSIZE) != REOPENSIZE) {
			bad++;
			printf("init: round %d: wrote %d, descriptor %d, error %d\n",
			    i, n, fd, errno);
		}
		close(fd);
		for (k = 0; k < REOPENSIZE; k++)
			if (m[k] != (char)(k * 5 + (k >> 9) + i))
				break;
		if (k != REOPENSIZE) {
			bad++;
			printf("init: round %d: byte %u is %d\n", i, k, m[k]);
		}
	}
	check(fd >= 0 && bad == 0,
	    "blocks waiting at a drive's last close are written where they belong");
	sbrk(-REOPENSIZE);
}

/*
 * A process that forks while the swapper wants its memory.  run.sh
 * asks for this with the file /etc/load, on a machine with room for
 * about four of this process.  The process marks every 512 bytes of
 * its memory with a number, forks, and goes on to the next number.
 * Each child checks that all its memory has the one number it was made
 * with, then keeps the processor and its memory for a second or two.
 * More children are made than fit, so some wait on the swap device, the
 * swapper must put a process out to let each in, and a new child is
 * written to the swap device from its parent's memory.  The parent is
 * the process longest in memory, so the swapper picks the parent, some
 * of the time while the parent is writing a child.  The parent must
 * stay where it is until the child is written.  It once did not, and
 * the rest of the child was written from memory that by then held some
 * other process.
 *
 * The swapper puts a process out only for one that has waited two
 * seconds.  If the children ran for less than a second, memory would
 * come free before any had waited that long, and the parent would
 * never be put out.  Without the kernel's fix, about one child in a
 * hundred is wrong, so 240 are made.
 */
#define	NLOAD		240		/* children in all */
#define	LOADOUT		30		/* at once */
#define	LOADDATA	24000
#define	LOADSEG		56000

struct mark {
	char __far *m_mem;
	unsigned m_size;
} mark[2];

marks(g)
	int g;
{
	register int i;
	unsigned k;

	for (i = 0; i < 2; i++)
		for (k = 0; k < mark[i].m_size; k += 512)
			mark[i].m_mem[k] = g;
}

marked(g)
	int g;
{
	register int i;
	unsigned k;

	for (i = 0; i < 2; i++)
		for (k = 0; k < mark[i].m_size; k += 512)
			if (mark[i].m_mem[k] != (char)g)
				return (0);
	return (1);
}

load()
{
	long now[2], then;
	int fd, pid, status, made, out, bad, g;

	if ((fd = open("/etc/load", O_RDONLY, 0)) < 0)
		return;
	close(fd);
	pid = fork();
	if (pid == 0) {
		mark[0].m_mem = FARP(getds(), (unsigned)sbrk(LOADDATA));
		mark[0].m_size = LOADDATA;
		mark[1].m_mem = segalloc((long)LOADSEG);
		mark[1].m_size = LOADSEG;
		if (mark[1].m_mem == 0)
			exit(101);
		made = out = bad = 0;
		while (made < NLOAD || out) {
			if (made < NLOAD && out < LOADOUT) {
				g = made + 1;
				marks(g);
				pid = fork();
				if (pid == 0) {
					if (!marked(g))
						exit(1);
					gettimeofday(now, (char *)0);
					then = now[0] + 1;
					while (now[0] <= then)
						gettimeofday(now, (char *)0);
					exit(marked(g) ? 0 : 2);
				}
				if (pid > 0) {
					made++;
					out++;
				}
			}
			while ((pid = wait4(-1, &status, WNOHANG, (char *)0)) > 0) {
				out--;
				if (status) {
					bad++;
					printf("init: a child of the forking process ended with status %x\n",
					    status);
				}
			}
		}
		exit(bad > 100 ? 100 : bad);
	}
	fd = waitsec(pid, &status, 400);
	check(fd == pid && status == 0,
	    "each child of a process that forks under the swapper has its parent's memory");
	if (status)
		printf("init: the forking process ended with status %x\n", status);
}

/*
 * Processes that execute a program while the swapper wants their
 * memory.  run.sh asks for this with the file /etc/execload, on a
 * machine with room for about nine of these processes.  Each process
 * executes /bin/relay, which checks its arguments and at once executes
 * /bin/expand, as a shell's `gzip -dc` executes gzip, which at once
 * executes gunzip.  /bin/expand needs a larger data segment than
 * /bin/relay has.  It checks its arguments, takes more memory, marks
 * all its memory with the process's number, keeps the processor for a
 * second or two, and checks the marks and the arguments again
 * (relay.c).
 */
#define	NEXEC		200		/* processes in all */
#define	EXECOUT		20		/* at once */

execload()
{
	static char num[4];
	static char flag[] = "-dc";
	static char text[] =
	    "an argument with spaces, longer than the others by a good way";
	static char *av[] = { "relay", flag, num, text, "/bin/expand", 0 };
	static char *ev[] = { "HOME=/", "TERM=console", 0 };
	static int pids[EXECOUT], nums[EXECOUT];
	int fd, pid, status, made, out, bad, g, i;

	if ((fd = open("/etc/execload", O_RDONLY, 0)) < 0)
		return;
	close(fd);
	pid = fork();
	if (pid == 0) {
		made = out = bad = 0;
		while (made < NEXEC || out) {
			if (made < NEXEC && out < EXECOUT) {
				g = made + 1;
				num[0] = '0' + g / 100;
				num[1] = '0' + g / 10 % 10;
				num[2] = '0' + g % 10;
				pid = fork();
				if (pid == 0) {
					execve("/bin/relay", av, ev);
					exit(2);
				}
				if (pid > 0) {
					for (i = 0; pids[i]; i++)
						;
					pids[i] = pid;
					nums[i] = g;
					made++;
					out++;
				}
			}
			while ((pid = wait4(-1, &status, WNOHANG, (char *)0)) > 0) {
				for (i = 0; i < EXECOUT && pids[i] != pid; i++)
					;
				if (i == EXECOUT)
					continue;
				out--;
				pids[i] = 0;
				if (status) {
					bad++;
					if (bad <= 20)
						printf("init: process %d that executed a program ended with status %x\n",
						    nums[i], status);
				}
			}
		}
		exit(bad > 100 ? 100 : bad);
	}
	fd = waitsec(pid, &status, 900);
	check(fd == pid && status == 0,
	    "each process that executes a program under the swapper gets its arguments and keeps its memory");
	if (status)
		printf("init: the process that started them ended with status %x\n",
		    status);
}

/*
 * A hard disk.  run.sh boots the kernel again from a hard disk that
 * tools/mkdisk.py made, with this file system in partition a, the swap
 * area in b and nothing in d, and names the driver in the file
 * /etc/disk: "wd" or "sd".  "wd2" says the first drive has a second
 * drive beside it, with nothing on the second drive, not even a label.
 */
#define	DIOCGDINFO	0x40D86465L	/* _IOR('d', 101, struct disklabel) */
#define	DIOCSDINFO	0x80D86466L	/* _IOW('d', 102, struct disklabel) */
#define	PCDIOCRRPART	0x20006478L	/* _IO('d', 120), sys/i286at/pcdisk.h */
#define	RAWSIZE		20480		/* more than the drive moves at once */

struct label {				/* the end of a struct disklabel */
	long	d_magic;
	char	d_other[110];
	int	d_npartitions;
	int	d_bbsize, d_sbsize;
	struct {
		long	p_size, p_offset;
		int	p_fsize;
		char	p_fstype, p_frag;
	} d_partitions[8];
} label;

disk()
{
	int raw, blk, fd, i;
	unsigned k;
	long size, start, end;
	char *m;

	static char rawd[] = "/dev/rXX0d", blkd[] = "/dev/XX0d";
	static char raw1[] = "/dev/rXX1a", whole[] = "/dev/rXX0";
	static char last[] = "written by init on the second drive's last sector\n";
	char two[3];

	if ((fd = open("/etc/disk", O_RDONLY, 0)) < 0) {
		/* reopen's boots have a drive, which must stay closed here */
		if ((fd = open("/etc/reopen", O_RDONLY, 0)) >= 0) {
			close(fd);
			return;
		}
		check(open("/dev/rwd0d", O_RDWR, 0) == -1 && errno == ENXIO,
		    "there is no hard disk");
		check(open("/dev/rsd0d", O_RDWR, 0) == -1 && errno == ENXIO,
		    "and no SCSI adapter");
		return;
	}
	i = read(fd, two, 3);
	close(fd);
	rawd[6] = two[0];
	rawd[7] = two[1];
	blkd[5] = raw1[6] = whole[6] = rawd[6];
	blkd[6] = raw1[7] = whole[7] = rawd[7];
	raw = open(rawd, O_RDWR, 0);
	check(raw >= 0, "open a partition of the hard disk");
	check(ioctl(raw, DIOCGDINFO, &label) == 0 &&
	    label.d_magic == 0x82564557L && label.d_npartitions == 4,
	    "its label");
	check(label.d_partitions[1].p_fstype == 1 &&
	    label.d_partitions[0].p_offset == 0 &&
	    label.d_partitions[3].p_offset ==
	    label.d_partitions[0].p_size + label.d_partitions[1].p_size,
	    "the label's partitions are those the disk was made with");
	size = label.d_partitions[3].p_size << 9;
	start = label.d_partitions[3].p_offset;
	end = start + label.d_partitions[3].p_size;

	/*
	 * Directly between the disk and this process's memory (the raw
	 * device), from an odd address.  Then through the kernel's buffers
	 * (the block device).
	 */
	m = sbrk(2 * RAWSIZE + 2);
	for (k = 0; k < RAWSIZE; k++)
		m[1 + k] = k * 3 + (k >> 8);
	check(write(raw, m + 1, RAWSIZE) == RAWSIZE, "write 20K to it");
	check(lseek(raw, 0L, 0) == 0L &&
	    read(raw, m + RAWSIZE + 1, RAWSIZE) == RAWSIZE, "read it back");
	for (k = 0; k < RAWSIZE; k++)
		if (m[RAWSIZE + 1 + k] != (char)(k * 3 + (k >> 8)))
			break;
	check(k == RAWSIZE, "and it is what was written");
	blk = open(blkd, O_RDWR, 0);
	check(blk >= 0 && lseek(blk, 5120L, 0) == 5120L &&
	    read(blk, m + RAWSIZE + 1, 3000) == 3000,
	    "read the partition as a block device");
	for (k = 0; k < 3000; k++)
		if (m[RAWSIZE + 1 + k] !=
		    (char)((k + 5120) * 3 + ((k + 5120) >> 8)))
			break;
	check(k == 3000, "and find the same");
	check(read(raw, m, 100) == -1, "part of a sector is refused");
	check(lseek(raw, size - 512, 0) == size - 512 &&
	    read(raw, m, 1024) == 512,
	    "a read across the partition's end is cut short");
	check(read(raw, m, 512) == 0, "and one at its end is end of file");
	check(lseek(raw, size - 512, 0) == size - 512 &&
	    write(raw, m, 1024) == 512 && write(raw, m, 512) <= 0,
	    "writes there likewise");
	close(raw);
	close(blk);
	sbrk(-(2 * RAWSIZE + 2));

	/*
	 * The device for the whole drive, which fdisk uses.  Its first
	 * sector is the drive's, whatever the partition table there says.
	 * So if the table has a partition for the system (type B9), what
	 * was written to partition d is that much further on.  A file's
	 * offset is less than 2 GB.
	 */
	fd = open(whole, O_RDONLY, 0);
	check(fd >= 0 && ioctl(fd, DIOCGDINFO, &label) == 0 &&
	    label.d_magic == 0x82564557L, "open the whole drive");
	check(read(fd, buf, 512) == 512, "read its first sector");
	if (buf[510] == 0x55 && (buf[511] & 0377) == 0xaa)
		for (k = 446; k < 510; k += 16)
			if ((buf[k + 4] & 0377) == 0xb9) {
				size = (buf[k + 8] & 0377L) |
				    (buf[k + 9] & 0377L) << 8 |
				    (buf[k + 10] & 0377L) << 16 |
				    (buf[k + 11] & 0377L) << 24;
				start += size;
				end += size;
				break;
			}
	check(label.d_partitions[0].p_size >= end,
	    "the whole drive is as large as the label's partitions need");
	if (start < 4194304L) {
		check(lseek(fd, start << 9, 0) == start << 9 &&
		    read(fd, buf, 512) == 512,
		    "read partition d's first sector through the whole drive");
		for (k = 0; k < 512; k++)
			if (buf[k] != (char)(k * 3 + (k >> 8)))
				break;
		check(k == 512, "and it is what was written to partition d");
	}
	check(ioctl(fd, DIOCSDINFO, &label) == -1 && errno == EINVAL,
	    "the whole drive takes no label");
	/* The root is on the drive, so the kernel reads the table for this. */
	check(ioctl(fd, PCDIOCRRPART, (char *)0) == 0,
	    "the kernel uses the partition table that is on the drive");
	close(fd);
	if (i < 3)
		check(open(raw1, O_RDONLY, 0) == -1 && errno == ENXIO,
		    "there is no second drive");
	else {
		/*
		 * With no label, partition a is all of the drive.  run.sh
		 * finds this sector at the end of the drive's image.
		 */
		raw = open(raw1, O_RDWR, 0);
		check(raw >= 0 && ioctl(raw, DIOCGDINFO, &label) == 0,
		    "open the second drive");
		size = (label.d_partitions[0].p_size - 1) << 9;
		for (k = 0; k < 512; k++)
			buf[k] = k < sizeof (last) - 1 ? last[k] : 0;
		check(lseek(raw, size, 0) == size && write(raw, buf, 512) == 512,
		    "write its last sector");
		for (k = 0; k < 512; k++)
			buf[k] = 0;
		check(lseek(raw, size, 0) == size && read(raw, buf, 512) == 512 &&
		    buf[0] == last[0] && buf[sizeof (last) - 2] == '\n',
		    "read it back");
		close(raw);
	}

	/* A file big enough to need the second level of indirect blocks. */
	fd = open("/tmp/big", O_RDWR|O_CREAT|O_TRUNC, 0644);
	for (i = 0; i < 150; i++) {
		for (k = 0; k < sizeof (buf); k++)
			buf[k] = k * 5 + i;
		if (write(fd, buf, sizeof (buf)) != sizeof (buf))
			break;
	}
	check(i == 150, "write a file of 300K");
	sync();
	lseek(fd, 0L, 0);
	for (i = 0; i < 150; i++) {
		if (read(fd, buf, sizeof (buf)) != sizeof (buf))
			break;
		for (k = 0; k < sizeof (buf); k++)
			if (buf[k] != (char)(k * 5 + i))
				break;
		if (k != sizeof (buf))
			break;
	}
	check(i == 150, "read it back");
	close(fd);
	check(link("/tmp/big", "/tmp/kept") == 0 && unlink("/tmp/big") == 0,
	    "rename it");

	/* What run.sh looks for on the disk afterwards. */
	fd = open("/tmp/big2", O_RDWR|O_CREAT|O_TRUNC, 0644);
	for (i = 0; i < 140; i++)
		write(fd, buf, sizeof (buf));
	close(fd);
	check(unlink("/tmp/big2") == 0, "remove another like it");
	fd = open("/persist", O_RDWR|O_CREAT|O_TRUNC, 0644);
	check(write(fd, "written by init, to be found on the disk\n", 41) == 41,
	    "leave a file for later");
	close(fd);
}

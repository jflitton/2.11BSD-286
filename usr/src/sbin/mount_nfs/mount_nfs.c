/*
 * mount_nfs: mount a directory of an NFS server, and work for the kernel
 * as long as it is mounted.
 *
 * 2.11BSD's kernel has no room for NFS.  It gives each request for a file
 * in the directory to this program (nfs(4)), which asks the server with
 * NFS version 3 over TCP, and remembers files' attributes, names and data
 * so as not to ask for everything.  rpc.c has the calls, and nfs.c the
 * requests.  Options are NetBSD's, as far as they make sense here.
 */
#include "mount_nfs.h"
#include <sys/file.h>
#include <sys/mount.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <signal.h>
#include <stdio.h>
#include <syslog.h>
#include "mntopts.h"

static struct mntopt mopts[] = {
	MOPT_STDOPTS,
	MOPT_ASYNC,
	MOPT_SYNC,
	{ NULL }
};

static	int mntflags;
static	int bgrnd;			/* keep trying in the background */
static	u_short nfsport, mntport;	/* 0: ask portmap */
static	char *dirp;			/* the server's directory */
static	char spec[MNAMELEN];		/* host:/directory */

extern	char *optarg;
extern	int optind;
char	*index(), *rindex(), *strtok(), *malloc();
long	atol();

static
usage()
{
	fprintf(stderr,
	    "usage: mount_nfs [-bs] [-o options] host:/directory node\n");
	exit(1);
}

static u_short
number(opt, p, max)
	char *opt, *p;
	u_short max;
{
	long n = p ? atol(p) : 0;

	if (n <= 0 || n > max)
		errx(1, "-o %s: a number from 1 to %u must follow", opt, max);
	return (n);
}

/* mount(8) gives a mount's options together, NFS's with the others. */
static
options(list)
	char *list;
{
	register char *opt, *val;

	for (opt = strtok(list, ","); opt; opt = strtok((char *)0, ",")) {
		if (val = index(opt, '='))
			*val++ = '\0';
		if (strcmp(opt, "bg") == 0)
			bgrnd = 1;
		else if (strcmp(opt, "soft") == 0)
			soft = 1;
		else if (strcmp(opt, "port") == 0)
			nfsport = number(opt, val, 0xffff);
		else if (strcmp(opt, "mountport") == 0)
			mntport = number(opt, val, 0xffff);
		else if (strcmp(opt, "retrans") == 0)
			retrans = number(opt, val, 32767);
		else if (strcmp(opt, "timeo") == 0)	/* tenths of seconds */
			waitticks = (number(opt, val, 32767) - 1) / (10 * TICK) + 2;
		else if (strcmp(opt, "hard") && strcmp(opt, "intr") &&
		    strcmp(opt, "tcp") && strcmp(opt, "nfsv3"))
			mntopt(opt);
	}
}

/* A standard option.  getmntopts uses strtok, as options does, so not here. */
static
mntopt(opt)
	char *opt;
{
	register struct mntopt *m;
	int no = 0;

	if (opt[0] == 'n' && opt[1] == 'o') {
		no = 1;
		opt += 2;
	}
	for (m = mopts; m->m_option; m++)
		if (strcasecmp(opt, m->m_option) == 0) {
			if (no == m->m_inverse)
				mntflags |= m->m_flag;
			else
				mntflags &= ~m->m_flag;
			return;
		}
	errx(1, "-o %s%s: option not supported", no ? "no" : "", opt);
}

/* Say why there is no mount. */
static
fail(what, error)
	char *what;
	int error;
{
	if (daemonized)
		syslog(LOG_ERR, "%s: %s: %s", spec, what, strerror(error));
	else
		fprintf(stderr, "mount_nfs: %s: %s: %s\n", spec, what,
		    strerror(error));
	return (error);
}

/* Ask the server's portmap which port a program has. */
static
getport(prog, vers, what)
	u_long prog;
	int vers;
	char *what;
{
	register int error;
	u_short port;

	if (rpcconnect(PMAP_PORT) < 0)
		return (fail("portmap", errno), 0);
	rpcbegin(PMAP_PROG, PMAP_VERS, PMAP_GETPORT, &rootcred);
	putl(prog);
	putl((u_long)vers);
	putl((u_long)IPPROTO_TCP);
	putl(0L);
	rpcstart();
	if (error = rpcwait((char *)0, 0, 0))
		return (fail("portmap", error), 0);
	port = getl();
	if (port == 0)
		fail(what, EPROTONOSUPPORT);
	return (port);
}

/*
 * Call the server's mountd, for the handle of the directory, or to say
 * that it is not mounted any more.  Returns an errno.
 */
static
mountd(proc, fh, lenp)
	int proc;
	char *fh;
	int *lenp;
{
	register int error, n;
	int flavors;

	if (rpcconnect(mntport) < 0)
		return (fail("mountd", errno));
	rpcbegin(MNT_PROG, MNT_VERS, proc, &rootcred);
	putdata(dirp, strlen(dirp));
	rpcstart();
	if (error = rpcwait((char *)0, 0, 0))
		return (fail("mountd", error));
	if (proc != MNT_MNT)
		return (0);
	if (error = getl())
		return (fail("mountd", error < 100 ? error : EIO));
	n = getl();
	if (bad || n <= 0 || n > FHSIZE)
		return (fail("mountd", EIO));
	*lenp = n;
	bcopy(ip, fh, n);
	skip(n);
	if (bad)
		return (fail("mountd", EIO));
	/* the kinds of credentials it takes, if it says */
	if ((flavors = getl()) == 0)
		return (0);
	while (flavors-- > 0 && !bad)
		if (getl() == 1)
			return (0);
	return (fail("the server wants other credentials", EACCES));
}

/* Everything up to where the kernel can mount */
static
prepare()
{
	char fh[FHSIZE];
	int error, len;

	if (mntport == 0 && (mntport = getport(MNT_PROG, MNT_VERS,
	    "mountd version 3")) == 0)
		return (-1);
	if (nfsport == 0 && (nfsport = getport(NFS_PROG, NFS_VERS,
	    "NFS version 3")) == 0)
		return (-1);
	if (mountd(MNT_MNT, fh, &len))
		return (-1);
	if (rpcconnect(nfsport) < 0)
		return (fail("nfsd", errno));
	if (error = setroot(fh, len))
		return (fail("nfsd", error));
	return (0);
}

static
opendev()
{
	char name[16];
	register int i;

	for (i = 0; ; i++) {
		(void) sprintf(name, "/dev/nfs%d", i);
		if ((dev = open(name, O_RDWR)) >= 0)
			return (i);
		/* a system that was upgraded may not have the device file */
		if (errno == ENOENT && mknod(name, S_IFCHR | 0600,
		    makedev(NFSMAJOR, i)) == 0) {
			if ((dev = open(name, O_RDWR)) >= 0)
				return (i);
			if (errno == ENXIO) {
				(void) unlink(name);
				errno = ENXIO;
			}
		}
		if (errno == EBUSY)
			continue;
		if (i && (errno == ENXIO || errno == ENOENT)) {
			(void) sprintf(name, "/dev/nfs0-%d", i - 1);
			errno = EBUSY;
		}
		fail(name, errno);
		exit(1);
	}
}

/* Give the kernel the directory's attributes, and mount it. */
static
domount(node)
	char *node;
{
	struct iovec iov[2];
	char name[16];

	(void) sprintf(name, "/dev/nfs%d", opendev());
	iov[0].iov_base = (char *)&msg;
	iov[0].iov_len = sizeof (msg);
	iov[1].iov_base = spec;
	iov[1].iov_len = strlen(spec) + 1;
	if (writev(dev, iov, 2) < 0) {
		fail(name, errno);
		exit(1);
	}
	if (mount(name, node, mntflags) < 0) {
		fail(node, errno);
		exit(1);
	}
}

static
background()
{
	/*
	 * From now on, looking up a file can mean waiting for ourselves.  So
	 * syslog is to have what it needs before.
	 */
	tzset();
	openlog("mount_nfs", LOG_PID|LOG_NDELAY, LOG_DAEMON);
	timer(0);		/* a child does not have its parent's timer */
	if (daemon(0, 0) < 0)
		err(1, "fork");
	daemonized = 1;
	(void) signal(SIGHUP, SIG_IGN);
	(void) signal(SIGINT, SIG_IGN);
	(void) signal(SIGQUIT, SIG_IGN);
	(void) signal(SIGTERM, SIG_IGN);
	(void) signal(SIGPIPE, SIG_IGN);
	(void) signal(SIGTSTP, SIG_IGN);
}

main(argc, argv)
	int argc;
	char **argv;
{
	register struct hostent *hp;
	register int c;
	char *node;

	while ((c = getopt(argc, argv, "bo:s")) != EOF)
		switch (c) {
		case 'b':
			bgrnd = 1;
			break;
		case 'o':
			options(optarg);
			break;
		case 's':
			soft = 1;
			break;
		default:
			usage();
		}
	argv += optind;
	if (argc - optind != 2)
		usage();
	if (strlen(argv[0]) >= sizeof (spec))
		errx(1, "%s: name too long", argv[0]);
	(void) strcpy(spec, argv[0]);
	node = argv[1];
	hostp = malloc(strlen(spec) + 1);
	(void) strcpy(hostp, spec);
	if ((dirp = index(hostp, ':')) == 0 || dirp[1] != '/')
		usage();
	*dirp++ = '\0';
	server.sin_family = AF_INET;
	server.sin_addr.s_addr = inet_addr(hostp);
	if (server.sin_addr.s_addr == (u_long)-1) {
		if ((hp = gethostbyname(hostp)) == 0)
			errx(1, "%s: unknown host", hostp);
		bcopy(hp->h_addr, (char *)&server.sin_addr, hp->h_length);
	}
	for (c = 1; c < NGROUPS; c++)
		rootcred.c_groups[c] = NOGROUP;
	(void) signal(SIGPIPE, SIG_IGN);

	if (prepare() != 0) {
		if (!bgrnd)
			exit(1);
		fprintf(stderr, "mount_nfs: %s: trying in the background\n",
		    spec);
		background();
		daemonized = 0;
		do
			nap(60);
		while (prepare() != 0);
		daemonized = 1;
		domount(node);
	} else {
		domount(node);
		background();
	}
	work();
	exit(0);
}

/* Do what the kernel wants until the directory is unmounted. */
static
work()
{
	register int n;

	for (;;) {
		n = read(dev, (char *)&msg, sizeof (msg));
		if (n == sizeof (msg))
			serve();
		else if (n < 0 && errno == EINTR)
			tick();
		else
			break;
	}
	if (n < 0) {
		syslog(LOG_ERR, "%s: /dev/nfs: %m", spec);
		exit(1);
	}
	/* mountd keeps a list of who has what mounted, for showmount */
	(void) close(dev);
	soft = 1;
	retrans = 1;
	(void) mountd(MNT_UMNT, (char *)0, (int *)0);
}

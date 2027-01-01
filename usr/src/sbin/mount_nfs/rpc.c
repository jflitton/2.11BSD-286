/*
 * mount_nfs: remote procedure calls (RFC 5531) over a TCP connection, and
 * the external data representation (RFC 4506) of their arguments and
 * results.
 *
 * One call is outstanding at a time.  rpcbegin starts its arguments, putl
 * and the others add to them, and rpcstart sends it.  rpcwait waits for
 * the reply, after which getl and the others take the results.  The
 * arguments stay until then, and the call is sent again if the connection
 * breaks or no reply comes: a server closes a connection that is not used,
 * and a server that restarts knows nothing of the old one.
 */
#include "mount_nfs.h"
#include <sys/time.h>
#include <signal.h>
#include <stdio.h>
#include <syslog.h>

#define	OBUF	1200			/* longest arguments, without data */
#define	IBUF	512			/* longest results, without data */

char	*op, *odata, *ip, *hostp;
u_short	odlen, bulkcnt;
int	bad, resent, soft, daemonized;
int	retrans = 3;
int	waitticks = 60 / TICK + 1;
int	ticks;
struct	sockaddr_in server;

static	char obuf[OBUF], ibuf[IBUF], sbuf[IBUF];
static	char *iend, *sp;
static	u_short scnt;			/* bytes at sp, read and not used */
static	u_long frag;			/* bytes left of the record's fragment */
static	int lastfrag;
static	int sock = -1;
static	int sent;			/* the call has been sent */
static	int startticks;
static	u_long xid;
static	int down;			/* said that the server is not responding */
static	char zeros[4];
static	char myname[MAXHOSTNAMELEN];

/*ARGSUSED*/
static void
ontick(sig)
	int sig;
{
	ticks++;
}

/*
 * A signal every TICK seconds, which ends a read that waits.  It runs
 * while a call is outstanding, and while data waits to be written.  Else a
 * read can wait for days, and the process can be swapped out.
 */
timer(on)
	int on;
{
	static int ison;
	struct itimerval it;
	struct sigvec sv;

	if (on == ison)
		return;
	if (on) {
		bzero((char *)&sv, sizeof (sv));
		sv.sv_handler = ontick;
		sv.sv_flags = SV_INTERRUPT;
		(void) sigvec(SIGALRM, &sv, (struct sigvec *)0);
	}
	timerclear(&it.it_value);
	it.it_value.tv_sec = on ? TICK : 0;
	it.it_interval = it.it_value;
	(void) setitimer(ITIMER_REAL, &it, (struct itimerval *)0);
	ison = on;
}

nap(seconds)
	int seconds;
{
	struct timeval tv;

	tv.tv_sec = seconds;
	tv.tv_usec = 0;
	(void) select(0, (fd_set *)0, (fd_set *)0, (fd_set *)0, &tv);
}

rpcclose()
{
	if (sock >= 0)
		(void) close(sock);
	sock = -1;
	sent = 0;
}

/* Connect to a port of the server, from one that only root can use. */
rpcconnect(port)
	u_short port;
{
	int lport = IPPORT_RESERVED - 1;
	int on = 1;

	rpcclose();
	server.sin_port = htons(port);
	timer(0);
	for (;;) {
		if ((sock = rresvport(&lport)) < 0)
			return (-1);
		if (connect(sock, (struct sockaddr *)&server,
		    sizeof (server)) == 0)
			break;
		(void) close(sock);
		sock = -1;
		if (errno != EADDRINUSE)
			return (-1);
		lport--;
	}
	/* the end of a call must not wait for the rest's acknowledgement */
	(void) setsockopt(sock, IPPROTO_TCP, 1 /* TCP_NODELAY */, (char *)&on,
	    sizeof (on));
	scnt = 0;
	return (0);
}

/* Arguments */
putl(l)
	u_long l;
{
	*(u_long *)op = htonl(l);
	op += 4;
}

/* Opaque data of variable length: a name, or a file's handle */
putdata(p, n)
	char *p;
	u_short n;
{
	putl((u_long)n);
	bcopy(p, op, n);
	op += n;
	while (n++ & 3)
		*op++ = 0;
}

rpcbegin(prog, vers, proc, cr)
	u_long prog;
	int vers, proc;
	register struct cred *cr;
{
	char *lenp;
	register int i;

	if (xid == 0) {
		xid = time((long *)0) ^ ((long)getpid() << 16);
		(void) gethostname(myname, sizeof (myname) - 1);
	}
	op = obuf + 4;			/* the record's length goes first */
	putl(++xid);
	putl(0L);			/* a call */
	putl(2L);			/* RPC version */
	putl(prog);
	putl((u_long)vers);
	putl((u_long)proc);
	putl(1L);			/* AUTH_UNIX */
	lenp = op;
	op += 4;
	putl(0L);
	putdata(myname, strlen(myname));
	putl((u_long)cr->c_uid);
	putl((u_long)cr->c_groups[0]);
	for (i = 1; i < NGROUPS && cr->c_groups[i] != (gid_t)NOGROUP; i++)
		;
	putl((u_long)(i - 1));
	for (i = 1; i < NGROUPS && cr->c_groups[i] != (gid_t)NOGROUP; i++)
		putl((u_long)cr->c_groups[i]);
	*(u_long *)lenp = htonl((u_long)(op - lenp - 4));
	putl(0L);			/* no verifier */
	putl(0L);
	odata = 0;
	odlen = 0;
	resent = 0;
}

/* A signal ended a wait.  Has it been long enough? */
static
late()
{
	if (errno != EINTR)
		return (1);
	if (ticks - startticks < waitticks)
		return (0);
	errno = ETIMEDOUT;
	return (1);
}

static
xmit()
{
	struct iovec iov[3];
	register struct iovec *v;
	register int n;
	u_short pad;

	pad = -odlen & 3;
	*(u_long *)obuf = htonl(0x80000000L |
	    ((u_long)(op - obuf - 4) + odlen + pad));
	iov[0].iov_base = obuf;
	iov[0].iov_len = op - obuf;
	iov[1].iov_base = odata;
	iov[1].iov_len = odlen;
	iov[2].iov_base = zeros;
	iov[2].iov_len = pad;
	timer(1);
	startticks = ticks;
	for (v = iov; v < &iov[3]; ) {
		if (v->iov_len == 0) {
			v++;
			continue;
		}
		n = writev(sock, v, (int)(&iov[3] - v));
		if (n < 0) {
			if (late())
				return (-1);
			continue;
		}
		for (; n; v++) {
			if (n < v->iov_len) {
				v->iov_base += n;
				v->iov_len -= n;
				break;
			}
			n -= v->iov_len;
		}
	}
	return (0);
}

/* Read n bytes of the connection */
static
sread(p, n)
	register char *p;
	register u_short n;
{
	register int k;

	while (n) {
		if (k = scnt) {
			if ((u_short)k > n)
				k = n;
			bcopy(sp, p, k);
			sp += k;
			scnt -= k;
		} else {
			if (n >= sizeof (sbuf))
				k = read(sock, p, n);
			else {
				k = read(sock, sbuf, sizeof (sbuf));
				sp = sbuf;
				if (k > 0) {
					scnt = k;
					continue;
				}
			}
			if (k <= 0) {
				if (k == 0)
					errno = ECONNRESET;
				if (late())
					return (-1);
				continue;
			}
		}
		p += k;
		n -= k;
	}
	return (0);
}

/* Read up to n bytes of the reply.  Fewer are its end. */
static
rread(p, n)
	char *p;
	u_short n;
{
	u_short got = 0, k;
	u_long mark;

	while (n) {
		if (frag == 0) {
			if (lastfrag)
				break;
			if (sread((char *)&mark, 4) < 0)
				return (-1);
			mark = ntohl(mark);
			lastfrag = (mark & 0x80000000L) != 0;
			frag = mark & 0x7fffffffL;
			continue;
		}
		k = frag < n ? (u_short)frag : n;
		if (sread(p + got, k) < 0)
			return (-1);
		got += k;
		n -= k;
		frag -= k;
	}
	return (got);
}

/* Results */
long
getl()
{
	register char *p = ip;

	if (p + 4 > iend) {
		bad = 1;
		return (0);
	}
	ip = p + 4;
	return (ntohl(*(u_long *)p));
}

skip(n)
	u_short n;
{
	n = n + 3 & ~3;
	if (n > iend - ip) {
		bad = 1;
		n = iend - ip;
	}
	ip += n;
}

/*
 * Receive the reply.  Results longer than ibuf hold data, of at most max
 * bytes, that goes to bulk.  It begins bulkskip bytes after the file's
 * attributes.
 */
static
receive(bulk, max, bulkskip, status)
	char *bulk;
	u_short max;
	int bulkskip;
	int *status;
{
	register int n;
	register char *p;
	char junk[32];

	*status = 0;
	bad = 0;
	bulkcnt = 0;
	frag = 0;
	lastfrag = 0;
	if ((n = rread(ibuf, sizeof (ibuf))) < 0)
		return (-1);
	ip = ibuf;
	iend = ibuf + n;
	if (getl() != xid || getl() != 1) {
		errno = ECONNRESET;	/* not our reply: begin again */
		return (-1);
	}
	if (getl()) {
		*status = EACCES;	/* it does not want our credentials */
		goto drain;
	}
	(void) getl();			/* the verifier, and its length */
	skip((u_short)getl());
	if (getl() || bad) {
		*status = EPROTONOSUPPORT;
		goto drain;
	}
	if (bulk && iend - ip > 8 && *(long *)ip == 0) {
		p = ip + 8 + bulkskip;
		if (*(long *)(ip + 4))
			p += 84;	/* the attributes */
		if (p <= iend) {
			bulkcnt = iend - p;
			if (bulkcnt > max)
				bulkcnt = max;
			bcopy(p, bulk, bulkcnt);
			iend = p;
			n = rread(bulk + bulkcnt, max - bulkcnt);
			if (n < 0)
				return (-1);
			bulkcnt += n;
		}
	}
drain:
	while ((n = rread(junk, sizeof (junk))) > 0)
		;
	return (n);
}

static
say(what)
	char *what;
{
	if (daemonized)
		syslog(LOG_NOTICE, "%s: %s", hostp, what);
	else
		fprintf(stderr, "mount_nfs: %s: %s\n", hostp, what);
}

rpcstart()
{
	sent = sock >= 0 && xmit() == 0;
}

/*
 * Wait for the reply, for as long as it takes unless the mount is soft.
 * Returns an errno if there are no results.  The arguments are receive's.
 */
rpcwait(bulk, max, bulkskip)
	char *bulk;
	u_short max;
	int bulkskip;
{
	register int tries = 0;
	int status, refused = 0;

	for (;;) {
		if (sent && receive(bulk, max, bulkskip, &status) == 0)
			break;
		/*
		 * At first this is most often only a connection that the
		 * server has closed.
		 */
		if (sock >= 0) {
			if (sent)
				resent = 1;
			if (errno == ETIMEDOUT)
				tries++;
			rpcclose();
		} else if (refused)
			tries++;
		if (tries && !daemonized)
			return (errno);
		if (tries && !down) {
			down = 1;
			say("not responding");
		}
		if (tries && soft && tries >= retrans)
			return (ETIMEDOUT);
		if (tries)
			nap(tries > 6 ? 30 : 5);
		if (rpcconnect(ntohs(server.sin_port)) == 0)
			rpcstart();
		else
			refused = 1;
	}
	if (down) {
		down = 0;
		say("is alive again");
	}
	return (status);
}

/* The same call again, as a new one. */
rpcagain()
{
	*(u_long *)(obuf + 4) = htonl(++xid);
	rpcstart();
}

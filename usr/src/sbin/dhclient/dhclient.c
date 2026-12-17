/*
 * Public Domain.
 */

#if	!defined(lint) && defined(DOSCCS)
static char sccsid[] = "@(#)dhclient.c	1.0 (2.11BSD) 2026/12/16";
#endif

/*
 * dhclient [ -1 ] [ -h hostname ] interface
 *
 * Ask the network's DHCP server for this machine's address, and keep
 * the address for as long as the server's lease of it is renewed
 * (RFC 2131).  The server is most often the network's router.
 *
 * dhclient gives the Ethernet interface the address and network mask
 * the server names, makes the router the server names the default
 * route, and writes the name servers to /etc/resolv.conf.  If the
 * machine has a name (hostname(1), or -h where there is no hostname
 * yet, as on the install diskette), dhclient tells the server the name,
 * and gives the name's line in /etc/hosts the address.
 *
 * It waits WAIT seconds for an address and then carries on in the
 * background, where it renews the lease before the lease runs out.
 * Its exit status is 0 if the interface has an address by then.  If
 * not, it keeps asking in the background, unless -1 was given.
 * /etc/netstart runs it when /etc/rc.conf has address=dhcp.
 *
 * This is not upstream's: 2.11BSD has no DHCP.  There is no stdio here,
 * so that the program fits on the install diskette.
 */
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <sys/time.h>
#include <sys/file.h>
#include <net/if.h>
#include <net/route.h>
#include <netinet/in.h>
#include <signal.h>
#include <errno.h>

#define	WAIT	30		/* seconds in the foreground */
#define	RESOLV	"/etc/resolv.conf"
#define	HOSTS	"/etc/hosts"
#define	NDNS	3		/* the resolver reads no more */

#define	DISCOVER 1		/* message types, option 53 */
#define	OFFER	2
#define	REQUEST	3
#define	ACK	5
#define	NAK	6

#define	BROADCAST 0xffffffffL
#define	FOREVER	0xffffffffL	/* a lease with no end */

/* A BOOTP message, with DHCP's options where BOOTP had vendor data. */
struct dhcp {
	u_char	op, htype, hlen, hops;
	u_long	xid;
	u_short	secs, flags;
	u_long	ciaddr, yiaddr, siaddr, giaddr;
	u_char	chaddr[16];
	char	sname[64];
	char	file[128];
	u_char	cookie[4];
	u_char	opts[312];
} out, in;

u_char	cookie[4] = { 99, 130, 83, 99 };

/*
 * A lease: what a server lets us use, and for how long.  Addresses are
 * in network order, times in seconds from when the lease was given.
 */
struct lease {
	u_long	addr, mask, router, server;
	u_long	dns[NDNS];
	int	ndns;
	char	domain[64];
	u_long	time, t1, t2;
} new, offer, cur;		/* just read; chosen; in use */

extern int errno;
int	s;			/* the socket, UDP port 68 */
char	*ifname;
u_char	mac[6];
char	host[64];		/* this machine's name, and */
int	shortlen;		/* how much of it comes before a dot */
u_long	xid;
long	began;			/* when this request for an address began */
int	fg = 1;			/* still in the foreground */
int	once;			/* -1 */
int	renewing;		/* renewing cur's lease */
char	buf[2048];
char	*eol = "\n";		/* how a line of say's ends */

char	*ntoa(), *utoa(), *add();
u_char	*build();
u_long	getlong(), ifaddr();
void	nop();

main(argc, argv)
	int argc;
	char **argv;
{
	register u_char *o;
	register int t, n;
	int bound, wait, spent, on = 1;
	char *name = 0;
	long now;

	while (argc > 2 && argv[1][0] == '-') {
		if (strcmp(argv[1], "-1") == 0)
			once = 1;
		else if (strcmp(argv[1], "-h") == 0 && argc > 3) {
			name = argv[2];
			argc--, argv++;
		} else
			break;
		argc--, argv++;
	}
	if (argc != 2 || argv[1][0] == '-') {
		say("usage: dhclient [-1] [-h hostname] interface", "", "",
		    "");
		exit(1);
	}
	ifname = argv[1];
	if (getuid())
		fatal("only root can set its address");
	if ((s = socket(AF_INET, SOCK_DGRAM, 0)) < 0)
		fatal("no network in this kernel");
	if (hwaddr() < 0)
		fatal("not an Ethernet interface");
	if (setsockopt(s, SOL_SOCKET, SO_BROADCAST, (char *)&on,
	    sizeof on) < 0)
		fatal("can't broadcast");
	/*
	 * A second dhclient can't have the port.  With no address on any
	 * interface, as on the install diskette, nobody can: try again
	 * once this interface has 0.0.0.0.
	 */
	bound = port();
	if (bound < 0 && errno == EADDRINUSE) {
		if (ifaddr() == 0)
			fatal("already running, with no address yet");
		say(ifname, " ", ntoa(ifaddr()), ", already running");
		exit(0);
	}
	if (name)
		strncpy(host, name, sizeof host - 1);
	else if (gethostname(host, sizeof host - 1) < 0)
		host[0] = 0;
	while (host[shortlen] && host[shortlen] != '.')
		shortlen++;
	signal(SIGALRM, nop);
	time(&now);
	xid = now ^ (u_long)getpid() << 16 ^ (u_long)mac[3] << 24 ^
	    (u_long)mac[4] << 8 ^ mac[5];

	spent = 0;
	for (;;) {
		/*
		 * No address: ask every server, as 0.0.0.0, and take the
		 * first offer.
		 */
		release();
		if (bound < 0 && (bound = port()) < 0)
			fatal("can't have the DHCP client's port");
		xid++;
		time(&began);
		renewing = 0;
		wait = 2;
		for (;;) {
			o = build(DISCOVER);
			xmit(o, BROADCAST);
			if (await(wait, 1 << OFFER))
				break;
			spent += wait;
			if (fg && spent >= WAIT)
				background(1);
			if (wait < 64)
				wait <<= 1;
		}
		/*
		 * Ask for what that server offered, where every server
		 * hears which one was chosen.
		 */
		offer = new;
		for (n = 0; n < 3; n++) {
			o = build(REQUEST);
			*o++ = 50; *o++ = 4;
			bcopy((char *)&offer.addr, (char *)o, 4); o += 4;
			*o++ = 54; *o++ = 4;
			bcopy((char *)&offer.server, (char *)o, 4); o += 4;
			xmit(o, BROADCAST);
			if (t = await(4, 1 << ACK | 1 << NAK))
				break;
			spent += 4;
		}
		if (t != ACK) {
			/* Refused, or no answer.  Not at once again. */
			nap(10L);
			spent += 10;
			if (fg && spent >= WAIT)
				background(1);
			continue;
		}
		configure();
		if (fg)
			background(0);
		while (hold())
			;
		say(ifname, " ", ntoa(cur.addr), ": lease lost");
	}
}

/*
 * Keep cur's address until it is time to renew the lease, and renew it.
 * Half way through the lease (t1), ask the server that gave it.  From
 * t2 on, ask every server.  Return 1 with the lease renewed, or 0 when
 * a server refused or the lease ran out: the address is no longer ours.
 * The waits count seconds down (alarm), so setting the system's clock
 * does not change them.
 */
hold()
{
	register u_char *o;
	register int t;
	u_long at, step;

	hear(0);
	if (cur.time == FOREVER)
		for (;;)
			nap(86400L);
	nap((long)cur.t1);
	at = cur.t1;
	hear(1);
	renewing = 1;
	xid++;
	time(&began);
	while (at < cur.time) {
		o = build(REQUEST);
		if (at < cur.t2)
			xmit(o, cur.server);
		else {
			/*
			 * Every server.  Without a route of its own the
			 * kernel sends 255.255.255.255 to the router alone,
			 * as any address not on this network.
			 */
			route(SIOCADDRT, BROADCAST, cur.addr, RTF_HOST);
			xmit(o, BROADCAST);
			route(SIOCDELRT, BROADCAST, cur.addr, RTF_HOST);
		}
		if (t = await(8, 1 << ACK | 1 << NAK)) {
			if (t == NAK || new.addr != cur.addr)
				return (0);
			configure();
			return (1);
		}
		/*
		 * Again after half of what is left, a minute at least,
		 * of which the wait for the answer was 8 seconds.
		 */
		step = ((at < cur.t2 ? cur.t2 : cur.time) - at) / 2;
		if (step < 60)
			step = 60;
		if (step > cur.time - at)
			step = cur.time - at;
		if (step > 8)
			nap((long)step - 8);
		at += step;
	}
	return (0);
}

/*
 * Servers broadcast their answers to other machines too, and port 68
 * gets them all.  While we ask nothing the socket keeps none: what a
 * socket keeps is the network's memory, of which the kernel has little.
 */
hear(on)
	int on;
{
	int size = on ? 2048 : 0;

	(void) setsockopt(s, SOL_SOCKET, SO_RCVBUF, (char *)&size,
	    sizeof size);
	if (!on)
		drain();
}

/*
 * Start a message of the given type in out, and return where its next
 * option goes.
 */
u_char *
build(type)
	int type;
{
	register u_char *o;
	long now;

	bzero((char *)&out, sizeof out);
	out.op = 1;				/* from a client */
	out.htype = 1;				/* Ethernet */
	out.hlen = 6;
	out.xid = xid;
	time(&now);
	now -= began;
	out.secs = htons(now < 0 || now > 65535L ? 0 : (u_short)now);
	bcopy((char *)mac, (char *)out.chaddr, 6);
	bcopy((char *)cookie, (char *)out.cookie, 4);
	if (renewing)
		out.ciaddr = cur.addr;
	else
		/* We can't yet be sent to: broadcast the answer. */
		out.flags = htons(0x8000);
	o = out.opts;
	*o++ = 53; *o++ = 1; *o++ = type;
	if (shortlen) {				/* our name */
		*o++ = 12; *o++ = shortlen;
		bcopy(host, (char *)o, shortlen);
		o += shortlen;
	}
	/* We want the mask, router, name servers, domain and renewal times. */
	*o++ = 55; *o++ = 6;
	*o++ = 1; *o++ = 3; *o++ = 6; *o++ = 15; *o++ = 58; *o++ = 59;
	return (o);
}

/* End the options at o and send the message to a server, or to all. */
xmit(o, to)
	register u_char *o;
	u_long to;
{
	struct sockaddr_in sin;
	register int len;

	*o++ = 255;
	len = o - (u_char *)&out;
	if (len < 300)				/* BOOTP's least */
		len = 300;
	bzero((char *)&sin, sizeof sin);
	sin.sin_family = AF_INET;
	sin.sin_port = htons(67);
	sin.sin_addr.s_addr = to;
	(void) sendto(s, (char *)&out, len, 0, (struct sockaddr *)&sin,
	    sizeof sin);
}

/*
 * Wait up to secs seconds for an answer to out of one of the types in
 * the mask types.  Return its type, with the lease it gives in new, or 0.
 */
await(secs, types)
	int secs, types;
{
	struct timeval tv;
	fd_set rd;
	long end, now;
	register int n, t;

	time(&now);
	end = now + secs;
	for (;;) {
		time(&now);
		/* Nor wait longer if the clock was set meanwhile. */
		if (now >= end || end - now > secs)
			return (0);
		tv.tv_sec = end - now;
		tv.tv_usec = 0;
		FD_ZERO(&rd);
		FD_SET(s, &rd);
		n = select(s + 1, &rd, (fd_set *)0, (fd_set *)0, &tv);
		if (n < 0 && errno == EINTR)
			continue;
		if (n <= 0)
			return (0);
		n = recv(s, (char *)&in, sizeof in, 0);
		if (n < (int)(in.opts - (u_char *)&in) || in.op != 2 ||
		    in.xid != out.xid || bcmp((char *)in.chaddr,
		    (char *)mac, 6) || bcmp((char *)in.cookie,
		    (char *)cookie, 4))
			continue;
		t = parse((u_char *)&in + n);
		if (t < 16 && types & 1 << t &&
		    (t == NAK || new.addr && new.server))
			return (t);
	}
}

/* Throw away what the socket has kept. */
drain()
{
	struct timeval tv;
	fd_set rd;

	for (;;) {
		tv.tv_sec = tv.tv_usec = 0;
		FD_ZERO(&rd);
		FD_SET(s, &rd);
		if (select(s + 1, &rd, (fd_set *)0, (fd_set *)0, &tv) <= 0)
			return;
		(void) recv(s, (char *)&in, sizeof in, 0);
	}
}

/*
 * Read the options of the message in in, which end before e, into new.
 * Return the message's type.
 */
parse(e)
	register u_char *e;
{
	register u_char *o;
	register int len;
	int type = 0;

	bzero((char *)&new, sizeof new);
	new.addr = in.yiaddr;
	for (o = in.opts; o < e && *o != 255; o += len) {
		if (*o == 0) {			/* padding */
			len = 1;
			continue;
		}
		if (o + 2 > e || o + 2 + o[1] > e)
			break;
		len = o[1];
		o += 2;
		switch (o[-2]) {
		case 53:
			if (len >= 1)
				type = *o;
			break;
		case 1:
			if (len >= 4)
				bcopy((char *)o, (char *)&new.mask, 4);
			break;
		case 3:				/* the first router */
			if (len >= 4)
				bcopy((char *)o, (char *)&new.router, 4);
			break;
		case 6:
			new.ndns = len / 4;
			if (new.ndns > NDNS)
				new.ndns = NDNS;
			bcopy((char *)o, (char *)new.dns, new.ndns * 4);
			break;
		case 15:
			if (len < sizeof new.domain && goodname(o, len))
				bcopy((char *)o, new.domain, len);
			break;
		case 51:
			if (len >= 4)
				new.time = getlong(o);
			break;
		case 54:
			if (len >= 4)
				bcopy((char *)o, (char *)&new.server, 4);
			break;
		case 58:
			if (len >= 4)
				new.t1 = getlong(o);
			break;
		case 59:
			if (len >= 4)
				new.t2 = getlong(o);
			break;
		}
	}
	/* The times RFC 2131 gives, for a server that named none. */
	if (new.time == 0)
		new.time = 3600;
	if (new.time != FOREVER) {
		if (new.t2 == 0 || new.t2 >= new.time)
			new.t2 = new.time / 8 * 7;
		if (new.t1 == 0 || new.t1 >= new.t2)
			new.t1 = new.time / 2;
	}
	return (type);
}

u_long
getlong(o)
	register u_char *o;
{
	u_long v;

	bcopy((char *)o, (char *)&v, 4);
	return (ntohl(v));
}

/*
 * A domain goes into /etc/resolv.conf: letters, digits, - and . only,
 * with any byte of zero at its end left off.
 */
goodname(o, len)
	register u_char *o;
	register int len;
{
	if (len == 0)
		return (0);
	for (; len > 0; o++, len--) {
		if (*o == 0 && len == 1)
			break;
		if (!(*o >= 'a' && *o <= 'z' || *o >= 'A' && *o <= 'Z' ||
		    *o >= '0' && *o <= '9' || *o == '-' || *o == '.'))
			return (0);
	}
	return (1);
}

/*
 * No address: the interface is up as 0.0.0.0, and what it sends to
 * 255.255.255.255 goes out so addressed (the kernel sends a broadcast
 * to the interface's own broadcast address).  Our default route goes.
 */
release()
{
	if (cur.router)
		route(SIOCDELRT, 0L, cur.router, RTF_GATEWAY);
	bzero((char *)&cur, sizeof cur);
	if (setif(SIOCSIFADDR, 0L) < 0)
		fatal("can't set its address");
	(void) setif(SIOCSIFBRDADDR, BROADCAST);
}

/*
 * A server has given the lease in new: use it.  When a lease is
 * renewed, only what the server changed is set again.
 */
configure()
{
	register u_char *a = (u_char *)&new.addr;
	int first = new.addr != cur.addr;

	if (new.mask == 0)		/* the mask of the address's class */
		new.mask = htonl(*a < 128 ? 0xff000000L : *a < 192 ?
		    0xffff0000L : 0xffffff00L);
	if (first || new.mask != cur.mask) {
		(void) setif(SIOCSIFNETMASK, new.mask);
		if (setif(SIOCSIFADDR, new.addr) < 0)
			fatal("can't set its address");
	}
	if (new.router != cur.router) {
		if (cur.router)
			route(SIOCDELRT, 0L, cur.router, RTF_GATEWAY);
		if (new.router)
			route(SIOCADDRT, 0L, new.router, RTF_GATEWAY);
	}
	cur = new;
	if (cur.ndns)
		resolv();
	if (host[0])
		hosts();
	if (first)
		say(ifname, " ", ntoa(cur.addr), "");
}

setif(cmd, addr)
	u_long cmd, addr;
{
	struct ifreq ifr;
	register struct sockaddr_in *sin = (struct sockaddr_in *)&ifr.ifr_addr;

	bzero((char *)&ifr, sizeof ifr);
	strncpy(ifr.ifr_name, ifname, sizeof ifr.ifr_name - 1);
	sin->sin_family = AF_INET;
	sin->sin_addr.s_addr = addr;
	return (ioctl(s, cmd, (caddr_t)&ifr));
}

/* The interface's address now, 0 if it has none. */
u_long
ifaddr()
{
	struct ifreq ifr;

	bzero((char *)&ifr, sizeof ifr);
	strncpy(ifr.ifr_name, ifname, sizeof ifr.ifr_name - 1);
	if (ioctl(s, SIOCGIFADDR, (caddr_t)&ifr) < 0)
		return (0);
	return (((struct sockaddr_in *)&ifr.ifr_addr)->sin_addr.s_addr);
}

/* The interface's Ethernet address, which the server knows us by. */
hwaddr()
{
	struct ifreq ifr;

	bzero((char *)&ifr, sizeof ifr);
	strncpy(ifr.ifr_name, ifname, sizeof ifr.ifr_name - 1);
	if (ioctl(s, SIOCGIFHWADDR, (caddr_t)&ifr) < 0)
		return (-1);
	bcopy(ifr.ifr_addr.sa_data, (char *)mac, 6);
	return (0);
}

/*
 * Add or delete a route: with RTF_GATEWAY, to dst by way of the router
 * at by, where dst 0 is the default route; with RTF_HOST, to the host
 * dst on the network of the interface whose address is by.
 */
route(cmd, dst, by, flags)
	u_long cmd, dst, by;
	int flags;
{
	struct rtentry rt;

	bzero((char *)&rt, sizeof rt);
	rt.rt_dst.sa_family = AF_INET;
	((struct sockaddr_in *)&rt.rt_dst)->sin_addr.s_addr = dst;
	rt.rt_gateway.sa_family = AF_INET;
	((struct sockaddr_in *)&rt.rt_gateway)->sin_addr.s_addr = by;
	rt.rt_flags = RTF_UP | flags;
	(void) ioctl(s, cmd, (caddr_t)&rt);
}

/* Take the DHCP client's port, 68. */
port()
{
	struct sockaddr_in sin;

	bzero((char *)&sin, sizeof sin);
	sin.sin_family = AF_INET;
	sin.sin_port = htons(68);
	return (bind(s, (struct sockaddr *)&sin, sizeof sin));
}

/*
 * /etc/resolv.conf: the domain the server named, or else the one in
 * this machine's name, and the name servers.
 */
resolv()
{
	register char *p = buf;
	register int i;

	if (cur.domain[0])
		p = add(add(add(p, "domain "), cur.domain), "\n");
	else if (host[shortlen])
		p = add(add(add(p, "domain "), host + shortlen + 1), "\n");
	for (i = 0; i < cur.ndns; i++)
		p = add(add(add(p, "nameserver "), ntoa(cur.dns[i])), "\n");
	put(RESOLV, buf, p - buf);
}

/*
 * /etc/hosts: the line with this machine's name gets the address, so
 * that the name gives the address others reach the machine at (talk(1)
 * sends it).  netsetup(8) wrote the line, with 127.0.0.1.  localhost's
 * own line is never changed.  A file with no such line, or too long
 * for buf, is left alone.
 */
hosts()
{
	register char *p, *q, *e;
	char *line;
	int fd, n;

	if ((fd = open(HOSTS, O_RDONLY)) < 0)
		return;
	n = read(fd, buf, sizeof buf);
	close(fd);
	if (n <= 0 || n >= sizeof buf - 40 || buf[n - 1] != '\n')
		return;
	e = buf + n;
	for (line = buf; line < e; line = q + 1) {
		for (q = line; *q != '\n'; q++)
			;
		/* The names follow the address. */
		for (p = line; p < q && *p != ' ' && *p != '\t'; p++)
			;
		if (*line == '#' || !named(p, q, host) ||
		    named(p, q, "localhost"))
			continue;
		/* Put the address where the old one was. */
		n = strlen(ntoa(cur.addr)) - (p - line);
		if (n)
			move(p, p + n, e - p);
		bcopy(ntoa(cur.addr), line, p + n - line);
		put(HOSTS, buf, e + n - buf);
		return;
	}
}

/* Is name one of the words from p up to q? */
named(p, q, name)
	register char *p, *q;
	char *name;
{
	register int n = strlen(name);

	while (p < q) {
		if (*p == ' ' || *p == '\t') {
			p++;
			continue;
		}
		if (*p == '#')
			break;
		if (q - p >= n && strncmp(p, name, n) == 0 && (p + n == q ||
		    p[n] == ' ' || p[n] == '\t'))
			return (1);
		while (p < q && *p != ' ' && *p != '\t')
			p++;
	}
	return (0);
}

/* Copy n bytes, which may overlap. */
move(from, to, n)
	register char *from, *to;
	register int n;
{
	if (to < from)
		while (n-- > 0)
			*to++ = *from++;
	else
		while (n-- > 0)
			to[n] = from[n];
}

/* Write the file again with these n bytes.  Not if it is the same. */
put(name, text, n)
	char *name, *text;
	int n;
{
	static char was[sizeof buf];
	register int fd, m;

	if ((fd = open(name, O_RDONLY)) >= 0) {
		m = read(fd, was, sizeof was);
		close(fd);
		if (m == n && bcmp(was, text, n) == 0)
			return;
	}
	if ((fd = open(name, O_WRONLY | O_CREAT | O_TRUNC, 0644)) < 0 ||
	    write(fd, text, n) != n)
		say("can't write ", name, "", "");
	if (fd >= 0)
		close(fd);
}

char *
add(p, str)
	register char *p, *str;
{
	while (*p = *str++)
		p++;
	return (p);
}

/*
 * Leave the foreground.  The parent's exit status says whether the
 * interface has its address.  The child carries on, with the console
 * to say what happens later, and no terminal to be signalled from.
 * Without an address and with -1, nothing carries on.
 */
background(failed)
	int failed;
{
	register int fd;

	if (failed)
		say(ifname, ": no DHCP server answered", once ? "" :
		    "; still asking", "");
	if (failed && once)
		exit(1);
	switch (fork()) {
	case -1:
		fatal("can't fork");
	case 0:
		break;
	default:
		_exit(failed);
	}
	fg = 0;
	if ((fd = open("/dev/tty", O_RDWR)) >= 0) {
		(void) ioctl(fd, TIOCNOTTY, (char *)0);
		close(fd);
	}
	(void) setpgrp(0, getpid());
	(void) chdir("/");
	if ((fd = open("/dev/null", O_RDWR)) >= 0) {
		(void) dup2(fd, 0);
		(void) dup2(fd, 1);
		if (fd > 1)
			close(fd);
	}
	/*
	 * While getty waits for a name the console does not add a
	 * carriage return to a new line: say's lines end with both.
	 */
	if ((fd = open("/dev/console", O_WRONLY)) >= 0) {
		(void) dup2(fd, 2);
		if (fd > 2)
			close(fd);
		eol = "\r\n";
	}
}

/* Sleep secs seconds, as counted down, not by the system's clock. */
nap(secs)
	long secs;
{
	register unsigned n;

	while (secs > 0) {
		n = secs > 3600 ? 3600 : secs;
		alarm(n);
		pause();
		secs -= n;
	}
}

/* SIGALRM ends a pause. */
void
nop(sig)
	int sig;
{
}

/* An address in network order, as dotted decimal.  Four at a time. */
char *
ntoa(addr)
	u_long addr;
{
	static char text[4][16];
	static int next;
	register u_char *a = (u_char *)&addr;
	register char *p;
	char *r;
	int i;

	r = p = text[next++ & 3];
	for (i = 0; i < 4; i++) {
		if (i)
			*p++ = '.';
		p = add(p, utoa((u_long)a[i]));
	}
	return (r);
}

char *
utoa(v)
	u_long v;
{
	static char text[12];
	register char *p = text + sizeof text - 1;

	do
		*--p = '0' + v % 10;
	while (v /= 10);
	return (p);
}

/* A line on the standard error output, or the console. */
say(a, b, c, d)
	char *a, *b, *c, *d;
{
	char line[160];

	(void) add(add(add(add(add(add(line, "dhclient: "), a), b), c), d),
	    eol);
	(void) write(2, line, strlen(line));
}

fatal(why)
	char *why;
{
	say(ifname, ": ", why, "");
	exit(1);
}

/*	$OpenBSD: svc_tcp.c,v 1.43 2022/12/27 17:10:06 jmc Exp $ */

/*
 * Copyright (c) 2010, Oracle America, Inc.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 *     * Redistributions of source code must retain the above copyright
 *       notice, this list of conditions and the following disclaimer.
 *     * Redistributions in binary form must reproduce the above
 *       copyright notice, this list of conditions and the following
 *       disclaimer in the documentation and/or other materials
 *       provided with the distribution.
 *     * Neither the name of the "Oracle America, Inc." nor the names of its
 *       contributors may be used to endorse or promote products derived
 *       from this software without specific prior written permission.
 *
 *   THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 *   "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 *   LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS
 *   FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE
 *   COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT,
 *   INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 *   DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE
 *   GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 *   INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
 *   WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
 *   NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 *   OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

/*
 * svc_tcp.c, Server side for TCP/IP based RPC. 
 *
 * Actually implements two flavors of transporter -
 * a tcp rendezvouser (a listener and connection establisher)
 * and a record/tcp stream.
 *
 * 80286: OpenBSD gives each connection two buffers, and reads and writes
 * records through xdr_rec.c a piece at a time.  A server here does one
 * request at a time, so all the connections share one buffer for the
 * request and one for the reply.  A record is read whole, and a reply goes
 * out with one write.  The sockets do not block, and a client that stops
 * in the middle of a record loses its connection after WAIT_IDLE seconds.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <rpc/rpc.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <errno.h>

#include <netinet/tcp.h>

int	__xprt_register(SVCXPRT *);

#define	WAIT_IDLE	10	/* seconds without a byte */
#define	WAIT_TOTAL	60	/* seconds for a record or a reply */
#define	MAXCONN		8	/* connections; a process has NOFILE files */

/*
 * Ops vector for TCP/IP based rpc service handle
 */
static bool_t		svctcp_recv(SVCXPRT *xprt, struct rpc_msg *msg);
static enum xprt_stat	svctcp_stat(SVCXPRT *xprt);
static bool_t		svctcp_getargs(SVCXPRT *xprt, xdrproc_t xdr_args,
			    caddr_t args_ptr);
static bool_t		svctcp_reply(SVCXPRT *xprt, struct rpc_msg *msg);
static bool_t		svctcp_freeargs(SVCXPRT *xprt, xdrproc_t xdr_args,
			    caddr_t args_ptr);
static void		svctcp_destroy(SVCXPRT *xprt);

static const struct xp_ops svctcp_op = {
	svctcp_recv,
	svctcp_stat,
	svctcp_getargs,
	svctcp_reply,
	svctcp_freeargs,
	svctcp_destroy
};

/*
 * Ops vector for TCP/IP rendezvous handler.  svc_getreqset calls only
 * these three for it.
 */
static bool_t		rendezvous_request(SVCXPRT *xprt, struct rpc_msg *);
static enum xprt_stat	rendezvous_stat(SVCXPRT *xprt);

static const struct xp_ops svctcp_rendezvous_op = {
	rendezvous_request,
	rendezvous_stat,
	NULL,
	NULL,
	NULL,
	svctcp_destroy
};

static int readtcp(SVCXPRT *xprt, caddr_t buf, u_int len);
static int writetcp(SVCXPRT *xprt, caddr_t buf, u_int len);
static SVCXPRT *makefd_xprt(int fd);

struct tcp_conn {  /* kept in xprt->xp_p1 */
	enum xprt_stat strm_stat;
	u_long x_id;
	u_long used;		/* when the last request came, for dropping */
	SVCXPRT *next;
};
#define	conn(xprt)	((struct tcp_conn *)(xprt)->xp_p1)

static SVCXPRT *conns;		/* the connections */
static int nconns;
static u_long requests;		/* counts up, as the time for `used' */

char *svctcp_inbuf;
static char *outbuf;
static u_int insize, outsize;
static XDR xdrs;		/* the request or the reply in progress */
static time_t deadline;		/* when to give up on it */

/*
 * Usage:
 *	xprt = svctcp_create(sock, send_buf_size, recv_buf_size);
 *
 * Creates, registers, and returns a (rpc) tcp based transporter.
 * Once *xprt is initialized, it is registered as a transporter
 * see (svc.h, xprt_register).  This routine returns
 * a NULL if a problem occurred.
 *
 * If sock<0 then a socket is created, else sock is used.
 * If the socket, sock is not bound to a port then svctcp_create
 * binds it to an arbitrary port.  The routine then starts a tcp
 * listener on the socket's associated port.  In any (successful) case,
 * xprt->xp_sock is the registered socket number and xprt->xp_port is the
 * associated port number.
 *
 * 80286: send_buf_size and recv_buf_size are the longest reply and the
 * longest request.  The first call sets them for the whole process.
 */
SVCXPRT *
svctcp_create(int sock, u_int sendsize, u_int recvsize)
{
	bool_t madesock = FALSE;
	SVCXPRT *xprt;
	struct sockaddr_in addr;
	int len = sizeof(struct sockaddr_in);
	int on = 1;

	if (svctcp_inbuf == NULL) {
		if ((svctcp_inbuf = mem_alloc(recvsize)) == NULL)
			return (NULL);
		if ((outbuf = mem_alloc(sendsize)) == NULL) {
			mem_free(svctcp_inbuf, recvsize);
			svctcp_inbuf = NULL;
			return (NULL);
		}
		insize = recvsize;
		outsize = sendsize;
	}
	if (sock == RPC_ANYSOCK) {
		if ((sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP)) == -1)
			return (NULL);
		madesock = TRUE;
		memset(&addr, 0, sizeof (addr));
		addr.sin_family = AF_INET;
		(void)bind(sock, (struct sockaddr *)&addr, len);
	}
	if (getsockname(sock, (struct sockaddr *)&addr, &len) == -1 ||
	    listen(sock, 5) != 0 || ioctl(sock, FIONBIO, (char *)&on) == -1)
		goto bad;
	xprt = (SVCXPRT *)mem_alloc(sizeof(SVCXPRT));
	if (xprt == NULL)
		goto bad;
	xprt->xp_p2 = NULL;
	xprt->xp_p1 = NULL;
	xprt->xp_verf = _null_auth;
	xprt->xp_ops = &svctcp_rendezvous_op;
	xprt->xp_port = ntohs(addr.sin_port);
	xprt->xp_sock = sock;
	if (__xprt_register(xprt) == 0) {
		mem_free((caddr_t)xprt, sizeof(SVCXPRT));
		goto bad;
	}
	return (xprt);
bad:
	if (madesock)
		(void)close(sock);
	return (NULL);
}

static SVCXPRT *
makefd_xprt(int fd)
{
	SVCXPRT *xprt;
	struct tcp_conn *cd;
 
	xprt = (SVCXPRT *)mem_alloc(sizeof(SVCXPRT));
	if (xprt == NULL)
		return (NULL);
	cd = (struct tcp_conn *)mem_alloc(sizeof(struct tcp_conn));
	if (cd == NULL) {
		mem_free((char *) xprt, sizeof(SVCXPRT));
		return (NULL);
	}
	cd->strm_stat = XPRT_IDLE;
	cd->used = requests;
	xprt->xp_p2 = NULL;
	xprt->xp_p1 = (caddr_t)cd;
	xprt->xp_verf = _null_auth;
	xprt->xp_addrlen = 0;
	xprt->xp_ops = &svctcp_op;  /* truly deals with calls */
	xprt->xp_port = 0;  /* this is a connection, not a rendezvouser */
	xprt->xp_sock = fd;
	if (__xprt_register(xprt) == 0) {
		mem_free((caddr_t)xprt, sizeof(SVCXPRT));
		mem_free((caddr_t)cd, sizeof(struct tcp_conn));
		return (NULL);
	}
	cd->next = conns;
	conns = xprt;
	nconns++;
	return (xprt);
}

static bool_t
rendezvous_request(SVCXPRT *xprt, struct rpc_msg *ignored)
{
	int sock;
	struct sockaddr_in addr;
	int len;
	char opts[44];
	int on = 1;
	SVCXPRT *p, *oldest;

	do {
		len = sizeof(struct sockaddr_in);
		sock = accept(xprt->xp_sock, (struct sockaddr *)&addr, &len);
	} while (sock == -1 && errno == EINTR);
	if (sock == -1) {
		/*
		 * 80286: with no file left for it, the connection would stay
		 * in the queue and select would return at once, for ever.
		 * Close the one that has been idle the longest.
		 */
		if (errno != EMFILE && errno != ENFILE)
			return (FALSE);
	} else {
		/*
		 * XXX careful for ftp bounce attacks. If discovered, close
		 * the socket and look for another connection.  A connection
		 * with IP options can say that it is from any address.
		 */
		len = sizeof(opts);
		if (addr.sin_port == htons(20) ||
		    (getsockopt(sock, IPPROTO_IP, IP_OPTIONS, opts,
		    &len) == 0 && len != 0) ||
		    ioctl(sock, FIONBIO, (char *)&on) == -1) {
			close(sock);
			return (FALSE);
		}
		(void)setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, (char *)&on,
		    sizeof on);
		(void)setsockopt(sock, SOL_SOCKET, SO_KEEPALIVE, (char *)&on,
		    sizeof on);
		/*
		 * make a new transporter (re-uses xprt)
		 */
		if ((xprt = makefd_xprt(sock)) == NULL) {
			close(sock);
			return (FALSE);
		}
		xprt->xp_raddr = addr;
		xprt->xp_addrlen = sizeof(struct sockaddr_in);
		if (nconns <= MAXCONN)
			return (FALSE);
	}

	oldest = NULL;
	for (p = conns; p != NULL; p = conn(p)->next)
		if (p != xprt &&
		    (oldest == NULL || conn(p)->used <= conn(oldest)->used))
			oldest = p;
	if (oldest != NULL)
		SVC_DESTROY(oldest);
	return (FALSE); /* there is never an rpc msg to be processed */
}

static enum xprt_stat
rendezvous_stat(SVCXPRT *xprt)
{

	return (XPRT_IDLE);
}

static void
svctcp_destroy(SVCXPRT *xprt)
{
	struct tcp_conn *cd = conn(xprt);
	SVCXPRT **pp;
	struct linger l;

	xprt_unregister(xprt);
	if (cd != NULL) {
		/* an actual connection socket */
		for (pp = &conns; *pp != NULL; pp = &conn(*pp)->next)
			if (*pp == xprt) {
				*pp = cd->next;
				nconns--;
				break;
			}
		if (cd->strm_stat == XPRT_DIED) {
			/* do not keep what the client does not take */
			l.l_onoff = 1;
			l.l_linger = 0;
			(void)setsockopt(xprt->xp_sock, SOL_SOCKET, SO_LINGER,
			    (char *)&l, sizeof l);
		}
		mem_free((caddr_t)cd, sizeof(struct tcp_conn));
	}
	if (xprt->xp_sock != -1)
		(void)close(xprt->xp_sock);
	mem_free((caddr_t)xprt, sizeof(SVCXPRT));
}

/*
 * Wait until the socket can be read or written.  Return 0 if it takes too
 * long.
 */
static int
waittcp(int sock, int writing)
{
	struct timeval tv;
	fd_set fds;
	time_t now;
	int n;

	now = time((time_t *)NULL);
	if (deadline == 0)
		deadline = now + WAIT_TOTAL;
	do {
		if (now > deadline)
			return (0);
		FD_ZERO(&fds);
		FD_SET(sock, &fds);
		tv.tv_sec = WAIT_IDLE;
		tv.tv_usec = 0;
		if (writing)
			n = select(sock + 1, NULL, &fds, NULL, &tv);
		else
			n = select(sock + 1, &fds, NULL, NULL, &tv);
		now = time((time_t *)NULL);
	} while (n == -1 && errno == EINTR);
	return (n > 0);
}

/*
 * reads data from the tcp connection.
 * any error is fatal and the connection is closed.
 * (And a read of zero bytes is a half closed stream => error.)
 */
static int
readtcp(SVCXPRT *xprt, caddr_t buf, u_int len)
{
	int i;

	while (len > 0) {
		i = read(xprt->xp_sock, buf, len);
		if (i > 0) {
			buf += i;
			len -= i;
		} else if (i == 0 || (errno != EINTR &&
		    (errno != EWOULDBLOCK || !waittcp(xprt->xp_sock, 0)))) {
			conn(xprt)->strm_stat = XPRT_DIED;
			return (0);
		}
	}
	return (1);
}

/*
 * writes data to the tcp connection.
 * Any error is fatal and the connection is closed.
 */
static int
writetcp(SVCXPRT *xprt, caddr_t buf, u_int len)
{
	int i;

	while (len > 0) {
		i = write(xprt->xp_sock, buf, len);
		if (i > 0) {
			buf += i;
			len -= i;
		} else if (i == 0 || (errno != EINTR &&
		    (errno != EWOULDBLOCK || !waittcp(xprt->xp_sock, 1)))) {
			conn(xprt)->strm_stat = XPRT_DIED;
			return (0);
		}
	}
	return (1);
}

static enum xprt_stat
svctcp_stat(SVCXPRT *xprt)
{

	return (conn(xprt)->strm_stat);
}

/*
 * Read one record, which may come in several fragments.  Each has its
 * length before it, with the top bit set in the last one's.
 */
static bool_t
svctcp_recv(SVCXPRT *xprt, struct rpc_msg *msg)
{
	struct tcp_conn *cd = conn(xprt);
	u_int have = 0;
	u_long mark, len;

	cd->used = ++requests;
	deadline = 0;
	do {
		if (!readtcp(xprt, (caddr_t)&mark, sizeof mark))
			return (FALSE);
		mark = ntohl(mark);
		len = mark & 0x7fffffffL;
		if (len == 0 || len > insize - have) {
			cd->strm_stat = XPRT_DIED;
			return (FALSE);
		}
		if (!readtcp(xprt, svctcp_inbuf + have, (u_int)len))
			return (FALSE);
		have += (u_int)len;
	} while ((mark & 0x80000000L) == 0);

	xdrmem_create(&xdrs, svctcp_inbuf, have, XDR_DECODE);
	if (xdr_callmsg(&xdrs, msg)) {
		cd->x_id = msg->rm_xid;
		return (TRUE);
	}
	cd->strm_stat = XPRT_DIED;	/* XXX */
	return (FALSE);
}

static bool_t
svctcp_getargs(SVCXPRT *xprt, xdrproc_t xdr_args, caddr_t args_ptr)
{

	return ((*xdr_args)(&xdrs, args_ptr));
}

static bool_t
svctcp_freeargs(SVCXPRT *xprt, xdrproc_t xdr_args, caddr_t args_ptr)
{

	xdrs.x_op = XDR_FREE;
	return ((*xdr_args)(&xdrs, args_ptr));
}

/*
 * Returns FALSE, with nothing sent, if the reply does not fit.
 */
static bool_t
svctcp_reply(SVCXPRT *xprt, struct rpc_msg *msg)
{
	u_int len;

	xdrmem_create(&xdrs, outbuf + sizeof (long), outsize - sizeof (long),
	    XDR_ENCODE);
	msg->rm_xid = conn(xprt)->x_id;
	if (!xdr_replymsg(&xdrs, msg))
		return (FALSE);
	len = XDR_GETPOS(&xdrs);
	*(long *)outbuf = htonl(0x80000000L | len);
	deadline = 0;
	(void)writetcp(xprt, outbuf, len + sizeof (long));
	return (TRUE);
}

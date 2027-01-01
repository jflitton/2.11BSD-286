/*	$OpenBSD: pmap_clnt.c,v 1.19 2015/09/13 15:36:56 guenther Exp $ */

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
 * pmap_clnt.c
 * Client interface to pmap rpc service.
 *
 * 80286: OpenBSD's calls the port mapper through its library for clients.
 * These two calls are all that a server needs of that, so they send the
 * message and read the answer themselves.
 */

#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/socket.h>
#include <rpc/rpc.h>
#include <rpc/pmap_prot.h>
#include <rpc/pmap_clnt.h>

#define	PMAPMSGSIZE	100	/* more than either message has */
#define	TRIES		3
#define	WAIT		2	/* seconds */

/*
 * Call the port mapper on this machine, and return its answer, or FALSE if
 * there is none.
 */
static bool_t
pmap_call(u_long proc, struct pmap *parms)
{
	struct sockaddr_in addr;
	char buf[PMAPMSGSIZE], ans[PMAPMSGSIZE];
	struct rpc_msg msg;
	struct timeval tv;
	fd_set fds;
	XDR xdrs;
	bool_t rslt = FALSE;
	int sock, len, n, tries, port;

	if ((sock = socket(AF_INET, SOCK_DGRAM, 0)) == -1)
		return (FALSE);
	memset(&addr, 0, sizeof addr);
	addr.sin_family = AF_INET;
	addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	/* the port mapper lets only root's ports have one below 1024 */
	for (port = IPPORT_RESERVED - 1; port > IPPORT_RESERVED / 2; port--) {
		addr.sin_port = htons(port);
		if (bind(sock, (struct sockaddr *)&addr, sizeof addr) == 0 ||
		    errno != EADDRINUSE)
			break;
	}
	addr.sin_port = htons(PMAPPORT);
	if (connect(sock, (struct sockaddr *)&addr, sizeof addr) == -1)
		goto done;

	memset(&msg, 0, sizeof msg);
	msg.rm_xid = time((time_t *)NULL) ^ ((u_long)getpid() << 16) ^ proc;
	msg.rm_direction = CALL;
	msg.rm_call.cb_rpcvers = RPC_MSG_VERSION;
	msg.rm_call.cb_prog = PMAPPROG;
	msg.rm_call.cb_vers = PMAPVERS;
	msg.rm_call.cb_proc = proc;
	xdrmem_create(&xdrs, buf, sizeof buf, XDR_ENCODE);
	if (!xdr_callmsg(&xdrs, &msg) || !xdr_pmap(&xdrs, parms))
		goto done;
	len = XDR_GETPOS(&xdrs);

	for (tries = 0; tries < TRIES; tries++) {
		if (send(sock, buf, len, 0) != len)
			goto done;	/* nothing has the port */
		FD_ZERO(&fds);
		FD_SET(sock, &fds);
		tv.tv_sec = WAIT;
		tv.tv_usec = 0;
		if (select(sock + 1, &fds, NULL, NULL, &tv) <= 0)
			continue;
		if ((n = recv(sock, ans, sizeof ans, 0)) <= 0)
			goto done;
		/* an answer: xid, REPLY, accepted, a verifier, SUCCESS */
		if (n < 7 * BYTES_PER_XDR_UNIT ||
		    memcmp(ans, buf, BYTES_PER_XDR_UNIT) != 0)
			continue;
		xdrmem_create(&xdrs, ans, n, XDR_DECODE);
		memset(&msg, 0, sizeof msg);
		msg.acpted_rply.ar_verf.oa_base = buf;
		msg.acpted_rply.ar_results.where = (caddr_t)&rslt;
		msg.acpted_rply.ar_results.proc = (xdrproc_t)xdr_bool;
		if (!xdr_replymsg(&xdrs, &msg) ||
		    msg.rm_reply.rp_stat != MSG_ACCEPTED ||
		    msg.acpted_rply.ar_stat != SUCCESS)
			rslt = FALSE;
		break;
	}
done:
	(void)close(sock);
	return (rslt);
}

/*
 * Set a mapping between program,version and port.
 * Calls the pmap service remotely to do the mapping.
 */
bool_t
pmap_set(u_long program, u_long version, u_int protocol, int iport)
{
	struct pmap parms;

	parms.pm_prog = program;
	parms.pm_vers = version;
	parms.pm_prot = protocol;
	parms.pm_port = (u_short)iport;
	return (pmap_call(PMAPPROC_SET, &parms));
}

/*
 * Remove the mapping between program,version and port.
 * Calls the pmap service remotely to do the un-mapping.
 */
bool_t
pmap_unset(u_long program, u_long version)
{
	struct pmap parms;

	parms.pm_prog = program;
	parms.pm_vers = version;
	parms.pm_port = parms.pm_prot = 0;
	return (pmap_call(PMAPPROC_UNSET, &parms));
}

/*
 * What the 286's Ethernet drivers share (docs/network.md): the output
 * routine, which each of upstream's drivers has a copy of.
 */

#include "ne.h"
#include "ec.h"
#include "ep.h"
#if NNE + NEC + NEP > 0

#include "param.h"
#include "mbuf.h"
#include "socket.h"
#include "errno.h"

#include "../net/if.h"
#include "../netinet/in.h"
#include "../netinet/in_systm.h"
#include "../netinet/ip.h"
#include "../netinet/if_ether.h"

extern struct ifnet loif;

/*
 * Put an Ethernet header on the packet m0 for dst, queue it, and call
 * start, the driver's routine that sends what is queued.  ifp is the
 * first thing in an arpcom.  dst points into the network's data segment,
 * not at the stack.
 */
ethoutput(ifp, m0, dst, start)
	register struct ifnet *ifp;
	struct mbuf *m0;
	register struct sockaddr *dst;
	void (*start)();
{
	register struct arpcom *ac = (struct arpcom *)ifp;
	register struct mbuf *m = m0;
	register struct ether_header *eh;
	struct mbuf *mcopy = 0;
	u_char edst[6];
	int type, s, error, usetrailers;

	if ((ifp->if_flags & (IFF_UP|IFF_RUNNING)) != (IFF_UP|IFF_RUNNING)) {
		error = ENETDOWN;
		goto bad;
	}
	switch (dst->sa_family) {
	case AF_INET:
		if (!arpresolve(ac, m, &((struct sockaddr_in *)dst)->sin_addr,
		    edst, &usetrailers))
			return (0);		/* not resolved yet */
		if (!bcmp(edst, etherbroadcastaddr, sizeof edst))
			mcopy = m_copy(m, 0, (int)M_COPYALL);
		type = ETHERTYPE_IP;
		break;
	case AF_UNSPEC:
		eh = (struct ether_header *)dst->sa_data;
		bcopy(eh->ether_dhost, edst, sizeof edst);
		type = eh->ether_type;
		break;
	default:
		printf("%s%d: can't handle af%d\n", ifp->if_name, ifp->if_unit,
		    dst->sa_family);
		error = EAFNOSUPPORT;
		goto bad;
	}

	/*
	 * Put the Ethernet header in front, in a new mbuf if the first has
	 * no room.
	 */
	if (m->m_off > MMAXOFF ||
	    MMINOFF + sizeof(struct ether_header) > m->m_off) {
		m = m_get(M_DONTWAIT, MT_HEADER);
		if (m == 0) {
			error = ENOBUFS;
			goto bad;
		}
		m->m_next = m0;
		m->m_off = MMINOFF;
		m->m_len = sizeof(struct ether_header);
	} else {
		m->m_off -= sizeof(struct ether_header);
		m->m_len += sizeof(struct ether_header);
	}
	eh = mtod(m, struct ether_header *);
	bcopy(edst, eh->ether_dhost, sizeof edst);
	bcopy(ac->ac_enaddr, eh->ether_shost, sizeof eh->ether_shost);
	eh->ether_type = htons((u_short)type);

	s = splimp();
	if (IF_QFULL(&ifp->if_snd)) {
		IF_DROP(&ifp->if_snd);
		splx(s);
		m_freem(m);
		if (mcopy)
			m_freem(mcopy);
		return (ENOBUFS);
	}
	IF_ENQUEUE(&ifp->if_snd, m);
	(*start)(ifp);
	splx(s);
	return (mcopy ? looutput(&loif, mcopy, dst) : 0);
bad:
	m_freem(m0);
	if (mcopy)
		m_freem(mcopy);
	return (error);
}
#endif

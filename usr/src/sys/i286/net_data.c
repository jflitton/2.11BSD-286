/*
 * Network variables.  Upstream's headers define these variables, so
 * every file that includes a header defines them again.  The PDP-11's
 * compiler merged the copies into one, as a common block.  Here the
 * headers declare them extern, and this file defines each one once (as
 * the kernel's own variables are defined once, in the file that owns
 * each one).
 */

#include "param.h"
#include "mbuf.h"
#include "socket.h"
#include "domain.h"
#include "protosw.h"

#include "../net/if.h"
#include "../net/route.h"
#include "../net/raw_cb.h"
#include "../net/netisr.h"

#include "../netinet/in.h"
#include "../netinet/in_systm.h"
#include "../netinet/in_var.h"
#include "../netinet/in_pcb.h"
#include "../netinet/ip.h"
#include "../netinet/ip_var.h"
#include "../netinet/tcp.h"
#include "../netinet/tcp_seq.h"
#include "../netinet/tcp_timer.h"
#include "../netinet/tcp_var.h"
#include "../netinet/tcpip.h"
#include "../netinet/tcp_debug.h"

/* mbuf.h */
struct	mbstat mbstat;
int	nmbclusters;
struct	mbuf *mfree, *mclfree;
char	mclrefcnt[NMBCLUSTERS + 1];
int	m_want;
int	mbwanted;

/* domain.h */
struct	domain *domains;

/* net/if.h, net/route.h, net/raw_cb.h, net/netisr.h */
struct	ifnet *ifnet;
struct	ifqueue rawintrq;
struct	mbuf *rthost[RTHASHSIZ];
struct	mbuf *rtnet[RTHASHSIZ];
struct	rtstat rtstat;
struct	rawcb rawcb;
int	netisr;

/* netinet/in_var.h, ip_var.h, tcp_var.h, tcp_seq.h, tcp_debug.h */
struct	ifqueue ipintrq;
struct	ipstat ipstat;
struct	ipq ipq;
u_short	ip_id;
struct	inpcb tcb;
struct	tcpstat tcpstat;
tcp_seq	tcp_iss;
struct	tcp_debug tcp_debug[TCP_NDEBUG];
int	tcp_debx;

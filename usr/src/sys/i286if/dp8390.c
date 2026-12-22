/*
 * The DP8390 network interface controller (docs/network.md), for the
 * drivers of the cards built round one: if_ne.c and if_ec.c.  The card's
 * driver finds the card and moves data to and from its buffer memory.
 * This file drives the controller.
 *
 * The buffer memory holds a buffer for the frame being sent and a ring
 * where the controller puts the frames it receives.  The controller is
 * driven as National's later data sheets say, and the clones follow
 * those sheets.  An overflow of the receive ring is recovered the way the
 * sheets prescribe, which keeps the frames the ring holds.  Some clones
 * write a frame header wrong.  When the driver finds such a header, it
 * drops everything in the ring.  The card's request to the 8259 is
 * edge-triggered, and the driver makes sure the request is not lost while
 * the card still wants service.  A watchdog catches work whose interrupt
 * was lost, and a transmission that never ends.
 *
 * Frames are copied directly between the card and mbufs.  A received ARP
 * frame goes to arpinput at once, as on the PDP-11.  An IP frame goes on
 * the IP input queue.  The driver sends one frame at a time.
 */

#include "ne.h"
#include "ec.h"
#if NNE + NEC > 0

#include "param.h"
#include "mbuf.h"
#include "socket.h"
#include "ioctl.h"
#include "errno.h"

#include "../net/if.h"
#include "../net/netisr.h"
#include "../netinet/in.h"
#include "../netinet/in_systm.h"
#include "../netinet/in_var.h"
#include "../netinet/ip.h"
#include "../netinet/if_ether.h"

#include "dp8390reg.h"
#include "dp8390var.h"

#define	DP_TXTIME	3		/* seconds a frame may take to send */
#define	DP_IMASK	(ISR_PRX|ISR_PTX|ISR_RXE|ISR_TXE|ISR_OVW|ISR_CNT)

/*
 * What precedes a frame's data in the ring.
 */
struct dphead {
	struct	dp_ring h_ring;
	struct	ether_header h_eh;
};

int	dp_output(), dp_ioctl(), ethoutput();

static int	dp_service(struct dp_softc *sc);
static void	dp_setup(struct dp_softc *sc);
static void	dp_start(struct dp_softc *sc);
static void	dp_stop(struct dp_softc *sc);

/*
 * Wait by reading a register n times.  Each read takes at least a
 * microsecond on the AT bus, whatever the processor's speed.
 */
void
dp_wait(int port, int n)
{
	while (--n >= 0)
		(void) inb(port + DP_CR);
}

/*
 * Return the page where the controller will put the next frame.
 */
static int
dp_curr(int port)
{
	register int c;

	outb(port + DP_CR, CR_NODMA | CR_PAGE1 | CR_STA);
	c = inb(port + DP_CURR);
	outb(port + DP_CR, CR_NODMA | CR_STA);
	return (c);
}

/*
 * Stop the controller, turn its receiver off, put its transmitter in
 * loopback and mask its interrupts.  dcr sets its data configuration.
 * These are the first steps of the data sheet's initialization.
 */
void
dp_quiet(int port, int dcr)
{
	outb(port + DP_CR, CR_NODMA | CR_STP);
	outb(port + DP_DCR, dcr);
	outb(port + DP_RBCR0, 0);
	outb(port + DP_RBCR1, 0);
	outb(port + DP_RCR, RCR_MON);
	outb(port + DP_TCR, TCR_LOOP);
	outb(port + DP_IMR, 0);
	outb(port + DP_ISR, 0xff);
}

/*
 * Make a card that its driver has found, and whose interrupt request line
 * the driver has taken, an interface.  init and watch are the driver's
 * routines that call dp_init and dp_watch with the unit's softc.
 */
void
dp_attach(struct dp_softc *sc, char *name, int unit, int (*init)(),
    int (*watch)())
{
	register struct ifnet *ifp = &sc->ds_if;

	ifp->if_unit = unit;
	ifp->if_name = name;
	ifp->if_mtu = ETHERMTU;
	ifp->if_flags = IFF_BROADCAST;
	ifp->if_init = init;
	ifp->if_output = dp_output;
	ifp->if_ioctl = dp_ioctl;
	ifp->if_watchdog = watch;
	if_attach(ifp);
}

/*
 * Start the controller as the data sheet says.  Called at splimp.
 */
static void
dp_setup(struct dp_softc *sc)
{
	register int port = sc->ds_port, i;

	dp_quiet(port, sc->ds_dcr);
	outb(port + DP_TPSR, sc->ds_tx);
	outb(port + DP_PSTART, sc->ds_pstart);
	outb(port + DP_PSTOP, sc->ds_pstop);
	outb(port + DP_BNRY, sc->ds_pstop - 1);
	outb(port + DP_CR, CR_NODMA | CR_PAGE1 | CR_STP);
	for (i = 0; i < 6; i++)
		outb(port + DP_PAR0 + i, sc->ds_addr[i]);
	for (i = 0; i < 8; i++)
		outb(port + DP_MAR0 + i, 0);
	outb(port + DP_CURR, sc->ds_pstart);
	outb(port + DP_CR, CR_NODMA | CR_STP);
	sc->ds_next = sc->ds_pstart;
	sc->ds_oactive = 0;
	outb(port + DP_ISR, 0xff);
	outb(port + DP_IMR, DP_IMASK);
	outb(port + DP_CR, CR_NODMA | CR_STA);
	outb(port + DP_TCR, 0);
	outb(port + DP_RCR,
	    RCR_AB | (sc->ds_if.if_flags & IFF_PROMISC ? RCR_PRO : 0));
}

/*
 * Bring the interface up, once it has an address.
 */
void
dp_init(struct dp_softc *sc)
{
	register struct ifnet *ifp = &sc->ds_if;
	int s;

	if (ifp->if_addrlist == 0)
		return;
	s = splimp();
	dp_setup(sc);
	ifp->if_flags |= IFF_RUNNING;
	ifp->if_timer = 1;
	dp_start(sc);
	splx(s);
}

static void
dp_stop(struct dp_softc *sc)
{
	register int port = sc->ds_port;

	outb(port + DP_IMR, 0);
	outb(port + DP_CR, CR_NODMA | CR_STP);
	outb(port + DP_ISR, 0xff);
	sc->ds_if.if_flags &= ~IFF_RUNNING;
	sc->ds_if.if_timer = 0;
	sc->ds_oactive = 0;
}

/*
 * Send the next waiting frame if the card is free.  Called at splimp.
 */
static void
dp_start(struct dp_softc *sc)
{
	register int port = sc->ds_port;
	struct mbuf *m;
	int len;

	if (sc->ds_oactive || !(sc->ds_if.if_flags & IFF_RUNNING))
		return;
	IF_DEQUEUE(&sc->ds_if.if_snd, m);
	if (m == 0)
		return;
	if ((len = (*sc->ds_put)(sc, m)) < 0) {
		printf("%s%d: transmit failed\n", sc->ds_if.if_name,
		    sc->ds_if.if_unit);
		sc->ds_if.if_oerrors++;
		dp_setup(sc);
		return;
	}
	outb(port + DP_TPSR, sc->ds_tx);
	outb(port + DP_TBCR0, len);
	outb(port + DP_TBCR1, len >> 8);
	outb(port + DP_CR, CR_NODMA | CR_TXP | CR_STA);
	sc->ds_oactive = 1;
	sc->ds_txtime = 0;
}

/*
 * Copy n bytes at addr in the receive ring to buf, wrapping round at the
 * ring's end.  Returns the address after the last byte.
 */
static u_int
dp_ringread(struct dp_softc *sc, u_int addr, char *buf, int n)
{
	u_int end = sc->ds_pstop << 8;
	register int c;

	while (n > 0) {
		c = addr + n > end ? end - addr : n;
		(*sc->ds_read)(sc, addr, (char ANYSPACE *)buf, c);
		addr += c;
		buf += c;
		n -= c;
		if (addr >= end)
			addr = sc->ds_pstart << 8;
	}
	return (addr);
}

/*
 * Copy totlen bytes of a frame at addr in the ring into mbufs.  A
 * pointer to the interface goes before the data, as the protocols' input
 * queues expect.  Each mbuf but the last gets an even number of bytes,
 * so that a 16-bit transfer ends exactly at the mbuf's end.
 */
static struct mbuf *
dp_get(struct dp_softc *sc, u_int addr, register int totlen)
{
	register struct mbuf *m;
	struct mbuf *top = 0, *tail = 0;
	register int len;
	int off;

	while (totlen > 0) {
		MGET(m, M_DONTWAIT, MT_DATA);
		if (m == 0) {
			m_freem(top);
			return (0);
		}
		off = top ? 0 : sizeof(struct ifnet *);
		len = MLEN;
		if (totlen + off > MLEN && totlen >= 512) {
			MCLGET(m);
			len = m->m_len;
		}
		len = MIN(totlen, len - off);
		m->m_len = off + len;
		if (off)
			*mtod(m, struct ifnet **) = &sc->ds_if;
		addr = dp_ringread(sc, addr, mtod(m, char *) + off, len);
		if (tail)
			tail->m_next = m;
		else
			top = m;
		tail = m;
		totlen -= len;
	}
	return (top);
}

/*
 * A frame has arrived.  len counts its Ethernet header and maybe its
 * CRC.  Its data follows the header at the head of the ring.
 */
static void
dp_input(struct dp_softc *sc, u_short type, int len)
{
	register struct mbuf *m;
	register struct ifqueue *inq;

	len -= sizeof(struct ether_header);
	if (len > ETHERMTU)
		len = ETHERMTU;			/* drop the CRC */
	sc->ds_if.if_ipackets++;
	m = dp_get(sc, (sc->ds_next << 8) + sizeof(struct dphead), len);
	if (m == 0)
		return;
	switch (ntohs(type)) {
	case ETHERTYPE_IP:
		schednetisr(NETISR_IP);
		inq = &ipintrq;
		break;
	case ETHERTYPE_ARP:
		arpinput(&sc->ds_ac, m);
		return;
	default:
		m_freem(m);
		return;
	}
	if (IF_QFULL(inq)) {
		IF_DROP(inq);
		m_freem(m);
		return;
	}
	IF_ENQUEUE(inq, m);
}

/*
 * Take the frames in the receive ring.  A header that cannot be right
 * means the controller wrote it wrong.  Then everything in the ring is
 * dropped: the driver skips to the page where the controller will put
 * the next frame.
 */
static void
dp_rint(struct dp_softc *sc)
{
	register int port = sc->ds_port;
	struct dphead h;
	int curr, next, end, n;
	u_int count;

	for (n = sc->ds_pstop - sc->ds_pstart; n > 0; n--) {
		curr = dp_curr(port);
		if (sc->ds_next == curr)
			return;
		(*sc->ds_read)(sc, sc->ds_next << 8, (char ANYSPACE *)&h,
		    sizeof h);
		count = h.h_ring.dr_count;
		next = h.h_ring.dr_next;
		end = sc->ds_next + ((count + 255) >> 8);
		if (end >= sc->ds_pstop)
			end -= sc->ds_pstop - sc->ds_pstart;
		if (next < sc->ds_pstart || next >= sc->ds_pstop ||
		    count < sizeof h || count > sizeof(struct dp_ring) +
		    sizeof(struct ether_header) + ETHERMTU + 4 ||
		    (next != end && next != (end + 1 == sc->ds_pstop ?
		    sc->ds_pstart : end + 1))) {
			sc->ds_if.if_ierrors++;
			next = curr;
		} else if (h.h_ring.dr_rsr & RSR_PRX)
			dp_input(sc, h.h_eh.ether_type,
			    count - sizeof(struct dp_ring));
		else
			sc->ds_if.if_ierrors++;
		sc->ds_next = next;
		outb(port + DP_BNRY,
		    (next == sc->ds_pstart ? sc->ds_pstop : next) - 1);
	}
}

/*
 * The receive ring has filled.  Recover as the data sheet says.  Stop
 * the controller, and wait for any frame being sent to stop too.  Take
 * the frames in the ring with the transmitter in loopback.  Then send
 * again the frame that the stop cut off, if any.  Nothing new is sent
 * meanwhile, since it would only be looped back.  (An ARP reply to a
 * frame in the ring would otherwise be sent.)
 */
static void
dp_overrun(struct dp_softc *sc)
{
	register int port = sc->ds_port;
	int txing, resend, oactive = sc->ds_oactive;

	txing = inb(port + DP_CR) & CR_TXP;
	outb(port + DP_CR, CR_NODMA | CR_STP);
	dp_wait(port, 2000);			/* at least 1.6 ms */
	outb(port + DP_RBCR0, 0);
	outb(port + DP_RBCR1, 0);
	resend = txing && !(inb(port + DP_ISR) & (ISR_PTX | ISR_TXE));
	outb(port + DP_TCR, TCR_LOOP);
	outb(port + DP_CR, CR_NODMA | CR_STA);
	sc->ds_oactive = 1;
	dp_rint(sc);
	sc->ds_oactive = oactive;
	outb(port + DP_ISR, ISR_OVW);
	outb(port + DP_TCR, 0);
	if (resend)
		outb(port + DP_CR, CR_NODMA | CR_TXP | CR_STA);
	sc->ds_if.if_ierrors++;
	dp_start(sc);
}

/*
 * A frame was sent, or could not be sent.
 */
static void
dp_tint(struct dp_softc *sc, int isr)
{
	register int port = sc->ds_port;
	int tsr = inb(port + DP_TSR);

	outb(port + DP_ISR, isr & (ISR_PTX | ISR_TXE));
	if (isr & ISR_TXE) {
		sc->ds_if.if_oerrors++;
		if (tsr & TSR_ABT)
			sc->ds_if.if_collisions += 16;
	} else {
		sc->ds_if.if_opackets++;
		if (tsr & TSR_COL)
			sc->ds_if.if_collisions += inb(port + DP_NCR) & 0x0f;
	}
	sc->ds_oactive = 0;
	dp_start(sc);
}

/*
 * Service the card.  Called at splimp.  Returns how many times the card
 * was found to want something.  The card's request to the 8259 is
 * edge-triggered.  If the card still wants service at the end, its
 * interrupt mask is cleared and set again.  That drops the request and
 * raises it again, so the 8259 sees a new edge.
 */
static int
dp_service(struct dp_softc *sc)
{
	register int port = sc->ds_port;
	register int isr, n;

	if (!(sc->ds_if.if_flags & IFF_RUNNING))
		return (0);
	outb(port + DP_CR, CR_NODMA | CR_STA);
	for (n = 0; n < 10; n++) {
		if ((isr = inb(port + DP_ISR) & ~ISR_RST) == 0)
			break;
		if (isr & ISR_OVW)
			dp_overrun(sc);
		else if (isr & (ISR_PRX | ISR_RXE)) {
			outb(port + DP_ISR, isr & (ISR_PRX | ISR_RXE));
			dp_rint(sc);
		}
		if (isr & (ISR_PTX | ISR_TXE))
			dp_tint(sc, isr);
		if (isr & ISR_CNT) {
			sc->ds_if.if_ierrors += inb(port + DP_CNTR0);
			sc->ds_if.if_ierrors += inb(port + DP_CNTR1);
			sc->ds_if.if_ierrors += inb(port + DP_CNTR2);
			outb(port + DP_ISR, ISR_CNT);
		}
		if (isr & ISR_RDC)
			outb(port + DP_ISR, ISR_RDC);
	}
	if (inb(port + DP_ISR) & DP_IMASK) {
		outb(port + DP_IMR, 0);
		outb(port + DP_IMR, DP_IMASK);
	}
	return (n);
}

/*
 * The card's interrupt.  It runs at splimp (setirq).
 */
void
dp_intr(struct dp_softc *sc)
{
	(void) dp_service(sc);
}

/*
 * Runs once a second while the interface is running (if_slowtimo).  The
 * watchdog does any work whose interrupt was lost, and restarts a card
 * whose frame has not been sent in DP_TXTIME seconds.  If the watchdog
 * finds work time after time, the card's interrupts are not arriving.
 */
void
dp_watch(struct dp_softc *sc)
{
	register struct ifnet *ifp = &sc->ds_if;
	int s = splimp();

	if (ifp->if_flags & IFF_RUNNING) {
		if (dp_service(sc) == 0)
			sc->ds_lost = 0;
		else if (sc->ds_lost < 5 && ++sc->ds_lost == 5)
			printf("%s%d: interrupts lost: is irq %d right?\n",
			    ifp->if_name, ifp->if_unit, sc->ds_irq);
		if (sc->ds_oactive && ++sc->ds_txtime > DP_TXTIME) {
			printf("%s%d: transmit timed out\n", ifp->if_name,
			    ifp->if_unit);
			ifp->if_oerrors++;
			dp_setup(sc);
			dp_start(sc);
		}
		ifp->if_timer = 1;
	}
	splx(s);
}

/*
 * The Ethernet output routine (if_eth.c).
 */
dp_output(ifp, m0, dst)
	struct ifnet *ifp;
	struct mbuf *m0;
	struct sockaddr *dst;
{
	return (ethoutput(ifp, m0, dst, dp_start));
}

dp_ioctl(ifp, cmd, data)
	register struct ifnet *ifp;
	int cmd;
	caddr_t data;
{
	register struct ifaddr *ifa = (struct ifaddr *)data;
	int s = splimp(), error = 0;

	switch (cmd) {
	case SIOCSIFADDR:
		ifp->if_flags |= IFF_UP;
		dp_init((struct dp_softc *)ifp);
		if (ifa->ifa_addr.sa_family == AF_INET) {
			((struct arpcom *)ifp)->ac_ipaddr =
			    IA_SIN(ifa)->sin_addr;
			arpwhohas((struct arpcom *)ifp, &IA_SIN(ifa)->sin_addr);
		}
		break;
	case SIOCSIFFLAGS:
		if (!(ifp->if_flags & IFF_UP) && (ifp->if_flags & IFF_RUNNING))
			dp_stop((struct dp_softc *)ifp);
		else if ((ifp->if_flags & IFF_UP) &&
		    !(ifp->if_flags & IFF_RUNNING))
			dp_init((struct dp_softc *)ifp);
		break;
	default:
		error = EINVAL;
	}
	splx(s);
	return (error);
}
#endif

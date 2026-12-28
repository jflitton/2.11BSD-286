/*
 * 3Com EtherLink III, the 3C509 and 3C509B, and the 3C529, which is the
 * same card for Micro Channel (docs/network.md).  From Linux's 3c509.c
 * and NetBSD's elink3.c and if_ep_mca.c.
 *
 * The 3C509 has no jumpers.  After a reset it answers only at its ID port,
 * which may be any port from 0x100 to 0x1f0 that ends in 0; the driver
 * uses 0x110, as NetBSD's does.  A sequence of 255 bytes written there
 * wakes every 3C509 in the machine.  The driver then reads each card's
 * EEPROM through the port, a bit at a time.  The cards contend bit by bit
 * while their station addresses are read, and only the card with the
 * lowest address stays in.  That card is tagged, so that it keeps out of
 * the next round, and is told to answer at the I/O port its EEPROM names.
 * The EEPROM also names the card's interrupt request line and connector.
 * A 3C509B made for Plug and Play joins in too, after the driver sends
 * the Plug and Play logic back to waiting for its key, as Linux's does.
 *
 * The 3C529 has no ID port.  The machine's setup program chooses the
 * card's I/O port, interrupt request line and connector, and the driver
 * reads them from the registers of the card's slot (mcapos, machdep.c).
 *
 * The card's 16 ports are a window onto one of eight register sets, with
 * a command register common to all.  The driver keeps window 1, where the
 * card's two FIFOs are.  Frames are written to the transmit FIFO and read
 * from the receive FIFO, 16 bits at a time; the card splits each access
 * in two in an 8-bit slot.  The 3C509 has 2K in each FIFO, the 3C509B 8K
 * split between them.  The driver writes frames while the transmit FIFO
 * has room, and asks for an interrupt when the FIFO has room again.  The
 * card starts sending a frame once all of it is in the FIFO, so a slow
 * host cannot leave the card short in mid-frame.  The card pads a short
 * frame itself.
 */

#include "ep.h"
#if NEP > 0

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

#define	EP_IDPORT	0x110
#define	EP_NPORT	0x10

/* commands to the ID port */
#define	ID_RESET	0xc0		/* reset every card */
#define	ID_TAG		0xd0		/* + the tag: set it */
#define	ID_ACTIVATE	0xe0		/* + (port - 0x200) / 16: answer there */
#define	ID_EEPROM	0x80		/* + the word: read it */

/* EEPROM words */
#define	EE_ADDR		0		/* station address, 3 words */
#define	EE_MFG		7		/* manufacturer: 3Com */
#define	EE_ADDRCFG	8		/* port and connector */
#define	EE_RESCFG	9		/* interrupt line, in bits 12-15 */
#define	MFG_3COM	0x6d50

/* registers */
#define	EP_CMD		0x0e		/* w: command */
#define	EP_STATUS	0x0e		/* r: status */
#define	EP_W0_MFG	0x00		/* window 0: manufacturer */
#define	EP_W0_CFGCTRL	0x04		/* window 0: 1 enables the card */
#define	EP_W0_RESCFG	0x08		/* window 0: interrupt line */
#define	EP_W0_EECMD	0x0a		/* window 0: EEPROM command */
#define	EP_W0_EEDATA	0x0c		/* window 0: the word read */
#define	EP_W1_FIFO	0x00		/* window 1: the FIFOs */
#define	EP_W1_RXSTATUS	0x08		/* window 1: the next frame received */
#define	EP_W1_TXSTATUS	0x0b		/* window 1: a send that went wrong */
#define	EP_W1_TXFREE	0x0c		/* window 1: room in the FIFO */
#define	EP_W4_MEDIA	0x0a		/* window 4: media status */
#define	MEDIA_TP	0x00c0		/*   link beat and jabber guard */

/* commands, with a parameter in the low 11 bits */
#define	C_WINDOW	(1 << 11)
#define	C_STARTCOAX	(2 << 11)
#define	C_RXDISABLE	(3 << 11)
#define	C_RXENABLE	(4 << 11)
#define	C_RXRESET	(5 << 11)
#define	C_RXDISCARD	(8 << 11)	/* drop the frame at the FIFO's head */
#define	C_TXENABLE	(9 << 11)
#define	C_TXDISABLE	(10 << 11)
#define	C_TXRESET	(11 << 11)
#define	C_ACK		(13 << 11)	/* + status bits */
#define	C_INTRMASK	(14 << 11)	/* + the status bits that interrupt */
#define	C_STATUSMASK	(15 << 11)	/* + the status bits to show */
#define	C_RXFILTER	(16 << 11)
#define	C_TXAVAIL	(18 << 11)	/* + bytes: interrupt when free */
#define	TXAVAIL_OFF	0x7ff		/*   over 1792: never */
#define	C_STATSDISABLE	(22 << 11)
#define	C_STOPCOAX	(23 << 11)

/* status */
#define	S_LATCH		0x0001		/* the card is interrupting */
#define	S_FAILED	0x0002		/* adapter failure */
#define	S_TXDONE	0x0004		/* a send went wrong: see TXSTATUS */
#define	S_TXAVAIL	0x0008		/* the FIFO has the room asked for */
#define	S_RXDONE	0x0010		/* a frame has been received */
#define	S_REQ		0x0040		/* interrupt requested */
#define	S_BUSY		0x1000		/* a command is under way */
#define	EP_IMASK	(S_FAILED|S_TXDONE|S_TXAVAIL|S_RXDONE)

/* RXSTATUS */
#define	RX_INCOMPLETE	0x8000		/* no whole frame yet */
#define	RX_ERROR	0x4000
#define	RX_LEN		0x07ff

/* TXSTATUS */
#define	TX_DONE		0x80
#define	TX_JABBER	0x20
#define	TX_UNDERRUN	0x10
#define	TX_MAXCOLL	0x08

/* RXFILTER */
#define	F_STATION	0x01
#define	F_BROADCAST	0x04
#define	F_ALL		0x08

#define	EP_TXTIME	3		/* seconds a frame may wait for room */

struct	ep_softc {
	struct	arpcom es_ac;		/* Ethernet common part */
#define	es_if	es_ac.ac_if		/* network-visible interface */
#define	es_addr	es_ac.ac_enaddr		/* station address */
	int	es_port;
	char	es_irq;			/* the line */
	char	es_rescfg;		/* the line, as the EEPROM gives it */
	char	es_xcvr;		/* the connector, from the EEPROM */
	char	es_oactive;		/* waiting for room in the FIFO */
	char	es_txtime;		/* seconds it has waited */
	char	es_lost;		/* watchdogs in a row that found work */
} ep_softc[NEP];

#define	XCVR_TP		0
#define	XCVR_AUI	1
#define	XCVR_BNC	3
static char *epxcvr[] = { "10baseT", "AUI", "?", "BNC" };

int	epintr(), epinit(), epwatch(), epoutput(), epioctl(), ethoutput();

/*
 * Wait by reading the PC's system port n times, a microsecond or more
 * each.  (The ID port shifts the EEPROM's bits out when it is read.)
 */
static void
ep_delay(int n)
{
	while (--n >= 0)
		(void) inb(0x61);
}

static void
ep_cmd(int port, int cmd)
{
	register int i;

	outw(port + EP_CMD, cmd);
	for (i = 0; i < 10000; i++)
		if (!(inw(port + EP_STATUS) & S_BUSY))
			break;
}

/*
 * Send the ID sequence, which puts the cards in their command state.
 */
static void
ep_idseq()
{
	register int i, c = 0xff;

	outb(EP_IDPORT, 0);
	outb(EP_IDPORT, 0);
	for (i = 0; i < 255; i++) {
		outb(EP_IDPORT, c);
		c = (c << 1 ^ (c & 0x80 ? 0xcf : 0)) & 0xff;
	}
}

/*
 * Read a word of the EEPROM through the ID port.  The read takes 162
 * microseconds.
 */
static u_int
ep_idread(int word)
{
	register int i;
	register u_int w = 0;

	outb(EP_IDPORT, ID_EEPROM + word);
	ep_delay(500);
	for (i = 0; i < 16; i++)
		w = w << 1 | (inb(EP_IDPORT) & 1);
	return (w);
}

/*
 * Set up the card at port as the given unit, and say so.  rescfg is the
 * card's interrupt request line.  The caller has filled in the station
 * address and the connector.  Returns 1, or 0 if the card cannot be used.
 */
static int
ep_config(int unit, int port, int rescfg)
{
	register struct ep_softc *sc = &ep_softc[unit];
	register struct ifnet *ifp;
	int irq;

	ep_cmd(port, C_WINDOW | 0);
	if (inw(port + EP_W0_MFG) != MFG_3COM) {
		printf("ep at 0x%x: not answering\n", port);
		return (0);
	}
	outw(port + EP_W0_RESCFG, 0x0f00);
	irq = rescfg == 2 ? 9 : rescfg;
	printf("ep%d at 0x%x irq %d: %s, %s\n", unit, port, irq,
	    ether_sprintf(sc->es_addr), epxcvr[sc->es_xcvr]);
	if (SETIRQ(irq, IPL_IMP, epintr, unit) < 0) {
		printf("ep%d: irq %d is taken\n", unit, irq);
		return (0);
	}
	sc->es_port = port;
	sc->es_irq = irq;
	sc->es_rescfg = rescfg;
	ifp = &sc->es_if;
	ifp->if_unit = unit;
	ifp->if_name = "ep";
	ifp->if_mtu = ETHERMTU;
	ifp->if_flags = IFF_BROADCAST;
	ifp->if_init = epinit;
	ifp->if_output = epoutput;
	ifp->if_ioctl = epioctl;
	ifp->if_watchdog = epwatch;
	if_attach(ifp);
	PORTCLAIM(port, EP_NPORT);
	return (1);
}

/*
 * The Micro Channel IDs of the 3C529s, as Linux and NetBSD list them:
 * with BNC, with 10baseT, in 3Com's test mode, with both connectors, and
 * a second one with 10baseT.
 */
static u_short ep_mcaids[] = { 0x627c, 0x627d, 0x62db, 0x62f6, 0x62f7, 0 };

/*
 * Find the 3C529s in a Micro Channel machine's slots.  Returns how many.
 */
static int
ep_mcafind()
{
	register struct ep_softc *sc;
	register int i;
	int unit = 0, slot, port;
	u_int w;

	for (slot = 0; slot < 8 && unit < NEP; slot++) {
		w = MCAPOS(slot, 0) | MCAPOS(slot, 1) << 8;
		for (i = 0; ep_mcaids[i] && ep_mcaids[i] != w; i++)
			;
		if (ep_mcaids[i] == 0)
			continue;
		if ((MCAPOS(slot, 2) & 1) == 0) {
			printf("ep in slot %d: not set up\n", slot + 1);
			continue;
		}
		w = MCAPOS(slot, 4);		/* port and connector */
		port = 0x200 + ((w & 0xfc) << 8);
		if (PORTBUSY(port, EP_NPORT)) {
			printf("ep at 0x%x: port taken\n", port);
			continue;
		}
		sc = &ep_softc[unit];
		sc->es_xcvr = w & 3;
		ep_cmd(port, C_WINDOW | 0);
		for (i = 0; i < 3; i++) {
			outw(port + EP_W0_EECMD, ID_EEPROM + EE_ADDR + i);
			ep_delay(500);
			w = inw(port + EP_W0_EEDATA);
			sc->es_addr[i * 2] = w >> 8;
			sc->es_addr[i * 2 + 1] = w;
		}
		unit += ep_config(unit, port, MCAPOS(slot, 5) & 0x0f);
	}
	return (unit);
}

/*
 * Find the cards at boot (called from net_sys.c).  Returns how many.
 */
epattach()
{
	register struct ep_softc *sc;
	register int i;
	int unit, round, port, rescfg;
	u_int w;

	if (MCAPOS(0, 0) >= 0)
		return (ep_mcafind());
	outb(0x279, 0x02);		/* Plug and Play: wait for the key */
	outb(0xa79, 0x02);
	ep_idseq();
	outb(EP_IDPORT, ID_RESET);
	ep_delay(10000);
	for (unit = round = 0; unit < NEP; round++) {
		sc = &ep_softc[unit];
		ep_idseq();
		if (round == 0)
			outb(EP_IDPORT, ID_TAG);	/* untag them all */
		if (ep_idread(EE_MFG) != MFG_3COM)
			break;
		for (i = 0; i < 3; i++) {
			w = ep_idread(EE_ADDR + i);
			sc->es_addr[i * 2] = w >> 8;
			sc->es_addr[i * 2 + 1] = w;
		}
		w = ep_idread(EE_ADDRCFG);
		port = 0x200 + ((w & 0x1f) << 4);
		sc->es_xcvr = w >> 14;
		rescfg = ep_idread(EE_RESCFG) >> 12;
		outb(EP_IDPORT, ID_TAG + 1);	/* out of the next round */
		if ((w & 0x1f) == 0x1f) {
			printf("ep at %s: EISA mode\n",
			    ether_sprintf(sc->es_addr));
			continue;
		}
		if (PORTBUSY(port, EP_NPORT)) {
			printf("ep at 0x%x: port taken\n", port);
			continue;
		}
		outb(EP_IDPORT, ID_ACTIVATE + ((port - 0x200) >> 4));
		unit += ep_config(unit, port, rescfg);
	}
	return (unit);
}

/*
 * Reset the card and start it.  Called at splimp.
 */
static void
ep_setup(register struct ep_softc *sc)
{
	register int port = sc->es_port, i;

	ep_cmd(port, C_STATUSMASK | 0);
	ep_cmd(port, C_INTRMASK | 0);
	ep_cmd(port, C_TXRESET);
	ep_cmd(port, C_RXRESET);
	ep_cmd(port, C_WINDOW | 0);
	outw(port + EP_W0_CFGCTRL, 1);
	outw(port + EP_W0_RESCFG, sc->es_rescfg << 12 | 0x0f00);
	ep_cmd(port, C_WINDOW | 2);
	for (i = 0; i < 6; i++)
		outb(port + i, sc->es_addr[i]);
	if (sc->es_xcvr == XCVR_BNC)
		ep_cmd(port, C_STARTCOAX);
	else if (sc->es_xcvr == XCVR_TP) {
		ep_cmd(port, C_WINDOW | 4);
		outw(port + EP_W4_MEDIA, inw(port + EP_W4_MEDIA) | MEDIA_TP);
	}
	ep_cmd(port, C_STATSDISABLE);
	ep_cmd(port, C_WINDOW | 1);
	ep_cmd(port, C_RXFILTER | F_STATION | F_BROADCAST |
	    (sc->es_if.if_flags & IFF_PROMISC ? F_ALL : 0));
	ep_cmd(port, C_RXENABLE);
	ep_cmd(port, C_TXENABLE);
	ep_cmd(port, C_STATUSMASK | 0xff);
	ep_cmd(port, C_ACK | 0xff);
	ep_cmd(port, C_INTRMASK | EP_IMASK);
	sc->es_oactive = 0;
}

static void
ep_stop(register struct ep_softc *sc)
{
	register int port = sc->es_port;

	ep_cmd(port, C_INTRMASK | 0);
	ep_cmd(port, C_RXDISABLE);
	ep_cmd(port, C_TXDISABLE);
	if (sc->es_xcvr == XCVR_BNC)
		ep_cmd(port, C_STOPCOAX);
	ep_cmd(port, C_ACK | 0xff);
	sc->es_if.if_flags &= ~IFF_RUNNING;
	sc->es_if.if_timer = 0;
	sc->es_oactive = 0;
}

/*
 * Write the frame in the mbuf chain m to the transmit FIFO, and free the
 * chain.  The frame is preceded by its length and a word of 0, and
 * padded to a multiple of 4 bytes.  An odd byte at the end of one mbuf
 * is held and written in a word with the first byte of the next.
 */
static void
ep_put(struct ep_softc *sc, struct mbuf *m, int len)
{
	register struct mbuf *mp;
	register int n;
	int fifo = sc->es_port + EP_W1_FIFO, odd = -1;
	u_char *cp;

	outw(fifo, len);
	outw(fifo, 0);
	for (mp = m; mp; mp = mp->m_next) {
		if ((n = mp->m_len) <= 0)
			continue;
		cp = mtod(mp, u_char *);
		if (odd >= 0) {
			outw(fifo, odd | *cp++ << 8);
			odd = -1;
			n--;
		}
		if (n & 1)
			odd = cp[--n];
		outsw(fifo, (char ANYSPACE *)cp, n >> 1);
	}
	if (odd >= 0)
		outw(fifo, odd);
	for (n = (len + 1) & ~1; n & 3; n += 2)
		outw(fifo, 0);
	m_freem(m);
}

/*
 * Write waiting frames while the FIFO has room for them.  Otherwise ask
 * the card to interrupt when the FIFO has room.  Called at splimp.
 */
static void
ep_start(register struct ep_softc *sc)
{
	register struct mbuf *mp;
	struct mbuf *m;
	int len, port = sc->es_port;

	if (!(sc->es_if.if_flags & IFF_RUNNING))
		return;
	for (;;) {
		IF_DEQUEUE(&sc->es_if.if_snd, m);
		if (m == 0)
			break;
		for (len = 0, mp = m; mp; mp = mp->m_next)
			len += mp->m_len;
		if (len > ETHERMTU + sizeof(struct ether_header)) {
			sc->es_if.if_oerrors++;
			m_freem(m);
			continue;
		}
		if (inw(port + EP_W1_TXFREE) < ((len + 3) & ~3) + 4) {
			IF_PREPEND(&sc->es_if.if_snd, m);
			ep_cmd(port, C_TXAVAIL | (((len + 3) & ~3) + 4));
			if (!sc->es_oactive) {
				sc->es_oactive = 1;
				sc->es_txtime = 0;
			}
			return;
		}
		ep_put(sc, m, len);
		sc->es_if.if_opackets++;
	}
	sc->es_oactive = 0;
}

/*
 * Pop the transmit status, which the card keeps for a send that went
 * wrong.  After jabber or an underrun the transmitter must be reset;
 * after too many collisions it need only be enabled again.
 */
static void
ep_txstat(register struct ep_softc *sc)
{
	register int port = sc->es_port, ts, n;

	for (n = 0; n < 32; n++) {
		if (!((ts = inb(port + EP_W1_TXSTATUS)) & TX_DONE))
			break;
		outb(port + EP_W1_TXSTATUS, 0);
		sc->es_if.if_oerrors++;
		if (ts & (TX_JABBER | TX_UNDERRUN)) {
			ep_cmd(port, C_TXRESET);
			ep_cmd(port, C_TXENABLE);
			sc->es_oactive = 0;
		} else if (ts & TX_MAXCOLL) {
			sc->es_if.if_collisions += 16;
			ep_cmd(port, C_TXENABLE);
		}
	}
}

/*
 * Read totlen bytes of a frame from the receive FIFO into mbufs, after
 * a pointer to the interface, as the protocols' input queues expect.
 * Each mbuf but the last gets an even number of bytes.
 */
static struct mbuf *
ep_get(struct ep_softc *sc, register int totlen)
{
	register struct mbuf *m;
	struct mbuf *top = 0, *tail = 0;
	register int len;
	int off, fifo = sc->es_port + EP_W1_FIFO;
	char *cp;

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
		if (len < totlen)
			len &= ~1;
		m->m_len = off + len;
		cp = mtod(m, char *) + off;
		if (off)
			*mtod(m, struct ifnet **) = &sc->es_if;
		insw(fifo, (char ANYSPACE *)cp, len >> 1);
		if (len & 1)
			cp[len - 1] = inw(fifo);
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
 * Take the frames in the receive FIFO.
 */
static void
ep_rint(register struct ep_softc *sc)
{
	register struct mbuf *m;
	register struct ifqueue *inq;
	int port = sc->es_port, rs, len, n;
	struct ether_header eh;

	for (n = 0; n < 16; n++) {
		rs = inw(port + EP_W1_RXSTATUS);
		if (rs & RX_INCOMPLETE)
			break;
		len = (rs & RX_LEN) - sizeof eh;
		if ((rs & RX_ERROR) || len < 0 || len > ETHERMTU) {
			sc->es_if.if_ierrors++;
			ep_cmd(port, C_RXDISCARD);
			continue;
		}
		insw(port + EP_W1_FIFO, (char ANYSPACE *)&eh, sizeof eh / 2);
		sc->es_if.if_ipackets++;
		m = ep_get(sc, len);
		ep_cmd(port, C_RXDISCARD);
		if (m == 0)
			continue;
		switch (ntohs(eh.ether_type)) {
		case ETHERTYPE_IP:
			schednetisr(NETISR_IP);
			inq = &ipintrq;
			break;
		case ETHERTYPE_ARP:
			arpinput(&sc->es_ac, m);
			continue;
		default:
			m_freem(m);
			continue;
		}
		if (IF_QFULL(inq)) {
			IF_DROP(inq);
			m_freem(m);
			continue;
		}
		IF_ENQUEUE(inq, m);
	}
}

/*
 * Service the card.  Called at splimp.  Returns how many times the card
 * was found to want something.  The card's request to the 8259 is
 * edge-triggered.  If the card still wants service at the end, its
 * interrupt mask is cleared and set again, so the 8259 sees a new edge.
 */
static int
ep_service(register struct ep_softc *sc)
{
	register int port = sc->es_port, st, n;

	if (!(sc->es_if.if_flags & IFF_RUNNING))
		return (0);
	for (n = 0; n < 10; n++) {
		if (!((st = inw(port + EP_STATUS)) & EP_IMASK))
			break;
		if (st & S_RXDONE)
			ep_rint(sc);
		if (st & S_TXDONE)
			ep_txstat(sc);
		if (st & S_TXAVAIL) {
			ep_cmd(port, C_TXAVAIL | TXAVAIL_OFF);
			ep_cmd(port, C_ACK | S_TXAVAIL);
			ep_start(sc);
		}
		if (st & S_FAILED) {
			printf("ep%d: adapter failure\n", sc->es_if.if_unit);
			sc->es_if.if_oerrors++;
			ep_setup(sc);
			ep_start(sc);
		}
	}
	ep_cmd(port, C_ACK | S_LATCH | S_REQ);
	if (inw(port + EP_STATUS) & EP_IMASK) {
		ep_cmd(port, C_INTRMASK | 0);
		ep_cmd(port, C_INTRMASK | EP_IMASK);
	}
	return (n);
}

/*
 * The card's interrupt handler.  It runs at splimp (setirq).
 */
epintr(unit)
	int unit;
{
	(void) ep_service(&ep_softc[unit]);
}

/*
 * Bring the interface up, once it has an address.
 */
epinit(unit)
	int unit;
{
	register struct ep_softc *sc = &ep_softc[unit];
	register struct ifnet *ifp = &sc->es_if;
	int s;

	if (ifp->if_addrlist == 0)
		return;
	s = splimp();
	ep_setup(sc);
	ifp->if_flags |= IFF_RUNNING;
	ifp->if_timer = 1;
	ep_start(sc);
	splx(s);
}

/*
 * Runs once a second while the interface is running (if_slowtimo).  It
 * does any work whose interrupt was lost, and resets a transmitter that
 * has had no room for EP_TXTIME seconds.
 */
epwatch(unit)
	int unit;
{
	register struct ep_softc *sc = &ep_softc[unit];
	register struct ifnet *ifp = &sc->es_if;
	int s = splimp();

	if (ifp->if_flags & IFF_RUNNING) {
		if (ep_service(sc) == 0)
			sc->es_lost = 0;
		else if (sc->es_lost < 5 && ++sc->es_lost == 5)
			printf("ep%d: interrupts lost: is irq %d right?\n",
			    unit, sc->es_irq);
		if (sc->es_oactive && ++sc->es_txtime > EP_TXTIME) {
			printf("ep%d: transmit timed out\n", unit);
			ifp->if_oerrors++;
			ep_setup(sc);
			ep_start(sc);
		}
		ifp->if_timer = 1;
	}
	splx(s);
}

epoutput(ifp, m0, dst)
	struct ifnet *ifp;
	struct mbuf *m0;
	struct sockaddr *dst;
{
	return (ethoutput(ifp, m0, dst, ep_start));
}

epioctl(ifp, cmd, data)
	register struct ifnet *ifp;
	int cmd;
	caddr_t data;
{
	register struct ifaddr *ifa = (struct ifaddr *)data;
	int s = splimp(), error = 0;

	switch (cmd) {
	case SIOCSIFADDR:
		ifp->if_flags |= IFF_UP;
		epinit(ifp->if_unit);
		if (ifa->ifa_addr.sa_family == AF_INET) {
			((struct arpcom *)ifp)->ac_ipaddr =
			    IA_SIN(ifa)->sin_addr;
			arpwhohas((struct arpcom *)ifp, &IA_SIN(ifa)->sin_addr);
		}
		break;
	case SIOCSIFFLAGS:
		if (!(ifp->if_flags & IFF_UP) && (ifp->if_flags & IFF_RUNNING))
			ep_stop(&ep_softc[ifp->if_unit]);
		else if ((ifp->if_flags & IFF_UP) &&
		    !(ifp->if_flags & IFF_RUNNING))
			epinit(ifp->if_unit);
		break;
	default:
		error = EINVAL;
	}
	splx(s);
	return (error);
}
#endif

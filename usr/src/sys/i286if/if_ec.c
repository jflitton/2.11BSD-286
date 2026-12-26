/*
 * 3Com EtherLink II, the 3C503 (docs/network.md).
 *
 * The card is a DP8390 controller, which dp8390.c drives, and a gate
 * array of 3Com's at 0x400 above it.  Its 8K of buffer memory, from
 * 0x2000 in the controller's addresses, shows in a window at 0xC8000,
 * 0xCC000, 0xD8000 or 0xDC000, which jumpers choose.  The driver uses
 * the window, as NetBSD's does.  A card whose jumpers turn the window off
 * is passed over.  (The gate array can also move data through a FIFO,
 * but no emulator does that, so it could not be tested.)  The 16-bit
 * card, which has 16K, is used as the 8-bit card is: its second 8K
 * shows in the same window.
 *
 * Jumpers also set the card's I/O port, and the gate array reports
 * which one.  The interrupt request line is the driver's choice: line 5,
 * 9 (2 on an 8-bit slot), 3 or 4, the first without a handler, unless
 * ecirq sets it.  The card's BNC connector is used unless ecaui sets it
 * to use the AUI connector.
 */

#include "ec.h"
#if NEC > 0

#include "param.h"
#include "mbuf.h"
#include "socket.h"

#include "../net/if.h"
#include "../netinet/in.h"
#include "../netinet/if_ether.h"

#include "dp8390reg.h"
#include "dp8390var.h"

/* the gate array's registers, above the controller's */
#define	EC_GA		0x400
#define	EC_PSTR		0x400		/* receive ring's first page */
#define	EC_PSPR		0x401		/* the page after its last */
#define	EC_BCFR		0x403		/* r: the I/O port jumpers */
#define	EC_PCFR		0x404		/* r: the memory window jumpers */
#define	EC_GACFR	0x405		/* configuration */
#define	EC_CTRL		0x406		/* control */
#define	EC_IDCFR	0x408		/* interrupt and DMA lines */
#define	EC_VPTR2	0x40b		/* vector pointer: an address which */
#define	EC_VPTR1	0x40c		/*   maps the boot PROM in place of */
#define	EC_VPTR0	0x40d		/*   the memory when it is read */
#define	EC_NPORT	0x10		/* at the port, and again at EC_GA */

/* CTRL */
#define	CTRL_RST	0x01		/* reset the card */
#define	CTRL_XSEL	0x02		/* the BNC connector, not AUI */
#define	CTRL_EALO	0x04		/* station address PROM at 0-15 */

/* GACFR */
#define	GACFR_ON	0x49		/* the window on memory, from 0x2000; */
					/*   no DMA interrupt */
#define	GACFR_NIM	0x80		/* the controller's interrupt off */

/* IDCFR: the interrupt line, bit 4 for line 2 (9) to bit 7 for 5 */
#define	IDCFR_IRQ(irq)	(0x10 << ((irq) == 9 ? 0 : (irq) - 2))

#define	EC_MEM		0x2000		/* the memory, to the controller */
#define	EC_MEMSIZE	0x2000

/*
 * The ports a card can be at, in the order of the bits in BCFR from bit
 * 7 down, and the windows, in the order of the bits in PCFR from bit 7
 * down to 4.  The cards are looked for in this order.
 */
int	ecport[] = { 0x300, 0x310, 0x330, 0x350, 0x250, 0x280, 0x2a0, 0x2e0,
		    0 };
long	ecmem[] = { 0xdc000L, 0xd8000L, 0xcc000L, 0xc8000L };

/*
 * ecirq gives each unit's interrupt request line, or 0 to have the
 * driver choose one of ecirqs.  ecaui is 1 to use a unit's AUI
 * connector.  (patchable: both have a value here, 0, so that they are in
 * the kernel's file)
 */
int	ecirq[NEC] = { 0 };
char	ecirqs[] = { 5, 9, 3, 4, 0 };
int	ecaui[NEC] = { 0 };

struct	dp_softc ec_softc[NEC];

#define	ec_win(sc, addr) \
	((char __far *)UADDR((sc)->ds_sel, (addr) - EC_MEM))

/*
 * Which of ecmem the window is at, from PCFR, which has one bit set.
 */
static int
ec_memidx(int pcfr)
{
	register int n;

	for (n = 0; !(pcfr & 0x80); n++)
		pcfr <<= 1;
	return (n);
}

int	ecintr(), ecinit(), ecwatch();

static void
ec_read(struct dp_softc *sc, u_int addr, char ANYSPACE *buf, int n)
{
	bcopy(ec_win(sc, addr), buf, n);
}

/*
 * Copy the frame in the mbuf chain m to the transmit buffer, padded to
 * Ethernet's minimum with zeros, and free the chain.  Returns the
 * frame's length.
 */
static int
ec_put(struct dp_softc *sc, struct mbuf *m)
{
	register struct mbuf *mp;
	register u_int addr = sc->ds_tx << 8;
	int len;

	for (mp = m; mp; mp = mp->m_next) {
		bcopy(mtod(mp, char *), ec_win(sc, addr), mp->m_len);
		addr += mp->m_len;
	}
	m_freem(m);
	len = addr - (sc->ds_tx << 8);
	if (len < ETHERMIN + sizeof(struct ether_header)) {
		bzero(ec_win(sc, addr),
		    ETHERMIN + sizeof(struct ether_header) - len);
		len = ETHERMIN + sizeof(struct ether_header);
	}
	return (len);
}

/*
 * Is the card's memory in its window?  Something else there, such as
 * another card's ROM, would not keep what is written.
 */
static int
ec_memok(struct dp_softc *sc)
{
	register u_short __far *p;
	register u_int i;

	p = (u_short __far *)ec_win(sc, EC_MEM);
	for (i = 0; i < EC_MEMSIZE / 2; i++)
		p[i] = i * 7 + 1;
	for (i = 0; i < EC_MEMSIZE / 2; i++)
		if (p[i] != (u_short)(i * 7 + 1))
			return (0);
	bzero(p, EC_MEMSIZE);
	return (1);
}

/*
 * Is there a card at the port ecport[i]?  The gate array names the port
 * the card is at, and the station address starts with one of 3Com's
 * prefixes.  If there is no card, the one register the probe changed is
 * set back.
 */
static int
ecprobe(struct dp_softc *sc, int unit, int i)
{
	register int port = ecport[i], n;
	int pcfr, ctrl, xsel = ecaui[unit] ? 0 : CTRL_XSEL;
	u_char *a = sc->ds_addr;

	if (PORTBUSY(port, EC_NPORT) || PORTBUSY(port + EC_GA, EC_NPORT) ||
	    inb(port + EC_BCFR) != (0x80 >> i))
		return (0);
	pcfr = inb(port + EC_PCFR);
	if ((pcfr & 0x0f) || (pcfr & (pcfr - 1)))
		return (0);
	ctrl = inb(port + EC_CTRL);
	outb(port + EC_CTRL, CTRL_RST | xsel);
	outb(port + EC_CTRL, xsel);
	outb(port + EC_CTRL, CTRL_EALO | xsel);
	for (n = 0; n < 6; n++)
		a[n] = inb(port + n);
	if (!(a[0] == 0x02 && a[1] == 0x60 && a[2] == 0x8c) &&
	    !(a[0] == 0x00 && a[1] == 0x20 && a[2] == 0xaf)) {
		outb(port + EC_CTRL, ctrl);
		return (0);
	}
	outb(port + EC_CTRL, xsel);
	if (pcfr == 0) {
		printf("ec at 0x%x: shared memory off\n", port);
		return (0);
	}
	sc->ds_port = port;

	/*
	 * The 16-bit card keeps the controller's word transfer bit set.
	 */
	dp_quiet(port, 0);
	outb(port + DP_CR, CR_NODMA | CR_PAGE2 | CR_STP);
	sc->ds_flags = inb(port + DP_DCR2) & DCR_WTS;
	outb(port + DP_CR, CR_NODMA | CR_STP);
	sc->ds_dcr = DCR_SET | sc->ds_flags;
	dp_quiet(port, sc->ds_dcr);

	sc->ds_tx = EC_MEM >> 8;
	sc->ds_pstart = sc->ds_tx + DP_TXPAGES;
	sc->ds_pstop = (EC_MEM + EC_MEMSIZE) >> 8;
	outb(port + EC_PSTR, sc->ds_pstart);
	outb(port + EC_PSPR, sc->ds_pstop);
	outb(port + EC_VPTR2, 0xff);		/* 0xffff0, never read */
	outb(port + EC_VPTR1, 0xff);
	outb(port + EC_VPTR0, 0x00);
	outb(port + EC_GACFR, GACFR_ON | GACFR_NIM);

	n = ec_memidx(pcfr);
	sc->ds_sel = GDTALLOC(ecmem[n], EC_MEMSIZE - 1);
	if (!ec_memok(sc)) {
		printf("ec at 0x%x: no memory at 0x%lx\n", port, ecmem[n]);
		return (0);
	}
	return (1);
}

/*
 * Find the cards at boot (called from net_sys.c).  Returns how many.
 */
ecattach()
{
	register struct dp_softc *sc;
	register int i;
	char *ip;
	int unit = 0, irq;

	for (i = 0; ecport[i] && unit < NEC; i++) {
		sc = &ec_softc[unit];
		if (!ecprobe(sc, unit, i))
			continue;
		if ((irq = ecirq[unit]) != 0) {
			if (irq == 2)
				irq = 9;
			if (SETIRQ(irq, IPL_IMP, ecintr, unit) < 0)
				irq = 0;
		} else
			for (ip = ecirqs; (irq = *ip) != 0; ip++)
				if (SETIRQ(irq, IPL_IMP, ecintr, unit) >= 0)
					break;
		if (irq == 0) {
			printf("ec%d at 0x%x: no free irq\n", unit,
			    sc->ds_port);
			continue;
		}
		sc->ds_irq = irq;
		outb(sc->ds_port + EC_IDCFR, IDCFR_IRQ(irq));
		/*
		 * The controller's interrupt goes to the line from here
		 * on.  The controller asks for none until dp_init.
		 */
		outb(sc->ds_port + EC_GACFR, GACFR_ON);
		printf("ec%d at 0x%x irq %d: %s, 8K at 0x%lx, %s\n", unit,
		    sc->ds_port, irq, ether_sprintf(sc->ds_addr),
		    ecmem[ec_memidx(inb(sc->ds_port + EC_PCFR))],
		    ecaui[unit] ? "AUI" : "BNC");
		sc->ds_read = ec_read;
		sc->ds_put = ec_put;
		dp_attach(sc, "ec", unit, ecinit, ecwatch);
		PORTCLAIM(sc->ds_port, EC_NPORT);
		PORTCLAIM(sc->ds_port + EC_GA, EC_NPORT);
		unit++;
	}
	return (unit);
}

ecinit(unit)
	int unit;
{
	dp_init(&ec_softc[unit]);
}

ecintr(unit)
	int unit;
{
	dp_intr(&ec_softc[unit]);
}

ecwatch(unit)
	int unit;
{
	dp_watch(&ec_softc[unit]);
}
#endif

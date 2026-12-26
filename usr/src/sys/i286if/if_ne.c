/*
 * NE1000, NE2000 and compatible Ethernet cards (docs/network.md).
 *
 * The card is a DP8390 controller, or a clone of one, which dp8390.c
 * drives, with buffer memory that only the controller can reach.  Frames
 * move between the host and that memory through the card's data port,
 * by what the controller calls remote DMA.  The card adds two ports to
 * the controller's 16: the data port and a reset port.
 *
 * Cards sold as NE2000-compatible differ from each other and from the
 * NE2000.  So the probe tests what each card does instead of going by
 * its name:
 *
 * - The station address PROM is read a byte at a time.  A card with a
 *   16-bit data path gives each byte twice; an 8-bit card gives it once.
 * - A card whose PROM reads doubled is tried 16 bits at a time first.
 *   A real 16-bit card reaches its memory only that way: a byte at a
 *   time, the controller moves data on the low 8 of its 16 data lines.
 *   The card is used 16 bits at a time if the PROM reads right that way
 *   and memory is found.  On a 16-bit card in an 8-bit slot, each half
 *   of a word the host moves takes a whole word of the card's memory,
 *   so the PROM reads as every other byte.  An 8-bit card that drops
 *   the high half of each word fails the memory test.
 * - Otherwise the data port is used a byte at a time: with the 286's
 *   rep insb and rep outsb if they pass a check, or with a loop.
 * - The buffer memory is found by writing to it, in the mode being
 *   tried.  The layouts tried are 32K at 0x4000 (some NE2000
 *   emulations), 16K at 0x4000 (the NE2000), 8K at 0x2000 (the NE1000),
 *   and memory from 0x100 (Cabletron's).  Every 8K block of a layout is
 *   written before any is read back, so that memory which repeats is
 *   not mistaken for more memory.
 * - The interrupt request line is found by making the card request an
 *   interrupt, unless neirq sets the line.
 */

#include "ne.h"
#if NNE > 0

#include "param.h"
#include "mbuf.h"
#include "socket.h"

#include "../net/if.h"
#include "../netinet/in.h"
#include "../netinet/if_ether.h"

#include "dp8390reg.h"
#include "dp8390var.h"

/* the card's own ports */
#define	NE_DATA		0x10		/* data port: remote DMA */
#define	NE_RESET	0x1f		/* a read resets the card */
#define	NE_NPORT	0x20

/*
 * neport lists the I/O ports to probe for cards, in order.  neirq gives
 * each unit's interrupt request line, or 0 to have the probe find it.
 * A card set to line 2 requests on line 9.  (patchable: neirq has a value
 * here, 0, so that it is in the kernel's file)
 */
int	neport[] = { 0x300, 0x280, 0x320, 0x340, 0x360, 0 };
int	neirq[NNE] = { 0 };
#define	NE_IRQ		3		/* if it cannot be found */

struct	dp_softc ne_softc[NNE];

/* ds_flags */
#define	NS_WORD		0x01		/* 16 bits at a time */
#define	NS_FAST		0x02		/* rep insb and rep outsb */

/*
 * The memory layouts to try, in order.  Each gives the first page and
 * the page after the last.
 */
static struct nemem {
	u_char	nm_start, nm_stop;
} nemem[] = {
	{ 0x40, 0xc0 },
	{ 0x40, 0x80 },
	{ 0x20, 0x40 },
	{ 0x01, 0x40 },
	{ 0x01, 0x20 },
	{ 0, 0 }
};

int	neintr(), neinit(), newatch();

/*
 * Start a remote DMA of count bytes at addr in the card's memory.  This
 * also starts the controller, because some clones do no remote DMA while
 * the controller is stopped.  Until dp8390.c sets the controller up, the
 * receiver is off and the transmitter is in loopback, so starting the
 * controller does nothing else.
 */
static void
ne_rdma(int port, u_int addr, u_int count, int cmd)
{
	outb(port + DP_CR, CR_NODMA | CR_STA);
	outb(port + DP_ISR, ISR_RDC);
	outb(port + DP_RBCR0, count);
	outb(port + DP_RBCR1, count >> 8);
	outb(port + DP_RSAR0, addr);
	outb(port + DP_RSAR1, addr >> 8);
	outb(port + DP_CR, cmd | CR_STA);
}

/*
 * Wait for a remote write to finish, that is, for the card to take every
 * byte.  (The driver does not wait for a remote read: some clones never
 * report that one is done.)
 */
static int
ne_rdcwait(int port)
{
	register int i;

	for (i = 0; i < DP_SPIN; i++)
		if (inb(port + DP_ISR) & ISR_RDC) {
			outb(port + DP_ISR, ISR_RDC);
			return (1);
		}
	return (0);
}

/*
 * Move n bytes between buf and the data port, in the transfer mode set
 * for the card.  In 16-bit mode an odd last byte goes as half a word.
 */
static void
ne_in(struct dp_softc *sc, char ANYSPACE *buf, int n)
{
	register int port = sc->ds_port + NE_DATA;

	if (sc->ds_flags & NS_WORD) {
		insw(port, buf, n >> 1);
		if (n & 1)
			buf[n - 1] = inw(port);
	} else if (sc->ds_flags & NS_FAST)
		insb(port, buf, n);
	else
		while (--n >= 0)
			*buf++ = inb(port);
}

static void
ne_out(struct dp_softc *sc, char ANYSPACE *buf, int n)
{
	register int port = sc->ds_port + NE_DATA;

	if (sc->ds_flags & NS_WORD) {
		outsw(port, buf, n >> 1);
		if (n & 1)
			outw(port, buf[n - 1] & 0xff);
	} else if (sc->ds_flags & NS_FAST)
		outsb(port, buf, n);
	else
		while (--n >= 0)
			outb(port, *buf++);
}

/*
 * ne_read reads n bytes at addr in the card's memory into buf.  ne_write
 * writes n bytes from buf to addr.  In 16-bit mode the transfer is
 * rounded up to whole words.
 */
static void
ne_read(struct dp_softc *sc, u_int addr, char ANYSPACE *buf, int n)
{
	ne_rdma(sc->ds_port, addr, sc->ds_flags & NS_WORD ? (n + 1) & ~1 : n,
	    CR_RREAD);
	ne_in(sc, buf, n);
	outb(sc->ds_port + DP_ISR, ISR_RDC);
}

static int
ne_write(struct dp_softc *sc, u_int addr, char ANYSPACE *buf, int n)
{
	ne_rdma(sc->ds_port, addr, sc->ds_flags & NS_WORD ? (n + 1) & ~1 : n,
	    CR_RWRITE);
	ne_out(sc, buf, n);
	return (ne_rdcwait(sc->ds_port));
}

/*
 * Copy the frame in the mbuf chain m to the transmit buffer, and free
 * the chain.  Returns the length to send, or -1 if the card did not take
 * the frame.  A frame shorter than Ethernet's minimum is padded with
 * zeros.  In 16-bit mode, an odd byte at the end of one mbuf is held and
 * sent in a word with the first byte of the next.
 */
static int
ne_put(struct dp_softc *sc, struct mbuf *m)
{
	register struct mbuf *mp;
	register int n, len;
	int data = sc->ds_port + NE_DATA, word = sc->ds_flags & NS_WORD;
	int tlen, odd = -1;
	u_char *cp;

	for (len = 0, mp = m; mp; mp = mp->m_next)
		len += mp->m_len;
	tlen = MAX(len, ETHERMIN + sizeof(struct ether_header));
	ne_rdma(sc->ds_port, sc->ds_tx << 8, word ? (tlen + 1) & ~1 : tlen,
	    CR_RWRITE);
	for (mp = m; mp; mp = mp->m_next) {
		if ((n = mp->m_len) <= 0)
			continue;
		cp = mtod(mp, u_char *);
		if (word) {
			if (odd >= 0) {
				outw(data, odd | *cp++ << 8);
				odd = -1;
				n--;
			}
			if (n & 1)
				odd = cp[--n];
		}
		ne_out(sc, (char ANYSPACE *)cp, n);
	}
	if (word) {
		if (odd >= 0) {
			outw(data, odd);
			len++;
		}
		for (; len < tlen; len += 2)
			outw(data, 0);
	} else
		for (; len < tlen; len++)
			outb(data, 0);
	m_freem(m);
	return (ne_rdcwait(sc->ds_port) ? tlen : -1);
}

/*
 * Is there a DP8390 at port?  A DP8390's tally counters go to zero when
 * they are read.  If the counter read does not, the two registers the
 * probe changed are set back.
 */
static int
ne_is8390(int port)
{
	int cr, mar5;

	cr = inb(port + DP_CR);
	if (cr == 0xff)
		return (0);
	outb(port + DP_CR, CR_NODMA | CR_PAGE1 | CR_STP);
	mar5 = inb(port + DP_MAR0 + 5);
	outb(port + DP_MAR0 + 5, 0xff);
	outb(port + DP_CR, CR_NODMA | CR_STP);
	(void) inb(port + DP_CNTR0);
	if (inb(port + DP_CNTR0) != 0) {
		outb(port + DP_CR, cr);
		outb(port + DP_MAR0 + 5, mar5);
		return (0);
	}
	return (1);
}

/*
 * Reset the card: read its reset port and write the value straight back,
 * as some clones need.  The card reports the reset in its interrupt
 * status register.
 */
static int
ne_reset(int port)
{
	register int i;

	outb(port + NE_RESET, inb(port + NE_RESET));
	for (i = 0; i < DP_SPIN; i++)
		if (inb(port + DP_ISR) & ISR_RST)
			break;
	outb(port + DP_ISR, 0xff);
	return (i < DP_SPIN);
}

/*
 * Is there memory from page start up to page stop?  A pattern is written
 * at the start of each 8K block before any block is read back.  pat and
 * got are 16-byte buffers.
 */
static int
ne_memok(struct dp_softc *sc, int start, int stop, char ANYSPACE *pat,
    char ANYSPACE *got)
{
	register int p, i;

	for (p = start; p < stop; p = (p + 0x20) & ~0x1f) {
		for (i = 0; i < 16; i++)
			pat[i] = p + i * 7;
		if (!ne_write(sc, p << 8, pat, 16))
			return (0);
	}
	for (p = start; p < stop; p = (p + 0x20) & ~0x1f) {
		ne_read(sc, p << 8, got, 16);
		for (i = 0; i < 16; i++)
			if (got[i] != (char)(p + i * 7))
				return (0);
	}
	return (1);
}

/*
 * Set the transfer mode to the one flags gives, and leave the card quiet.
 */
static void
ne_mode(struct dp_softc *sc, int flags)
{
	sc->ds_flags = flags;
	sc->ds_dcr = DCR_SET | (flags & NS_WORD ? DCR_WTS : 0);
	dp_quiet(sc->ds_port, sc->ds_dcr);
}

/*
 * Does the PROM read right 16 bits at a time?  The low byte of each word
 * must be the byte at its address, which prom holds as it was read a
 * byte at a time.  prom and got are 32-byte buffers.
 */
static int
ne_promok(struct dp_softc *sc, char ANYSPACE *prom, char ANYSPACE *got)
{
	register int i;

	ne_read(sc, 0, got, 32);
	for (i = 0; i < 32; i += 2)
		if (got[i] != prom[i])
			return (0);
	return (1);
}

/*
 * Find the card's memory in the current transfer mode.  Returns the
 * memory's layout, or 0.  pat and got are 16-byte buffers.
 */
static struct nemem *
ne_findmem(struct dp_softc *sc, char ANYSPACE *pat, char ANYSPACE *got)
{
	register struct nemem *nm;

	for (nm = nemem; nm->nm_start; nm++)
		if (ne_memok(sc, nm->nm_start, nm->nm_stop, pat, got))
			return (nm);
	return (0);
}

/*
 * Do rep insb and rep outsb work?  64 bytes are written with rep outsb
 * and read back with a loop, then written with the loop and read back
 * with rep insb.  (The PROM and the memory were read with the loop.)
 * The card is in byte mode.
 */
static int
ne_fastok(struct dp_softc *sc, char ANYSPACE *pat, char ANYSPACE *got)
{
	register int i, pass;
	int ok = 1;

	for (pass = 0; pass < 2; pass++) {
		for (i = 0; i < 64; i++)
			pat[i] = i * 13 + 7 + pass * 101;
		sc->ds_flags = pass ? 0 : NS_FAST;
		if (!ne_write(sc, sc->ds_tx << 8, pat, 64))
			ok = 0;
		sc->ds_flags = pass ? NS_FAST : 0;
		ne_read(sc, sc->ds_tx << 8, got, 64);
		for (i = 0; i < 64; i++)
			if (got[i] != pat[i])
				ok = 0;
	}
	sc->ds_flags = 0;
	return (ok);
}

/*
 * Read the interrupt request registers of both 8259s.
 */
static u_int
ne_irr()
{
	register u_int irr;

	outb(0x20, 0x0a);
	irr = inb(0x20);
	outb(0xa0, 0x0a);
	return (irr | inb(0xa0) << 8);
}

/*
 * Which interrupt line does the card use?  The card is made to request
 * an interrupt: the end of a remote write of two bytes to its transmit
 * buffer raises one.  The card's line is the one set in the 8259s'
 * request registers just then, and clear before and after.  The line is
 * masked, since it has no handler yet, so the request stays pending.
 * (Other drivers make the card request with a remote read of no bytes,
 * which is done as soon as the read starts.  But an emulated card may only
 * pulse its line for that, which leaves no request behind.)  The test
 * runs twice, to be sure.
 *
 * An 8259 drops a request that was not serviced when the card drops its
 * line.  QEMU's 8259 keeps the request until it is serviced.  So if the
 * only line requested is still set at the end, it is taken for the card's
 * at once: a second try could not see it change.
 *
 * Returns -1 if no single line is found.  The controller is in the
 * transfer mode neprobe chose.
 */
static int
ne_findirq(struct dp_softc *sc)
{
	register int port = sc->ds_port;
	u_int before, during, after, got = 0;
	register int n, irq;

	for (n = 0; n < 2; n++) {
		before = ne_irr();
		outb(port + DP_IMR, ISR_RDC);
		ne_rdma(port, sc->ds_tx << 8, 2, CR_RWRITE);
		if (sc->ds_flags & NS_WORD)
			outw(port + NE_DATA, 0);
		else {
			outb(port + NE_DATA, 0);
			outb(port + NE_DATA, 0);
		}
		dp_wait(port, 20);
		during = ne_irr() & ~before & ~(1 << 2); /* 2 is the cascade */
		outb(port + DP_IMR, 0);
		outb(port + DP_ISR, 0xff);
		dp_wait(port, 20);
		after = ne_irr();
		if (n == 0 && during && (during & (during - 1)) == 0 &&
		    (during & after)) {
			got = during;		/* an 8259 like QEMU's */
			break;
		}
		during &= ~after;
		if (during == 0 || (during & (during - 1)) ||
		    (n > 0 && during != got))
			return (-1);
		got = during;
	}
	for (irq = 0; !(got & 1); irq++)
		got >>= 1;
	return (irq);
}

/*
 * Look for a card at port, and find out how it works.  Leaves the card
 * quiet (dp_quiet).
 */
static int
neprobe(struct dp_softc *sc, int port)
{
	char buf[2][64];
	register int i, doubled;
	register struct nemem *nm;

	if (PORTBUSY(port, NE_NPORT) || !ne_is8390(port) || !ne_reset(port))
		return (0);
	sc->ds_port = port;
	ne_mode(sc, 0);

	/*
	 * Read the station address PROM, at 0 in the card's memory.
	 */
	ne_read(sc, 0, buf[0], 32);
	doubled = 1;
	for (i = 0; i < 32; i += 2)
		if (buf[0][i] != buf[0][i + 1])
			doubled = 0;
	for (i = 0; i < 6; i++)
		sc->ds_addr[i] = buf[0][doubled ? i * 2 : i];
	if ((sc->ds_addr[0] & 1) || (sc->ds_addr[0] | sc->ds_addr[1] |
	    sc->ds_addr[2] | sc->ds_addr[3] | sc->ds_addr[4] |
	    sc->ds_addr[5]) == 0) {
		printf("ne at 0x%x: station address %s\n", port,
		    ether_sprintf(sc->ds_addr));
		return (0);
	}

	nm = 0;
	if (doubled) {
		ne_mode(sc, NS_WORD);
		if (ne_promok(sc, buf[0], buf[1]))
			nm = ne_findmem(sc, buf[0], buf[1]);
	}
	if (nm == 0) {
		ne_mode(sc, 0);
		nm = ne_findmem(sc, buf[0], buf[1]);
	}
	if (nm == 0) {
		printf("ne at 0x%x: no buffer memory found\n", port);
		return (0);
	}
	sc->ds_tx = nm->nm_start;
	sc->ds_pstart = nm->nm_start + DP_TXPAGES;
	sc->ds_pstop = nm->nm_stop;

	if (!(sc->ds_flags & NS_WORD) && ne_fastok(sc, buf[0], buf[1]))
		ne_mode(sc, NS_FAST);
	else
		ne_mode(sc, sc->ds_flags);
	return (1);
}

/*
 * Find the cards at boot (called from net_sys.c).  Returns how many.
 */
neattach()
{
	register struct dp_softc *sc;
	register int *pp;
	int unit = 0, irq, found;

	for (pp = neport; *pp && unit < NNE; pp++) {
		sc = &ne_softc[unit];
		if (!neprobe(sc, *pp))
			continue;
		found = 0;
		if ((irq = neirq[unit]) == 0) {
			irq = ne_findirq(sc);
			found = irq >= 0;
			if (!found)
				irq = NE_IRQ;
		} else if (irq == 2)
			irq = 9;
		printf("ne%d at 0x%x irq %d%s: %s, %dK, %s\n", unit,
		    sc->ds_port, irq, neirq[unit] || found ? "" : " (not found)",
		    ether_sprintf(sc->ds_addr), (sc->ds_pstop - sc->ds_tx) / 4,
		    sc->ds_flags & NS_WORD ? "16-bit" :
		    sc->ds_flags & NS_FAST ? "8-bit" : "8-bit, by a loop");
		if (SETIRQ(irq, IPL_IMP, neintr, unit) < 0) {
			printf("ne%d: irq %d is taken\n", unit, irq);
			continue;
		}
		sc->ds_irq = irq;
		sc->ds_read = ne_read;
		sc->ds_put = ne_put;
		dp_attach(sc, "ne", unit, neinit, newatch);
		PORTCLAIM(sc->ds_port, NE_NPORT);
		unit++;
	}
	return (unit);
}

neinit(unit)
	int unit;
{
	dp_init(&ne_softc[unit]);
}

neintr(unit)
	int unit;
{
	dp_intr(&ne_softc[unit]);
}

newatch(unit)
	int unit;
{
	dp_watch(&ne_softc[unit]);
}
#endif

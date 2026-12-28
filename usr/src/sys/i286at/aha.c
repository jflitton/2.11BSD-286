/*
 * The Adaptec AHA-1540 and AHA-1542 SCSI host adapters, models B, C, CF
 * and CP, and the AHA-1640, which is a 1540 for Micro Channel.  This
 * file drives the adapter itself.  sd.c drives the disks on it, and st.c
 * the tapes.
 *
 * The driver handles one adapter.  It tries the six base addresses the
 * adapter can use and takes the first one where an adapter answers.
 * At each address it reads the adapter's status before it writes
 * anything, so it passes quickly over another card's ports.  It reads the
 * IRQ and DMA channel from the adapter.  The adapter is an AT bus
 * master: it moves data to and from memory itself.  So it is given
 * physical addresses, and no data is copied.  For the same reason the
 * mailboxes and the CCBs (command control blocks), which are in the
 * kernel's data segment, are passed to it as addresses from fartophys.
 *
 * Each driver has its own CCB, and at most one SCSI command out in it
 * at a time.  The driver fills the CCB with ahafill, or with ahaseg and
 * ahafillsegs when the data is in pieces.  It adds the command's bytes
 * and passes the CCB to ahago or ahapoll.  A disk command and a tape
 * command can be out at the same time.  A target disconnects from the
 * bus while it works, so a tape that takes minutes to rewind does not
 * hold up the disks.
 */
#include "sd.h"
#include "st.h"
#if NSD > 0 || NST > 0
#include "param.h"
#include "systm.h"
#include "kernel.h"
#include "errno.h"
#include "ahareg.h"

/*
 * The base addresses to look for the adapter at, in order, up to the
 * first 0.  (patchable)
 */
int	ahaports[] = { 0x330, 0x334, 0x230, 0x234, 0x130, 0x134, 0 };

/*
 * Bits that are always 0 in the status and in the interrupt flags
 * (AHA_STAT, AHA_INTR).
 */
#define	ST_UNUSED	0x02
#define	IF_UNUSED	0x70

#define	SPIN	300000L		/* polls of a port: about 2 s on a 25 MHz 286 */

/*
 * Seconds a command may be out before the adapter and the SCSI bus are
 * reset, unless the driver passes its own limit to ahago.  (patchable)
 */
int	ahatimeout = 30;

/*
 * Test switches, for code that otherwise runs only when hardware fails.
 * The value is a sum of these bits:
 *	1	the 20th interrupt is ignored, as if it never arrived.
 *	2	the 30th command is never given to the adapter.
 *	4	the first command that carries several of a disk's
 *		transfers fails each time it is tried (sdintr).
 *	8	a finished command is not handled until the next clock
 *		tick, as if the disk took that long.  Transfers then
 *		queue up behind the one that is out, as they do on a real
 *		disk but not on an emulator.
 * (patchable)
 */
int	ahatest = 0;

extern	u_short mcabus;		/* the bus is Micro Channel (mch_start.s) */

static struct mbox ahamb[2 * AHA_NMBOX];	/* out, then in */
static u_char ahainq[36];		/* a target's INQUIRY reply */

static struct {
	int	a_base;
	int	a_irq;
	int	a_dma;
	int	a_id;		/* the adapter's own SCSI id */
	char	a_state;
	char	a_mbo, a_mbi;	/* next mailbox out to fill, next in to read */
	char	a_warned;
	u_char	a_board[4];
	u_char	a_xbios[2];
} aha;
#define	A_UNKNOWN	0	/* a_state: not probed yet */
#define	A_ABSENT	1
#define	A_PRESENT	2

/*
 * The commands that are out, at most one per driver's CCB.  r_pa is the
 * CCB's physical address, which the adapter hands back when the command
 * is done; 0 means the slot is free.  r_done is the function to call when
 * the command is done.  r_ticks is the seconds the command has been out,
 * and r_limit the seconds it may be out.
 */
#define	AHA_NRUN	2		/* one for sd, one for st */
static struct aharun {
	long	r_pa;
	int	(*r_done)();
	int	r_ticks;
	int	r_limit;
} aharun[AHA_NRUN];

static int ahaintr(), ahawatch(), ahacmd(), ahalate();

/* Is a command out? */
static int
ahabusy()
{
	register struct aharun *rp;

	for (rp = aharun; rp < &aharun[AHA_NRUN]; rp++)
		if (rp->r_pa)
			return (1);
	return (0);
}

/*
 * How the adapter shares the AT bus.  When the SCSI bus is as fast as
 * the AT bus, this sets a disk's speed.  There are three values: the
 * microseconds the adapter holds the bus (bus on, 2 to 15); the
 * microseconds the adapter then leaves the bus free (bus off, 1 to 64,
 * in steps of 4); and its transfer speed on the bus in tenths of a
 * megabyte a second.  A speed of 0 keeps the speed that the adapter's
 * switches or its own setup program set.
 *
 * The defaults, 11 and 4, are the adapter's own.  A real disk read 32K
 * at a time gave 2.03 MB/s at 7 and 5, 2.38 at 11 and 4, and 2.77 at 15
 * and 1.  Other drivers for this adapter use 7 and 5 so that a diskette
 * drive's DMA is not kept waiting.  This kernel's diskette driver
 * (fl.c) was added after these values were chosen.
 *
 * At 5 MB/s each byte moved keeps the processor off the bus for 200 ns,
 * however the time is split.  But with 15 and 1 the processor gets the
 * bus only a sixteenth of the time while a transfer lasts, and a 64K
 * transfer lasts 14 ms.  An interrupt handler then takes sixteen times
 * as long, and a serial port with no FIFO can lose input.  Memory
 * refresh gets no time either; that is why 15 is the maximum.
 *
 * sysctl sets the three values (machdep.aha_buson, aha_busoff,
 * aha_speed).  The values are sent to the adapter again each time the
 * adapter is reset.  A speed the machine's memory cannot keep up with
 * corrupts the data read and written.
 */
static int ahatune[3] = { 11, 4, 0 };
static u_char ahaspeeds[] = { 50, 67, 80, 100, 57 };	/* AC_SPEED's codes */

/*
 * Send one of the three values to the adapter.  Returns 0 if the
 * adapter accepted the value.  A speed of 0 is not sent.
 */
static int
ahaset(which, v)
	int which, v;
{
	static u_char cmd[] = { AC_BUSON, AC_BUSOFF, AC_SPEED };
	u_char c[2], r[1];
	register int i;

	if (which == 2) {
		if (v == 0)
			return (0);
		for (i = 0; ahaspeeds[i] != v; i++)
			if (i == sizeof (ahaspeeds) - 1)
				return (-1);
		v = i;
	}
	c[0] = cmd[which];
	c[1] = v;
	return (ahacmd(c, 2, r, 0));
}

static
put3(p, v)
	register u_char *p;
	long v;
{
	p[0] = v >> 16;
	p[1] = v >> 8;
	p[2] = v;
}

/*
 * Wait until the bits of port selected by mask include all of allof and
 * none of noneof.  Returns 0, or -1 if that does not happen within
 * spins reads of the port.
 */
static int
ahawait(port, mask, allof, noneof, spins)
	int port, mask, allof, noneof;
	register long spins;
{
	register int v;

	while (--spins >= 0) {
		v = inb(port) & mask;
		if ((v & allof) == allof && (v & noneof) == 0)
			return (0);
	}
	return (-1);
}

/*
 * Give the adapter a command of n bytes and read nin bytes of reply.
 * Returns 0, or a negative number that shows which step failed.
 */
static int
ahacmd(cmd, n, reply, nin)
	u_char *cmd, *reply;
	int n, nin;
{
	register int b = aha.a_base;
	register int i;
	long spins;
	int s;

	for (i = 0; i < n; i++) {
		if (ahawait(b + AHA_STAT, ST_CDF, 0, ST_CDF, SPIN))
			return (-1);
		outb(b + AHA_DATA, cmd[i]);
	}
	for (i = 0; i < nin; i++) {
		for (spins = SPIN; spins > 0; spins--) {
			if (inb(b + AHA_STAT) & ST_DF)
				break;
			if (inb(b + AHA_INTR) & IF_HACC)
				goto done;	/* ended before the whole reply */
		}
		if (spins == 0)
			return (-2);
		reply[i] = inb(b + AHA_DATA);
	}
done:
	if (ahawait(b + AHA_INTR, IF_HACC, IF_HACC, 0, SPIN))
		return (-3);
	s = inb(b + AHA_STAT);
	outb(b + AHA_CTRL, CTRL_IRST);
	if (s & ST_INVDCMD)
		return (-4);
	return (i < nin ? -5 : 0);
}

/*
 * Reset the adapter, and the SCSI bus too if how is CTRL_SCRST.  Then
 * set the adapter up for SCSI commands.  Returns 0 on success, or -1 if
 * there is no adapter at the address.  If there is an adapter that
 * cannot be used, prints why and returns a positive number.
 */
static int
ahasetup(how)
	int how;
{
	register int b = aha.a_base;
	u_char c[5], r[4];
	long spins;
	int e, n;

	if (inb(b + AHA_STAT) == 0xFF)
		return (-1);		/* nothing answers there */
	outb(b + AHA_CTRL, how | CTRL_SRST | CTRL_IRST);
	for (spins = SPIN / 20; spins > 0; spins--)
		(void) inb(b + AHA_STAT);
	if (ahawait(b + AHA_STAT, ST_MASK, ST_INIT | ST_IDLE,
	    ST_STST | ST_DIAGF | ST_INVDCMD | ST_DF | ST_CDF, 10 * SPIN))
		return (-1);		/* some other device is there */
	/*
	 * After a reset of the adapter alone, no interrupt flag is set, or
	 * some other device is there.  After a reset of the SCSI bus too,
	 * the adapter may have set the flag that says so.  Clear it.
	 * FreeBSD's and NetBSD's drivers do not take a flag for a fault
	 * after a reset either.
	 */
	if (how & CTRL_SCRST)
		outb(b + AHA_CTRL, CTRL_IRST);
	else if (inb(b + AHA_INTR) & IF_MASK)
		return (-1);
	c[0] = AC_INQUIRY;
	if (ahacmd(c, 1, aha.a_board, 4))
		return (-1);

	/*
	 * A C, CF or CP whose BIOS uses 255-head translation keeps its
	 * mailboxes locked.  This stops a driver that does not know that
	 * translation from using the disk.  The mailboxes are unlocked
	 * with the lock code AC_EXTBIOS returns.  Older adapters do not
	 * know the command.
	 */
	c[0] = AC_EXTBIOS;
	if (ahacmd(c, 1, aha.a_xbios, 2) == 0 &&
	    ((aha.a_xbios[0] & XB_XLATE) || aha.a_xbios[1])) {
		c[0] = AC_MBENABLE;
		c[1] = 0;
		c[2] = aha.a_xbios[1];
		if (e = ahacmd(c, 3, r, 0))
			printf("aha: mailbox unlock failed (%d)\n", e);
	} else
		aha.a_xbios[0] = aha.a_xbios[1] = 0;

	c[0] = AC_RETCONF;
	if (e = ahacmd(c, 1, r, 3)) {
		printf("aha: at 0x%x: no configuration (%d)\n", b, e);
		return (1);
	}
	aha.a_dma = r[0] & 0x80 ? 7 : r[0] & 0x40 ? 6 : r[0] & 0x20 ? 5 :
	    r[0] & 0x01 ? 0 : -1;
	/*
	 * An AHA-1640 has no DMA channel.  Its slot's register 5 has its
	 * arbitration level, 0 to 7, which says how it competes for the
	 * bus (NetBSD's aha_mca.c).
	 */
	for (n = 0; mcabus && n < 8; n++)
		if (mcapos(n, 0) == 0x1F && mcapos(n, 1) == 0x0F)
			aha.a_dma = mcapos(n, 5) & 0x0F;
	aha.a_irq = r[1] & 0x01 ? 9 : r[1] & 0x02 ? 10 : r[1] & 0x04 ? 11 :
	    r[1] & 0x08 ? 12 : r[1] & 0x20 ? 14 : r[1] & 0x40 ? 15 : -1;
	aha.a_id = r[2] & 7;
	if (aha.a_dma < 0 || aha.a_irq < 0) {
		printf("aha: at 0x%x: no irq or dma set\n", b);
		return (2);
	}
	/*
	 * The adapter uses its DMA channel only to request the bus.  The
	 * DMA controller does not drive the channel, so put the channel
	 * in cascade mode.  On Micro Channel the DMA controller has no part
	 * in it.
	 */
	if (mcabus)
		;
	else if (aha.a_dma) {
		outb(0xD6, 0xC0 | aha.a_dma - 4);
		outb(0xD4, aha.a_dma - 4);
	} else {
		outb(0x0B, 0xC0);
		outb(0x0A, 0);
	}
	for (e = 0; e < 3; e++)
		(void) ahaset(e, ahatune[e]);

	bzero(ahamb, sizeof (ahamb));
	aha.a_mbo = aha.a_mbi = 0;
	c[0] = AC_MBINIT;
	c[1] = AHA_NMBOX;
	put3(&c[2], fartophys(ahamb));
	if (e = ahacmd(c, 5, r, 0)) {
		printf("aha: at 0x%x: mailbox init failed (%d)\n", b, e);
		return (3);
	}
	return (0);
}

/*
 * Could an idle adapter be at port b?  Only the status and the
 * interrupt flags are read, as in NetBSD's aha_find, so another card at
 * the port is left alone.  An adapter that is not busy has none of
 * these status bits set, and none of the unused interrupt flags.  An
 * empty port reads 0xFF on most machines, but other values on some.
 * ahasetup would write a reset to such a port and then wait for an
 * adapter there, for 17 s on a 25 MHz 286.
 */
static int
ahalooks(b)
	register int b;
{
	register int s = inb(b + AHA_STAT);

	return (s != 0 && (s & (ST_STST | ST_CDF | ST_UNUSED)) == 0 &&
	    (inb(b + AHA_INTR) & IF_UNUSED) == 0);
}

/*
 * Convert the speed byte b that the adapter reports into tenths of a
 * megabyte a second, for reading memory (wr 0) or writing it (wr 1).
 * The byte is either one of AC_SPEED's five codes, or, with its top bit
 * set, the timing of a bus cycle.  In the timing form, bits 4-6 give the
 * read pulse and bits 0-2 the write pulse, each 100 ns plus 50 ns per
 * count.  Bit 3 gives the pause after the pulse: 150 ns if set, else
 * 100 ns.  A cycle moves two bytes.  An adapter set up by its own setup
 * program reports the timing form.  Any other byte gives 0.
 * (Technical reference, 5-6.)
 */
static int
aharate(b, wr)
	register int b;
	int wr;
{
	if (b < sizeof (ahaspeeds))
		return (ahaspeeds[b]);
	if (!(b & 0x80))
		return (0);
	return (20000 / (100 + 50 * ((wr ? b : b >> 4) & 7) +
	    (b & 0x08 ? 150 : 100)));
}

/*
 * The transfer rate the adapter and a target negotiated.  The adapter
 * knows it once it has sent the target a command.  Returns the rate in
 * tenths of a megabyte a second if the transfer is synchronous, 0 if it
 * is not, or -1 if the adapter will not say.  The adapter is asked only
 * when no command is out; otherwise this returns -1.  On the C series the
 * period counts from 100 ns, by its technical reference (5-11).  On a
 * real CF, that rule gave the rate the disk said it had agreed to.  On a
 * B the period counts from 200 ns, as other drivers have it.  Called at
 * splbio.
 */
ahasync(target)
	int target;
{
	u_char c[2], r[16];
	register int v;

	if (ahabusy())
		return (-1);
	c[0] = AC_RETSETUP;
	c[1] = sizeof (r);
	if (ahacmd(c, 2, r, sizeof (r)))
		return (-1);
	v = r[8 + target];
	if (!(v & 0x80))
		return (0);
	return (10000 / ((aha.a_board[0] >= 'D' ? 100 : 200) +
	    50 * (v >> 4 & 7)));
}

/*
 * The sysctl handler for ahatune.  A read returns the value the adapter
 * reports, if there is an adapter and no command is out.  Otherwise the
 * read returns the value last sent.  A new value is sent only between
 * commands, so a write may fail with EBUSY and need trying again.
 */
ahasysctl(which, oldp, oldlenp, newp, newlen)
	int which;
	void __far *oldp;
	size_t *oldlenp;
	void __far *newp;
	size_t newlen;
{
	u_char c[2], r[4];
	int v, e, s, idle;

	v = ahatune[which];
	s = splbio();
	idle = aha.a_state == A_PRESENT && !ahabusy();
	c[0] = AC_RETSETUP;
	c[1] = sizeof (r);
	if (idle && ahacmd(c, 2, r, sizeof (r)) == 0)
		v = which < 2 ? r[2 + which] : aharate(r[1], 0);
	splx(s);
	if (e = sysctl_int(oldp, oldlenp, newp, newlen, &v))
		return (e);
	if (!newp)
		return (0);
	if (which == 0 && (v < 2 || v > 15) ||
	    which == 1 && (v < 1 || v > 64) || which == 2 && v == 0)
		return (EINVAL);
	s = splbio();
	if (aha.a_state != A_PRESENT)
		e = ENXIO;
	else if (ahabusy())
		e = EBUSY;
	else if (ahaset(which, v))
		e = which == 2 ? EINVAL : EIO;
	else
		ahatune[which] = v;
	splx(s);
	return (e);
}

/*
 * Find the adapter, on the first call.  Returns 0 if there is one.
 * Called at splbio.
 */
ahaattach()
{
	register int i, e;
	register char *name;
	u_char c[2], r[4];

	if (aha.a_state != A_UNKNOWN)
		return (aha.a_state != A_PRESENT);
	aha.a_state = A_ABSENT;
	for (i = 0; ahaports[i]; i++) {
		aha.a_base = ahaports[i];
		if (!portbusy(aha.a_base, 4) && ahalooks(aha.a_base) &&
		    (e = ahasetup(0)) >= 0)
			break;
	}
	if (ahaports[i] == 0 || e != 0)
		return (1);
	portclaim(aha.a_base, 4);
	/* Each 1540 is the matching 1542 without a diskette controller. */
	switch (aha.a_board[0]) {
	case 'B':
		name = "1640";
		break;
	case 'D':
		name = "1542C";
		break;
	case 'E':
		name = "1542CF";
		break;
	case 'F':
		name = "1542CP";
		break;
	default:
		name = "1542";
	}
	printf("aha: AHA-%s at 0x%x irq %d dma %d id %d", name,
	    aha.a_base, aha.a_irq, aha.a_dma, aha.a_id);
	/* Its AT bus on and off times, and its read/write speed there. */
	c[0] = AC_RETSETUP;
	c[1] = sizeof (r);
	if (ahacmd(c, 2, r, sizeof (r)) == 0) {
		i = aharate(r[1], 0);
		e = aharate(r[1], 1);
		printf(", bus on %d off %d us, %d.%d", r[2], r[3],
		    i / 10, i % 10);
		if (e != i)
			printf("/%d.%d", e / 10, e % 10);
		printf(" MB/s");
	}
	printf("\n");
	aha.a_state = A_PRESENT;
	setirq(aha.a_irq, IPL_BIO, ahaintr, 0);
	timeout(ahawatch, (caddr_t)0, hz);
	return (0);
}

/* The adapter's own SCSI id.  No target can be at that id. */
ahaid()
{
	return (aha.a_id);
}

/* Does the adapter's BIOS use 255 heads and 63 sectors on big disks? */
ahaxlate()
{
	return (aha.a_xbios[0] & XB_XLATE);
}

/*
 * Does the adapter report how many bytes a command did not move, when
 * the CCB asks for that (CCB_RESID)?  The C series does.
 */
aharesid()
{
	return (aha.a_board[0] >= 'D');
}

/*
 * Start filling a CCB for a command of cdblen bytes to target.  The
 * command moves len bytes at physical address addr, in direction dir.
 * The caller then puts the command's bytes in cc_cdb.
 */
ahafill(cp, target, dir, cdblen, addr, len)
	register struct ccb *cp;
	int target, dir, cdblen;
	long addr;
	u_int len;
{
	bzero(cp, sizeof (*cp));
	cp->cc_op = CCB_INITIATOR;
	cp->cc_idlun = target << 5 | dir;
	cp->cc_cdblen = cdblen;
	cp->cc_senselen = AHA_NSENSE;
	put3(cp->cc_datalen, (long)len);
	put3(cp->cc_dataptr, addr);
}

/*
 * The same, for a command whose data is in n separate pieces of memory.
 * The adapter fills or empties them in turn.  The driver calls ahaseg
 * to enter piece i in its list sg, and then ahafillsegs to fill the
 * CCB.
 */
ahaseg(sg, i, addr, len)
	struct ahaseg *sg;
	int i;
	long addr;
	u_int len;
{
	put3(sg[i].sg_len, (long)len);
	put3(sg[i].sg_addr, addr);
}

ahafillsegs(cp, sg, target, dir, cdblen, n)
	struct ccb *cp;
	struct ahaseg *sg;
	int target, dir, cdblen, n;
{
	ahafill(cp, target, dir, cdblen, fartophys(sg),
	    n * sizeof (struct ahaseg));
	cp->cc_op = CCB_PIECES;
}

/* The sense key a target sent with a CCB's command, or -1 if none. */
ahasense(cp, st)
	register struct ccb *cp;
	int st;
{
	if (st == MBI_ERROR && cp->cc_hastat == HS_OK &&
	    cp->cc_tarstat == SS_CHECK)
		return (cp->cc_cdb[cp->cc_cdblen + 2] & 0x0F);
	return (-1);
}

/*
 * Put the CCB at physical address pa in the next free mailbox out, and
 * tell the adapter.  There are more mailboxes than commands that can be
 * out at once.
 */
static
ahambo(pa)
	long pa;
{
	register struct mbox *mb;
	register int i;
	static int count;

	for (i = 0; i < AHA_NMBOX; i++) {
		mb = &ahamb[aha.a_mbo];
		aha.a_mbo = (aha.a_mbo + 1) % AHA_NMBOX;
		if (mb->mb_status == MBO_FREE)
			break;
	}
	if ((ahatest & 2) && ++count == 30)
		return;
	put3(mb->mb_ccb, pa);
	mb->mb_status = MBO_START;
	if (ahawait(aha.a_base + AHA_STAT, ST_CDF, 0, ST_CDF, SPIN))
		printf("aha: not ready\n");
	outb(aha.a_base + AHA_DATA, AC_START);
}

/*
 * Empty the next full mailbox in.  Returns its status and puts its
 * CCB's address in *pa.  Returns MBI_FREE if no mailbox in is full.
 */
static int
ahaget(pa)
	long *pa;
{
	register struct mbox *mb;
	register int i, st;

	for (i = 0; i < AHA_NMBOX; i++) {
		mb = &ahamb[AHA_NMBOX + (aha.a_mbi + i) % AHA_NMBOX];
		if (mb->mb_status != MBI_FREE)
			break;
	}
	if (i == AHA_NMBOX)
		return (MBI_FREE);
	aha.a_mbi = (aha.a_mbi + i + 1) % AHA_NMBOX;
	st = mb->mb_status;
	*pa = (long)mb->mb_ccb[0] << 16 | (u_int)(mb->mb_ccb[1] << 8) |
	    mb->mb_ccb[2];
	mb->mb_status = MBI_FREE;
	return (st);
}

/*
 * The command in the CCB at pa has finished with status st.  Tell its
 * driver.  Called at splbio.
 */
static
ahaend(pa, st)
	long pa;
	int st;
{
	register struct aharun *rp;
	int (*done)();

	for (rp = aharun; rp < &aharun[AHA_NRUN]; rp++)
		if (rp->r_pa && rp->r_pa == pa)
			break;
	if (rp == &aharun[AHA_NRUN] || st == MBI_NOTFOUND) {
		printf("aha: stray completion %d for %X\n", st, pa);
		return;
	}
	done = rp->r_done;
	rp->r_pa = 0;
	(*done)(st);
}

/*
 * Send a driver's CCB.  When the command is done, done(how) is called at
 * splbio.  how is the mailbox status, MBI_..., or one of two others.
 * AHA_LOST means the adapter never answered, and the adapter and the SCSI
 * bus have been reset.  AHA_DEAD means the reset failed too, and nothing
 * more can be sent.  The command may be out secs seconds before it is
 * given up as lost, or ahatimeout seconds if secs is 0.  Called at
 * splbio.
 */
ahago(cp, done, secs)
	struct ccb *cp;
	int (*done)();
	int secs;
{
	register struct aharun *rp;

	if (aha.a_state != A_PRESENT) {
		(*done)(AHA_DEAD);
		return;
	}
	for (rp = aharun; rp->r_pa; rp++)
		if (rp == &aharun[AHA_NRUN - 1])
			panic("ahago");
	rp->r_pa = fartophys(cp);
	rp->r_done = done;
	rp->r_ticks = 0;
	rp->r_limit = secs ? secs : ahatimeout;
	ahambo(rp->r_pa);
}

/*
 * Send a CCB and poll until its command is done.  This is for probing the
 * bus, before there is anything else to do.  If another driver's command
 * ends meanwhile, that command's end goes to its driver.  Returns the
 * mailbox status, or AHA_LOST.  Called at splbio.
 */
ahapoll(cp)
	struct ccb *cp;
{
	register int st, mine;
	long pa, got;

	pa = fartophys(cp);
	ahambo(pa);
	for (mine = MBI_FREE; mine == MBI_FREE; ) {
		if (ahawait(aha.a_base + AHA_INTR, IF_MBIF, IF_MBIF, 0,
		    20 * SPIN))
			return (AHA_LOST);
		outb(aha.a_base + AHA_CTRL, CTRL_IRST);
		while ((st = ahaget(&got)) != MBI_FREE)
			if (got == pa)
				mine = st;
			else
				ahaend(got, st);
	}
	return (mine);
}

/*
 * Ask a target what it is, with an INQUIRY command sent through a
 * driver's CCB by ahapoll.  Returns the device type of the target's
 * unit 0.  The vendor, product and revision strings go in name, with
 * the padding squeezed out; name has room for 32.  Returns -1 if
 * nothing answers at the target, if there is no unit 0, or if the
 * target would not say.  In the last case a message names the driver,
 * drv.  Called at splbio.
 */
ahainquiry(cp, target, name, drv)
	register struct ccb *cp;
	int target;
	register char *name;
	char *drv;
{
	register int i, n;
	int st;

	bzero(ahainq, sizeof (ahainq));
	ahafill(cp, target, CCB_DATAIN, 6, fartophys(ahainq), sizeof (ahainq));
	cp->cc_cdb[0] = SC_INQUIRY;
	cp->cc_cdb[4] = sizeof (ahainq);
	st = ahapoll(cp);
	if (st == MBI_ERROR && cp->cc_hastat == HS_SELTIMEOUT)
		return (-1);		/* nothing there */
	if (st != MBI_OK && !(st == MBI_ERROR && cp->cc_hastat == HS_DATARUN &&
	    cp->cc_tarstat == SS_GOOD)) {
		printf("%s: id %d: inquiry failed (%d, %x, %x)\n", drv,
		    target, st, cp->cc_hastat, cp->cc_tarstat);
		return (-1);
	}
	if (ahainq[0] & 0xE0)
		return (-1);		/* no unit 0 */
	for (n = 0, i = 8; i < sizeof (ahainq); i++) {
		if (ahainq[i] <= ' ' || ahainq[i] > '~' || i == 16 || i == 32) {
			if (n && name[n - 1] != ' ')
				name[n++] = ' ';
			if (ahainq[i] <= ' ' || ahainq[i] > '~')
				continue;
		}
		name[n++] = ahainq[i];
	}
	while (n && name[n - 1] == ' ')
		n--;
	name[n] = 0;
	return (ahainq[0] & 0x1F);
}

/*
 * Make the adapter ready for ahapoll, whatever it was doing, for a crash
 * dump.  The adapter and the SCSI bus are reset, and the commands that
 * were out are lost.  Returns 0 if the adapter is ready.  Called with
 * interrupts off.
 */
ahadumpreset()
{
	if (aha.a_state != A_PRESENT)
		return (-1);
	bzero(aharun, sizeof (aharun));
	return (ahasetup(CTRL_SCRST));
}

/* Handle every full mailbox in.  Called at splbio. */
static
ahadone()
{
	register int st;
	long pa;

	while ((st = ahaget(&pa)) != MBI_FREE)
		ahaend(pa, st);
}

static
ahalate()
{
	register int s = splbio();

	ahadone();
	splx(s);
}

static
ahaintr(arg, tf)
	int arg;
	caddr_t tf;
{
	register int fl;
	static int count;

	if (aha.a_state != A_PRESENT)
		return;
	fl = inb(aha.a_base + AHA_INTR);
	if ((fl & IF_ANY) == 0)
		return;
	if ((ahatest & 1) && tf && ++count == 20)
		return;
	outb(aha.a_base + AHA_CTRL, CTRL_IRST);
	if (fl & IF_SCRD)
		printf("aha: SCSI bus reset\n");
	if ((ahatest & 8) && tf)
		timeout(ahalate, (caddr_t)0, 1);
	else
		ahadone();
}

/*
 * A command has been out longer than its limit.  Reset the adapter and
 * the SCSI bus, and end each command that was out with AHA_LOST.  If
 * the reset fails, the adapter is dead: the commands end with AHA_DEAD.
 * Called at splbio.
 */
static
ahareset(secs)
	int secs;
{
	struct aharun was[AHA_NRUN];
	register int i, st;

	printf("aha: timeout after %d s, resetting adapter and bus\n", secs);
	bcopy(aharun, was, sizeof (was));
	bzero(aharun, sizeof (aharun));
	st = AHA_LOST;
	if (ahasetup(CTRL_SCRST)) {
		printf("aha: reset failed\n");
		aha.a_state = A_ABSENT;
		st = AHA_DEAD;
	}
	for (i = 0; i < AHA_NRUN; i++)
		if (was[i].r_pa)
			(*was[i].r_done)(st);
}

/*
 * Runs once a second.  Has a command finished but its interrupt never
 * arrived?  Has a command been out too long?
 */
static
ahawatch()
{
	register int s = splbio();
	register struct aharun *rp;
	int late = 0, over = 0;

	if (aha.a_state == A_PRESENT) {
		for (rp = aharun; rp < &aharun[AHA_NRUN]; rp++) {
			if (rp->r_pa == 0)
				continue;
			if (++rp->r_ticks >= 2)
				late = 1;
			if (rp->r_ticks >= rp->r_limit)
				over = rp->r_limit;
		}
		if (late && (inb(aha.a_base + AHA_INTR) & IF_ANY)) {
			if (!aha.a_warned) {
				aha.a_warned = 1;
				printf("aha: lost interrupt (irq %d shared?)\n",
				    aha.a_irq);
			}
			ahaintr(0, (caddr_t)0);
		} else if (over)
			ahareset(over);
	}
	splx(s);
	if (aha.a_state == A_PRESENT)
		timeout(ahawatch, (caddr_t)0, hz);
}
#endif /* NSD || NST */

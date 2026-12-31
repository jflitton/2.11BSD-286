/*
 * Hard disks on the PC/AT's disk controller: ST-506 drives, MFM or RLL,
 * on the AT's own WD1003 controller or a WD1006, and IDE drives, which
 * answer at the same ports and take the same commands.  The AT's
 * controller is at 0x1F0 with IRQ 14, and has two drives.  An IDE drive
 * reports its geometry (the IDENTIFY command).  An ST-506 drive cannot,
 * and its geometry is the one the BIOS has for the drive type set in its
 * setup (wdbios).
 *
 * Also IDE drives and CompactFlash cards on an XT-IDE or XT-CF card.
 * These are 8-bit cards, made for the PC/XT and often put in an AT for
 * the BIOS in their ROM, which knows drives the AT's own BIOS does not.
 * A card passes the drive's registers through at ports of its own and
 * does nothing else, so the drive takes the same commands.  The cards
 * differ in where the registers are (wdports) and in how a drive's 16
 * data lines cross the 8-bit bus (wdin, wdsend).  A card has no
 * interrupt line that can be counted on, so the driver polls the drive
 * (wdpoll).  The layouts and the way to tell them apart are as in the
 * XTIDE Universal BIOS (IdeIO.asm, IdeTransfer.asm, IdeAutodetect.asm).
 *
 * The drives are numbered in the order the BIOS numbers them: those on
 * the AT's controller, then those on the card.  The driver looks for all
 * the drives once: at start-up, before the network's drivers look for
 * their cards (devattach), or at the first open of any drive if that
 * comes sooner, as the open of the root's drive does.  The driver claims
 * the ports it finds a controller at (portclaim), and the card's search
 * passes over those already claimed.
 *
 * A minor device number has the drive in bits 3 and up and the
 * partition in the low three bits.
 */
#include "wd.h"
#if NWD > 0
#include "param.h"
#include "systm.h"
#include "user.h"
#include "buf.h"
#include "conf.h"
#include "kernel.h"
#include "reboot.h"
#include "disklabel.h"
#include "disk.h"
#include "pcdisk.h"
#include "dk.h"

#define	NWDC		2	/* the AT's controller, and a card */
#define	WD_IRQ		14
#define	WD_PORT		0x1F0

/*
 * A controller's ports.  Each macro gives a port of controller wc: a
 * function that uses these macros has the controller in a variable wc.
 */
#define	WD_DATA		(wc->wc_reg[0])	/* 16 bits wide on the AT's */
#define	WD_ERROR	(wc->wc_reg[1])	/* read */
#define	WD_PRECOMP	(wc->wc_reg[1])	/* write: the cylinder where writes
					   start precompensation, divided
					   by 4 */
#define	WD_FEATURE	(wc->wc_reg[1])	/* write, for WDC_FEATURE */
#define	WD_SECCNT	(wc->wc_reg[2])
#define	WD_SECTOR	(wc->wc_reg[3])
#define	WD_CYLLO	(wc->wc_reg[4])
#define	WD_CYLHI	(wc->wc_reg[5])
#define	WD_SDH		(wc->wc_reg[6])	/* drive, head, and CHS or LBA
					   addressing */
#define	WD_STATUS	(wc->wc_reg[7])	/* read: also clears the interrupt
					   request */
#define	WD_COMMAND	(wc->wc_reg[7])	/* write */
#define	WD_ALTSTATUS	(wc->wc_ctl)	/* read: the status, leaving the
					   request */
#define	WD_CTL		(wc->wc_ctl)	/* write */

#define	WDS_BUSY	0x80
#define	WDS_READY	0x40
#define	WDS_WRFAULT	0x20
#define	WDS_SEEKED	0x10	/* the heads are still, after a seek */
#define	WDS_DRQ		0x08	/* ready for a data transfer */
#define	WDS_INDEX	0x02	/* an old drive's index mark is passing */
#define	WDS_ERR		0x01
#define	WDS_BITS	"\20\10busy\7ready\6fault\5seeked\4drq\3corrected\2index\1error"
#define	WDE_BADBLOCK	0x80	/* the sector is marked bad */
#define	WDE_ABORTED	0x04	/* the drive does not take the command */
#define	WDE_BITS	"\20\10badblock\7ecc\5noid\3aborted\2track0\1mark"

#define	WDSD_CHS	0xA0	/* address by cylinder, head and sector */
#define	WDSD_LBA	0xE0	/* address by sector number (LBA) */

#define	WDC_RECAL	0x10	/* recalibrate: find cylinder 0 */
#define	WDC_READ	0x20
#define	WDC_WRITE	0x30
#define	WDC_SEEK	0x70
#define	WDC_SETGEOM	0x91
#define	WDC_READM	0xC4	/* several sectors per interrupt */
#define	WDC_WRITEM	0xC5
#define	WDC_SETMULTI	0xC6
#define	WDC_FLUSH	0xE7	/* write the drive's cache to the disk */
#define	WDC_IDENTIFY	0xEC
#define	WDC_FEATURE	0xEF	/* turn on or off what WD_FEATURE names */

#define	WDF_8BIT	0x01	/* WD_FEATURE: data moves 8 bits at a time */
#define	WDF_16BIT	0x81	/* 16 bits at a time, as after a reset */

#define	WDCTL_HD15	0x08	/* a WD1003 needs this for heads 8 to 15 */
#define	WDCTL_RESET	0x04
#define	WDCTL_NOINTR	0x02

/*
 * The clock chip's CMOS memory, where the BIOS's setup keeps the drive
 * types.  A type of 15 in RTC_HDTYPE means that the type is in
 * RTC_HDTYPE0 + the drive.
 */
#define	RTC_ADDR	0x70
#define	RTC_DATA	0x71
#define	RTC_HDTYPE	0x12	/* drive 0 in the high four bits */
#define	RTC_HDTYPE0	0x19

#define	WDTRIES		4	/* times a transfer is tried */
/*
 * How many times to read the status before giving up on a drive:
 * several seconds on a 286 when the driver polls, and 10 to 20 ms
 * before a transfer is left to wait for the drive in wdwatch.  A drive
 * on a card is given a tenth of that to answer before the driver looks
 * again at the clock's next tick (wdpoll).  A CompactFlash card answers
 * a read within that tenth.
 */
#define	WDPATIENCE	400000L
#define	WDBRIEF		2000L
#define	WDSPIN		200

/*
 * Seconds a transfer may wait for a drive before the controller and its
 * drives are reset.  (patchable)
 */
int	wdtimeout = 30;

/*
 * Test switches, for code that otherwise runs only when a drive fails.
 * The value is a sum of these bits:
 *	1	the 20th interrupt is ignored, as if it never arrived.
 *	2	the 30th command is never given to the drive.
 *	4	the 40th command to a drive that is given cylinder and
 *		head asks for a sector past the end of the track, which
 *		the drive cannot find.
 *	8	every drive is sent FLUSH CACHE when the system stops,
 *		as if it had a write cache.
 *	16	the second drive is never given IDENTIFY, as when an old
 *		drive alone on its cable gives its own status for a
 *		second drive that is not there.
 *	32	an interrupt is not handled until the next clock tick, as
 *		if the drive took that long.  Transfers then queue up
 *		behind the one that is out, as they do on a real drive
 *		but not on an emulator.
 * (patchable)
 */
int	wdtest = 0;

/*
 * What a controller is: the AT's, or which card.
 */
#define	WDT_AT		0
#define	WDT_XTIDE1	1	/* XT-IDE rev 1 */
#define	WDT_XTIDE2	2	/* XT-IDE rev 2 and later, or a rev 1 with
				   address lines 0 and 3 swapped */
#define	WDT_XTCF	3	/* XT-CF: 8 data lines, for a CompactFlash
				   card in its 8-bit mode */
#define	WDT_XTCF16	4	/* XT-CF's ports with all 16 data lines:
				   the Lo-tech 8-bit IDE adapter */
#define	WDT_XTCFQ	5	/* one of the last two, not yet known */
static	char *wdtname[] = {
	"AT", "XT-IDE rev 1", "XT-IDE rev 2", "XT-CF", "8-bit IDE adapter"
};

/*
 * wdxtport lists the I/O ports to look at for a card, in order.  The
 * first card found is used.  A card that the probe gets wrong can be
 * named: wdxttype, if not 0, is the type (WDT_XTIDE1 to WDT_XTCFQ) of
 * the card at the first port in the list, and nothing is looked for.
 * (patchable)
 */
int	wdxtport[] = { 0x300, 0x310, 0x320, 0x330, 0x340, 0x350, 0x360, 0x370,
	0x380, 0x390, 0x3A0, 0x3E0, 0x200, 0x210, 0x220, 0x230, 0x240, 0x250,
	0x260, 0x270, 0x280, 0x290, 0x2A0, 0x2B0, 0x2C0, 0x2D0, 0x2E0, 0 };
int	wdxttype = 0;

/*
 * A transfer in progress: the one at the head of a controller's queue.
 */
struct wdxfer {
	daddr_t	x_sect;		/* next sector, counted from the start
				   of the drive */
	long	x_addr;		/* physical address of its data */
	u_int	x_left;		/* sectors still to move */
	u_int	x_now;		/* of those, how many were sent to the
				   drive and not yet acknowledged */
	int	x_tries;
	int	x_ticks;	/* seconds since the drive was given the
				   command or last answered */
	char	x_out;		/* the drive was given the command */
	char	x_recal;	/* the drive failed it: recalibrate before
				   trying again */
};

/*
 * A controller: its ports, and the queue of transfers for its two
 * drives, in the order disksort sets.  Until a transfer is done, its
 * b_resid holds no residual count: disksort keeps the cylinder there
 * (b_cylin).
 */
struct wdc {
	int	wc_reg[8];	/* the ports of the eight registers */
	int	wc_ctl;		/* the port of the control register */
	int	wc_hi;		/* XT-IDE: the port that holds the high byte
				   of the data */
	char	wc_type;
	char	wc_noirq;	/* WDCTL_NOINTR if the driver polls it */
	char	wc_dead;	/* the drives did not come back from a
				   reset */
	char	wc_tick;	/* wdtick is due to run */
	struct	buf wc_tab;
	struct	wdxfer wc_x;	/* the progress of the transfer at the
				   head of the queue */
} wdc[NWDC];

struct wd {
	struct	dkdevice wd_dk;
	struct	wdc *wd_c;	/* its controller */
	daddr_t	wd_start;	/* start of this system's PC partition */
	int	wd_queued;	/* its transfers in the controller's queue
				   (pcdkclose) */
	struct	pcgeom wd_geom;
#define	wd_size		wd_geom.pg_size
#define	wd_cyls		wd_geom.pg_cyls
#define	wd_heads	wd_geom.pg_heads
#define	wd_sects	wd_geom.pg_sects
	u_int	wd_spc;		/* sectors per cylinder */
	u_int	wd_park;	/* the BIOS's landing zone, or 0 */
	u_char	wd_precomp;	/* the BIOS's precompensation cylinder / 4 */
	u_char	wd_type;	/* the BIOS's drive type, if the geometry
				   is the BIOS's; 0 for an IDE drive */
	char	wd_drive;	/* 0 or 1: which drive of its controller */
	char	wd_multi;	/* sectors per interrupt */
	char	wd_lba;		/* sectors are addressed by number */
	char	wd_flush;	/* the drive has FLUSH CACHE */
} wd[NWD];
int	wdcount;		/* how many of them were found */
#ifdef UCB_METER
static	int	wd_dkn = -1;	/* number for iostat */
#endif

struct disklabel __far wdlabel[NWD];

/*
 * The BIOS's table for each of the two drives (an FDPT), which the
 * kernel copied as it started (mch_start.s).  The words in it are not
 * aligned, so they are taken a byte at a time.
 */
extern	u_char hdparm[2][16];
#define	HP_WORD(p, i)	((u_int)(p)[i] | (u_int)(p)[(i) + 1] << 8)
#define	HP_CYLS		0	/* word */
#define	HP_HEADS	2
#define	HP_PRECOMP	5	/* word: 0xFFFF for none */
#define	HP_PARK		12	/* word: the landing zone */
#define	HP_SECTS	14

/*
 * The most sectors to move per interrupt, for a drive that can move
 * several.  It must be a power of 2.  With 1, every drive moves one
 * sector per interrupt, as on the WD1003.  (patchable)
 */
int	wdmulti = 16;

int	wdstrategy();
static int wdintr(), wdwatch(), wdtick();
static char wdname[41];		/* the drive last probed says it is this */

/*
 * Set where a controller of this type at this port has its registers.
 * The AT's controller and XT-IDE rev 1 have them at eight ports in a
 * row.  Rev 2 swaps address lines 0 and 3, which puts the odd registers
 * 7 ports further on, and the latch for the data's high byte next to
 * the data, so that one instruction can read both.  An XT-CF card
 * ignores address line 0, so its registers are two ports apart.
 */
static
wdports(wc, type, base)
	register struct wdc *wc;
	int type;
	register int base;
{
	register int r;

	for (r = 0; r < 8; r++)
		wc->wc_reg[r] = base + (type == WDT_AT || type == WDT_XTIDE1 ?
		    r : type == WDT_XTIDE2 ? (r & 6) | (r & 1) << 3 : r << 1);
	switch (type) {
	case WDT_AT:
		wc->wc_ctl = base + 0x206;
		break;
	case WDT_XTIDE1:
		wc->wc_ctl = base + 14;
		wc->wc_hi = base + 8;
		break;
	case WDT_XTIDE2:
		wc->wc_ctl = base + 7;
		wc->wc_hi = base + 1;
		break;
	default:
		wc->wc_ctl = base + 28;
		break;
	}
	wc->wc_type = type;
	wc->wc_noirq = type == WDT_AT ? 0 : WDCTL_NOINTR;
}

/*
 * Read n sectors from the drive, which has them ready, to physical
 * address addr.  On an XT-IDE card, reading the data's low byte also
 * loads the card's latch with the high byte.  Rev 2 has the latch at the
 * next port, where the bus reads the second byte of a word from an
 * 8-bit card.  A CompactFlash card on an XT-CF card gives a byte at a
 * time.
 */
static
wdin(wc, addr, n)
	register struct wdc *wc;
	long addr;
	int n;
{
	switch (wc->wc_type) {
	case WDT_XTIDE1:
		pinsw2(WD_DATA, wc->wc_hi, addr, n << 8);
		break;
	case WDT_XTCF:
		pinsb(WD_DATA, addr, n << 9);
		break;
	default:
		pinsw(WD_DATA, addr, n << 8);
		break;
	}
}

/*
 * Write n sectors from physical address addr to the drive, which has
 * asked for them.  An XT-IDE card sends the drive a word when its low
 * byte is written, so the high byte goes to the latch first, which is
 * not the order the bus writes a word in.
 */
static
wdsend(wc, addr, n)
	register struct wdc *wc;
	long addr;
	int n;
{
	switch (wc->wc_type) {
	case WDT_XTIDE1:
	case WDT_XTIDE2:
		poutsw2(WD_DATA, wc->wc_hi, addr, n << 8);
		break;
	case WDT_XTCF:
		poutsb(WD_DATA, addr, n << 9);
		break;
	default:
		poutsw(WD_DATA, addr, n << 8);
		break;
	}
}

/*
 * Wait for the controller to be free and, if bits is not 0, for one of
 * those status bits to be set.  Returns the status, or -1 if that does
 * not happen in time.
 */
static int
wdwait(wc, bits, patience)
	register struct wdc *wc;
	int bits;
	register long patience;
{
	register int s;

	while (--patience >= 0) {
		s = inb(WD_STATUS);
		if ((s & WDS_BUSY) == 0 && (bits == 0 || (s & bits)))
			return (s);
	}
	return (-1);
}

/*
 * Give a command that moves no data, and wait for it.  Returns 0 if the
 * drive did it.
 */
static int
wdsimple(wc, drive, cmd, count, head)
	register struct wdc *wc;
	int drive, cmd, count, head;
{
	register int s;

	outb(WD_SECCNT, count);
	outb(WD_SDH, WDSD_CHS | drive << 4 | head);
	outb(WD_COMMAND, cmd);
	s = wdwait(wc, 0, WDPATIENCE);
	return (s < 0 || (s & WDS_ERR));
}

/*
 * Reset the controller and its drives, and give each drive that is
 * present its geometry and sectors per interrupt again.  An ST-506 drive
 * also recalibrates, since the controller no longer knows which cylinder
 * its heads are on, as Linux's hd.c does after a reset.  The reset puts a
 * CompactFlash card back in its 16-bit mode, so on an XT-CF card the
 * drive is put in its 8-bit mode again.  The drives' interrupt requests
 * are kept off.  Returns -1 if a drive does not become ready.
 */
static int
wdreset(wc)
	register struct wdc *wc;
{
	register struct wd *wp;
	register int i;

	outb(WD_CTL, WDCTL_RESET | WDCTL_NOINTR);
	for (i = 0; i < 10; i++)	/* at least 5 us */
		(void) inb(WD_CTL);
	outb(WD_CTL, WDCTL_NOINTR);
	/*
	 * The controller is busy until its reset is over, and takes no
	 * other register until then, as Linux's hd.c and NetBSD's wdc.c
	 * wait for.  The controller is busy within 400 ns of the reset.
	 */
	for (i = 0; i < 10; i++)
		(void) inb(WD_CTL);
	if (wdwait(wc, 0, WDPATIENCE) < 0)
		return (-1);
	for (wp = wd; wp < &wd[wdcount]; wp++) {
		if (wp->wd_c != wc)
			continue;
		i = wp->wd_drive;
		outb(WD_SDH, WDSD_CHS | i << 4);
		if (wdwait(wc, WDS_READY, WDPATIENCE) < 0)
			return (-1);
		if (wc->wc_type == WDT_XTCF) {
			outb(WD_FEATURE, WDF_8BIT);
			(void) wdsimple(wc, i, WDC_FEATURE, 0, 0);
		}
		(void) wdsimple(wc, i, WDC_SETGEOM, wp->wd_sects,
		    wp->wd_heads - 1);
		if (wp->wd_type)
			(void) wdsimple(wc, i, WDC_RECAL, 0, 0);
		if (wp->wd_multi > 1 &&
		    wdsimple(wc, i, WDC_SETMULTI, wp->wd_multi, 0))
			wp->wd_multi = 1;
	}
	return (0);
}

/*
 * A drive that does not answer IDENTIFY: an ST-506 drive, or an IDE
 * drive made before the command.  Or no drive at all, since an absent
 * drive on a WD1003 answers the same.  The BIOS knows the drive if its
 * setup gave it a type, in the CMOS memory, as Linux's hd.c checks.  The
 * BIOS's table for that type gives the geometry.  The drive must then
 * recalibrate, as NetBSD's wdc.c checks of a drive with no IDENTIFY.
 * Returns the type, or 0 if there is no drive.
 */
static int
wdbios(wp)
	register struct wd *wp;
{
	register struct wdc *wc = wp->wd_c;
	register u_char *p = hdparm[wp->wd_drive];
	int type;

	outb(RTC_ADDR, RTC_HDTYPE);
	type = inb(RTC_DATA);
	type = wp->wd_drive ? type & 15 : type >> 4 & 15;
	if (type == 15) {
		outb(RTC_ADDR, RTC_HDTYPE0 + wp->wd_drive);
		type = inb(RTC_DATA);
	}
	wp->wd_cyls = HP_WORD(p, HP_CYLS);
	wp->wd_heads = p[HP_HEADS];
	wp->wd_sects = p[HP_SECTS];
	if (type == 0 || wp->wd_cyls == 0 || wp->wd_heads == 0 ||
	    wp->wd_heads > 16 || wp->wd_sects == 0)
		return (0);
	wp->wd_precomp = HP_WORD(p, HP_PRECOMP) >> 2;
	wp->wd_park = HP_WORD(p, HP_PARK);
	outb(WD_CTL, (wp->wd_heads > 8 ? WDCTL_HD15 : 0) | WDCTL_NOINTR);
	(void) wdsimple(wc, wp->wd_drive, WDC_SETGEOM, wp->wd_sects,
	    wp->wd_heads - 1);
	if (wdsimple(wc, wp->wd_drive, WDC_RECAL, 0, 0))
		return (0);
	return (type);
}

/*
 * Ask the selected drive what it is, and read its answer into bp.
 * Returns 1 if it answered, -1 if the drive did not do the command, and
 * -2 if the controller stays busy.  A drive is busy from the command
 * until its answer is ready.  A drive that is never seen busy, and
 * neither answers nor reports an error, did not take the command, and
 * is given up on after WDBRIEF reads of its status: so is a second
 * drive that is not there, when the first gives its own status for it.
 * Linux 2.0's ide.c also waits for the answer only while the drive is
 * busy.
 */
static int
wdidentify(wc, drive, bp)
	register struct wdc *wc;
	int drive;
	struct buf *bp;
{
	register int s;
	register long n;
	int busy = 0;

	if ((wdtest & 16) == 0 || drive == 0)
		outb(WD_COMMAND, WDC_IDENTIFY);
	for (n = 0; ; n++) {
		s = inb(WD_STATUS);
		if (s & WDS_BUSY)
			busy = 1;
		else if (s & (WDS_DRQ | WDS_ERR))
			break;
		else if (!busy && n >= WDBRIEF)
			return (-1);
		if (n >= WDPATIENCE)
			return (-2);
	}
	if (s & WDS_ERR)
		return (-1);
	wdin(wc, bfpaddr(bp), 1);
	return (1);
}

/*
 * Take the drive's name from its answer to IDENTIFY, in bp, two
 * characters a word.  Returns 1 if all 40 characters can be printed,
 * as a drive's are.
 */
static int
wdmodel(bp)
	struct buf *bp;
{
	register u_short __far *id = (u_short __far *)mapin(bp);
	register int i;
	int ok = 1;

	for (i = 0; i < 40; i += 2) {
		wdname[i] = id[27 + i / 2] >> 8;
		wdname[i + 1] = id[27 + i / 2];
	}
	mapout(bp);
	for (i = 0; i < 40; i++)
		if (wdname[i] < ' ' || wdname[i] > '~')
			ok = 0;
	while (i > 0 && (wdname[i - 1] == ' ' || wdname[i - 1] == 0))
		i--;
	wdname[i] = 0;
	return (ok);
}

/*
 * Is a drive of controller wc there, and what is it?  Returns 1 if the
 * drive is there, with wp filled in.  bp is a buffer to use.
 */
static int
wdprobe(wc, drive, wp, bp)
	register struct wdc *wc;
	int drive;
	register struct wd *wp;
	struct buf *bp;
{
	u_short __far *id;
	int s, i, m, found = 0;
	int asked = wc->wc_type == WDT_XTCFQ;

	wp->wd_c = wc;
	wp->wd_drive = drive;
	wp->wd_type = 0;
	wp->wd_precomp = 0;
	wp->wd_park = 0;
	wp->wd_multi = 1;
	s = splbio();		/* for wdin */
	/*
	 * The drive's interrupt requests are kept from the interrupt
	 * controller while the driver polls the drive for answers.
	 */
	outb(WD_CTL, WDCTL_NOINTR);
	outb(WD_SDH, WDSD_CHS | drive << 4);
	if (inb(WD_SDH) != (WDSD_CHS | drive << 4))
		goto out;		/* no controller */
	/*
	 * Nothing is there if the status is 0xFF, which pull-ups give, or
	 * the byte just written, which an empty bus can give back, as
	 * NetBSD's wdc.c checks.  A drive is given commands only if it is
	 * ready once it is not busy, as in Linux 2.0's ide.c and NetBSD's
	 * wdc.c.  All before any command, so that the probe passes
	 * quickly over a drive that is not there.
	 */
	i = inb(WD_STATUS);
	if (i == 0xFF || i == (WDSD_CHS | drive << 4))
		goto out;
	if ((i = wdwait(wc, 0, WDPATIENCE)) < 0 || (i & WDS_READY) == 0)
		goto out;		/* no drive, or a dead one */
	if (asked) {
		/*
		 * Two cards have their registers at these ports.  An
		 * XT-CF card connects 8 of the drive's 16 data lines,
		 * and so reads every other byte of the answer unless the
		 * drive is in its 8-bit mode.  A Lo-tech 8-bit IDE
		 * adapter connects all 16, and sends the drive data only
		 * when the second byte of a word is written, so the
		 * Lo-tech adapter cannot use 8-bit mode.  So the answer is
		 * read 16 bits at a time, and the card is an XT-CF if that
		 * read gives no drive name that can be printed.
		 */
		outb(WD_FEATURE, WDF_16BIT);
		(void) wdsimple(wc, drive, WDC_FEATURE, 0, 0);
		wc->wc_type = WDT_XTCF16;
		if (wdidentify(wc, drive, bp) < 0 || !wdmodel(bp))
			wc->wc_type = WDT_XTCF;
	}
	if (wc->wc_type == WDT_XTCF) {
		outb(WD_FEATURE, WDF_8BIT);
		if (wdsimple(wc, drive, WDC_FEATURE, 0, 0)) {
			/* Not a CompactFlash card, so no XT-CF either. */
			if (!asked)
				goto out;
			wc->wc_type = WDT_XTCF16;
		}
	}
	i = wdidentify(wc, drive, bp);
	if (i < 0) {
		/*
		 * No IDENTIFY.  Only the AT's controller has such
		 * drives, and only if the BIOS gives the drive a type.  A
		 * controller left busy is reset first.
		 */
		if (wc->wc_type != WDT_AT || (i == -2 && wdreset(wc) < 0))
			goto out;
		if ((wp->wd_type = wdbios(wp)) == 0)
			goto out;
		wp->wd_spc = wp->wd_heads * wp->wd_sects;
		wp->wd_size = (long)wp->wd_cyls * wp->wd_spc;
		wp->wd_lba = 0;
		wp->wd_flush = 0;
		wp->wd_geom.pg_type = DTYPE_ST506;
		found = 1;
		goto out;
	}
	id = (u_short __far *)mapin(bp);
	wp->wd_cyls = id[1];
	wp->wd_heads = id[3];
	wp->wd_sects = id[6];
	wp->wd_spc = wp->wd_heads * wp->wd_sects;
	wp->wd_size = (long)wp->wd_cyls * wp->wd_spc;
	wp->wd_lba = (id[49] & 0x200) != 0;
	if (wp->wd_lba && (id[60] | id[61]))
		wp->wd_size = (long)id[61] << 16 | id[60];
	/*
	 * Whether the drive has FLUSH CACHE, as NetBSD's wd.c decides:
	 * word 83 says so, or word 80 says the drive meets ATA-4, where
	 * the command began.  Words of all 0s or all 1s say nothing.
	 */
	wp->wd_flush = ((id[83] & 0xC000) == 0x4000 && (id[83] & 0x1000)) ||
	    (id[80] != 0xFFFF && (id[80] & 0x7FF0));
	m = id[47] & 0xFF;
	mapout(bp);
	(void) wdmodel(bp);
	if (wp->wd_spc == 0 || wp->wd_size == 0)
		goto out;
	/*
	 * Tell the drive to use the geometry it reported, since an old
	 * drive may not do so until told.  Then have it move as many
	 * sectors per interrupt as it can.
	 */
	(void) wdsimple(wc, drive, WDC_SETGEOM, wp->wd_sects,
	    wp->wd_heads - 1);
	if (m > wdmulti)
		m = wdmulti;
	while (m & (m - 1))		/* round down to a power of 2 */
		m &= m - 1;
	if (m > 1 && wdsimple(wc, drive, WDC_SETMULTI, m, 0) == 0)
		wp->wd_multi = m;
	wp->wd_geom.pg_type = DTYPE_ESDI;
	found = 1;
out:
	(void) inb(WD_STATUS);
	splx(s);
	if (asked && !found)
		wc->wc_type = WDT_XTCFQ;
	return (found);
}

/*
 * Look for an XT-IDE or XT-CF card at a port, the way the XTIDE
 * Universal BIOS's setup program does.  A card has no registers of its
 * own, so what shows is its drive: the drive's status can be read at
 * two ports, and which two tells the cards apart.  Nothing is written
 * until the status has shown at both.  Returns the card's type, or -1.
 */
static int
wdxtfind(base)
	register int base;
{
	register int s;

	/* Every card has the status, or the copy of it, at this port. */
	s = inb(base + 14) & ~WDS_INDEX;
	if ((s & (WDS_BUSY | WDS_DRQ)) || (s & WDS_READY) == 0)
		return (-1);
	/*
	 * An XT-CF card ignores address line 0, so the next port is the
	 * same register.  The XT-CF's second copy of the status is 14
	 * ports on.
	 */
	if ((inb(base + 15) & ~WDS_INDEX) == s &&
	    (inb(base + 28) & ~WDS_INDEX) == s)
		return (WDT_XTCFQ);
	if ((inb(base + 7) & ~WDS_INDEX) != s)
		return (-1);
	/*
	 * XT-IDE.  Rev 2 has the sector number register at port 10, where
	 * rev 1 has no register.  The sector count is at port 2 on both,
	 * and is written last, so that port 10 on a rev 1 does not read
	 * back what was just written to it.
	 */
	outb(base + 10, 0x55);
	outb(base + 2, 0xAA);
	if (inb(base + 2) != 0xAA)
		return (-1);
	return (inb(base + 10) == 0x55 ? WDT_XTIDE2 : WDT_XTIDE1);
}

/*
 * A drive was found, and is the next unit.
 */
static
wdfound()
{
	register int unit = wdcount++;
	register struct wd *wp = &wd[unit];

	wp->wd_dk.dk_label = &wdlabel[unit];
	if (wp->wd_type)
		printf("wd%d: BIOS type %d", unit, wp->wd_type);
	else
		printf("wd%d: %s", unit, wdname);
	printf(", %D MB: %d cylinders, %d heads, %d sectors\n",
	    wp->wd_size / 2048, wp->wd_cyls, wp->wd_heads, wp->wd_sects);
	printf("wd%d: %s addressing, %d-sector transfers\n", unit,
	    wp->wd_lba ? "LBA" : "CHS", wp->wd_multi);
#ifdef UCB_METER
	/* words per second, for a drive at 3600 rpm */
	if (wd_dkn < 0)
		dk_alloc(&wd_dkn, NWD, "wd", 60L * wp->wd_sects * 256L);
#endif
}

/*
 * Find the drives: the two of the AT's controller, then those of a
 * card.
 */
static
wdfind()
{
	register struct wdc *wc;
	register struct buf *bp;
	register int *pp;
	int drive, type, first;

	bp = geteblk();
	wc = &wdc[0];
	wdports(wc, WDT_AT, WD_PORT);
	for (drive = 0; drive < 2; drive++)
		if (wdprobe(wc, drive, &wd[wdcount], bp))
			wdfound();
	if (wdcount) {
		setirq(WD_IRQ, IPL_BIO, wdintr, 0);
		portclaim(WD_PORT, 8);
		portclaim(WD_PORT + 0x206, 1);
	}
	wc = &wdc[1];
	pp = wdxtport;
	if ((type = wdxttype) == 0)
		for (type = -1; *pp; pp++)
			if (!portbusy(*pp, 16) && (type = wdxtfind(*pp)) >= 0)
				break;
	if (type > 0) {
		wdports(wc, type, *pp);
		portclaim(*pp, type >= WDT_XTCF ? 32 : 16);
		first = wdcount;
		for (drive = 0; drive < 2 && wdcount < NWD; drive++)
			if (wdprobe(wc, drive, &wd[wdcount], bp)) {
				if (wdcount == first)
					printf("wd: %s at 0x%x\n",
					    wdtname[wc->wc_type], *pp);
				wdfound();
			}
	}
	if (wdcount)
		timeout(wdwatch, (caddr_t)0, hz);
	bp->b_flags = B_INVAL | B_AGE;
	brelse(bp);
}

/*
 * Find the drives, once.
 */
wdattach()
{
	static char found;	/* 1 while wdfind runs, 2 once it has */

	while (found == 1)
		sleep((caddr_t)&found, PRIBIO);
	if (found == 0) {
		found = 1;
		wdfind();
		found = 2;
		wakeup((caddr_t)&found);
	}
}

wdopen(dev, flag, mode)
	dev_t dev;
	int flag, mode;
{
	register int unit = pcdunit(dev);
	register struct wd *wp;

	wdattach();
	if (unit >= wdcount)
		return (ENXIO);
	wp = &wd[unit];
	return (pcdkopen(&wp->wd_dk, dev, mode, wdstrategy, "wd",
	    &wp->wd_geom, &wp->wd_start));
}

wdclose(dev, flag, mode)
	dev_t dev;
	int flag, mode;
{
	register struct wd *wp = &wd[pcdunit(dev)];

	return (pcdkclose(&wp->wd_dk, dev, mode, &wp->wd_queued));
}

daddr_t
wdsize(dev)
	dev_t dev;
{
	register struct wd *wp = &wd[pcdunit(dev)];

	if (pcdunit(dev) >= NWD || (wp->wd_dk.dk_flags & DKF_ALIVE) == 0)
		return (-1);
	return (wp->wd_dk.dk_parts[dkpart(dev)].p_size);
}

wdioctl(dev, cmd, data, flag)
	dev_t dev;
	int cmd;
	caddr_t data;
	int flag;
{
	return (pcdkioctl(&wd[pcdunit(dev)].wd_dk, dev, cmd, data, flag,
	    wdstrategy, &wd[pcdunit(dev)].wd_geom, pcdunit(dev),
	    &wd[pcdunit(dev)].wd_start));
}

/*
 * Send the drive the next sectors of a write, which it has asked for.
 */
static
wdout(wc, wp)
	register struct wdc *wc;
	struct wd *wp;
{
	register struct wdxfer *xp = &wc->wc_x;

	xp->x_now = xp->x_left < wp->wd_multi ? xp->x_left : wp->wd_multi;
	wdsend(wc, xp->x_addr, xp->x_now);
}

/*
 * Give the drive's controller the address of sector sect, counted from
 * the start of the drive, for the command that follows.  ctl holds any
 * other bits for the control register.  Returns -1 if the drive is not
 * ready after patience reads of its status.
 */
static int
wdsect(wp, sect, ctl, patience)
	register struct wd *wp;
	daddr_t sect;
	int ctl;
	long patience;
{
	register struct wdc *wc = wp->wd_c;
	int sdh = wp->wd_drive << 4;
	u_int cyl, r;

	outb(WD_CTL, (wp->wd_heads > 8 ? WDCTL_HD15 : 0) | wc->wc_noirq | ctl);
	outb(WD_PRECOMP, wp->wd_precomp);
	if (wp->wd_lba) {
		outb(WD_SDH, WDSD_LBA | sdh | (int)(sect >> 24) & 0x0F);
		if (wdwait(wc, WDS_READY, patience) < 0)
			return (-1);
		outb(WD_SECTOR, (int)sect);
		outb(WD_CYLLO, (int)(sect >> 8));
		outb(WD_CYLHI, (int)(sect >> 16));
	} else {
		cyl = sect / wp->wd_spc;
		r = sect % wp->wd_spc;
		outb(WD_SDH, WDSD_CHS | sdh | r / wp->wd_sects);
		if (wdwait(wc, WDS_READY, patience) < 0)
			return (-1);
		outb(WD_SECTOR, r % wp->wd_sects + 1);
		outb(WD_CYLLO, cyl);
		outb(WD_CYLHI, cyl >> 8);
	}
	return (0);
}

/*
 * Give the drive the command for what is left of the transfer at the
 * head of the queue.  Returns 0 if the drive was given it, 1 if the
 * drive is busy, or -1 if the drive refuses it.
 */
static int
wdcmd(wc, bp)
	register struct wdc *wc;
	register struct buf *bp;
{
	register struct wd *wp = &wd[pcdunit(bp->b_dev)];
	int s;
	static int count, count4;

	if (wdsect(wp, wc->wc_x.x_sect, 0, WDBRIEF) < 0)
		return (1);
	if ((wdtest & 4) && !wp->wd_lba && ++count4 == 40)
		outb(WD_SECTOR, wp->wd_sects + 1);
	outb(WD_SECCNT, wc->wc_x.x_left);
	wc->wc_x.x_now = 0;
	if ((wdtest & 2) && ++count == 30)
		return (0);
	if (bp->b_flags & B_READ) {
		outb(WD_COMMAND, wp->wd_multi > 1 ? WDC_READM : WDC_READ);
		return (0);
	}
	outb(WD_COMMAND, wp->wd_multi > 1 ? WDC_WRITEM : WDC_WRITE);
	/*
	 * The drive asks for the first sectors without an interrupt.  If it
	 * does not ask soon, wdwatch looks again each second.
	 */
	s = wdwait(wc, WDS_DRQ | WDS_ERR | WDS_WRFAULT, WDBRIEF);
	if (s < 0)
		return (0);
	if (s & (WDS_ERR | WDS_WRFAULT))
		return (-1);
	wdout(wc, wp);
	return (0);
}

/*
 * The transfer at the head of the queue has finished, with or without
 * an error.
 */
static
wddone(wc, bp)
	register struct wdc *wc;
	register struct buf *bp;
{
	register struct wd *wp = &wd[pcdunit(bp->b_dev)];

	wc->wc_tab.b_active = 0;
	wc->wc_tab.b_actf = bp->av_forw;
	if (--wp->wd_queued == 0 && (wp->wd_dk.dk_flags & DKF_CLOSING))
		wakeup((caddr_t)&wp->wd_queued);
	bp->b_resid = wc->wc_x.x_left << 9;
#ifdef UCB_METER
	if (wd_dkn >= 0)
		dk_busy &= ~(1 << (wd_dkn + pcdunit(bp->b_dev)));
#endif
	iodone(bp);
}

/*
 * Start the transfer at the head of a controller's queue, or restart the
 * transfer after an error.  When the transfer has been tried WDTRIES
 * times with nothing moved, report the error and go on to the next
 * transfer.  If the drive is busy, leave the transfer for wdwatch to
 * start.  Called at splbio.
 */
static
wdstart(wc)
	register struct wdc *wc;
{
	register struct buf *bp;
	register struct wdxfer *xp = &wc->wc_x;
	struct wd *wp;
	int status, error;

	while ((bp = wc->wc_tab.b_actf) != NULL) {
		wp = &wd[pcdunit(bp->b_dev)];
		if (wc->wc_tab.b_active == 0) {
			wc->wc_tab.b_active = 1;
			xp->x_sect = bp->b_blkno + pcdkfirst(&wp->wd_dk,
			    bp->b_dev, wp->wd_start);
			xp->x_addr = bfpaddr(bp);
			xp->x_left = bp->b_bcount >> 9;
			xp->x_tries = 0;
			xp->x_ticks = 0;
			xp->x_recal = 0;
#ifdef UCB_METER
			if (wd_dkn >= 0) {
				int dkn = wd_dkn + pcdunit(bp->b_dev);

				dk_busy |= 1 << dkn;
				dk_xfer[dkn]++;
				dk_wds[dkn] += bp->b_bcount >> 6;
			}
#endif
		}
		if (xp->x_tries < WDTRIES && !wc->wc_dead) {
			xp->x_out = 0;
			if (xp->x_recal) {
				/*
				 * The recalibration is polled, with the
				 * drive's interrupt off, since nothing
				 * waits for that interrupt.
				 */
				xp->x_recal = 0;
				outb(WD_CTL, WDCTL_NOINTR);
				(void) wdsimple(wc, wp->wd_drive, WDC_RECAL,
				    0, 0);
			}
			if ((status = wdcmd(wc, bp)) > 0)
				return;
			xp->x_tries++;
			if (status < 0)
				continue;
			xp->x_out = 1;
			xp->x_ticks = 0;
			return;
		}
		status = inb(WD_STATUS);
		error = inb(WD_ERROR);
		harderr(bp, "wd");
		printf("(sector %D of the drive) status=%b error=%b\n",
		    xp->x_sect, status, WDS_BITS, error, WDE_BITS);
		bp->b_flags |= B_ERROR;
		bp->b_error = EIO;
		wddone(wc, bp);
	}
}

/*
 * Has the drive done what an interrupt would say: finished, failed, or
 * got to where data can move?  st is the drive's status.  The sectors a
 * write has sent are done when the drive is no longer busy.
 */
#define	WDANSWERED(xp, st) \
	(((st) & WDS_BUSY) == 0 && \
	    (((st) & (WDS_DRQ | WDS_ERR | WDS_WRFAULT)) || (xp)->x_now))

/*
 * A card's drive raises no interrupt, so the driver reads the drive's
 * status instead, in this function.  As long as the drive answers within
 * patience reads of its status, the answer is dealt with as an interrupt
 * is, and the driver waits for the next answer.  A CompactFlash card
 * mostly does answer in time.  When a drive does not, or was busy when
 * its command was due, wdtick looks again at the clock's next tick.
 * Called at splbio, after anything that may have started a transfer.
 */
static
wdpoll(wc, patience)
	register struct wdc *wc;
	register int patience;
{
	register int st;

	while (wc->wc_tab.b_active && wc->wc_x.x_out) {
		/* The drive is busy within 400 ns of its command. */
		(void) inb(WD_ALTSTATUS);
		for (;;) {
			st = inb(WD_ALTSTATUS);
			if (WDANSWERED(&wc->wc_x, st))
				break;
			if (--patience <= 0)
				goto later;
		}
		(void) wdintr(wc - wdc, (caddr_t)0);
		patience = WDSPIN;
	}
	if (wc->wc_tab.b_active == 0)
		return;
later:
	if (!wc->wc_tick) {
		wc->wc_tick = 1;
		timeout(wdtick, (caddr_t)wc, 1);
	}
}

static
wdtick(wc)
	register struct wdc *wc;
{
	register int s = splbio();

	wc->wc_tick = 0;
	if (wc->wc_tab.b_active && wc->wc_x.x_out == 0)
		wdstart(wc);
	wdpoll(wc, 1);
	splx(s);
}

wdstrategy(bp)
	register struct buf *bp;
{
	register struct wd *wp;
	register struct wdc *wc;
	register int s;

	if (pcdunit(bp->b_dev) >= NWD ||
	    ((wp = &wd[pcdunit(bp->b_dev)])->wd_dk.dk_flags & DKF_ALIVE) == 0) {
		bp->b_error = ENXIO;
		goto bad;
	}
	if (bp->b_bcount & 511) {	/* whole sectors only */
		bp->b_error = EINVAL;
		goto bad;
	}
	s = pcdkcheck(bp, &wp->wd_dk, &wp->wd_geom);
	if (s < 0)
		goto bad;
	if (s == 0)			/* at the partition's end */
		goto done;
	if (bp->b_bcount == 0) {
		bp->b_resid = 0;
		goto done;
	}
	bp->b_cylin = (bp->b_blkno +
	    pcdkfirst(&wp->wd_dk, bp->b_dev, wp->wd_start)) / wp->wd_spc;
	wc = wp->wd_c;
	s = splbio();
	wp->wd_queued++;
	disksort(&wc->wc_tab, bp);
	if (wc->wc_tab.b_active == 0) {
		wdstart(wc);
		if (wc->wc_noirq)
			wdpoll(wc, WDSPIN);
	}
	splx(s);
	return;
bad:
	bp->b_flags |= B_ERROR;
	bp->b_resid = bp->b_bcount;
done:
	iodone(bp);
}

/*
 * Write count sectors from physical address addr to sector blkno of a
 * partition, by polling.  This is for a crash dump (machdep.c,
 * dumpsys).  Interrupts are off, and the controller may be in the
 * middle of a transfer.  So the controller is reset first, and the
 * drives are given their geometry again.  Returns 0, or an error number.
 */
wddump(dev, blkno, addr, count)
	dev_t dev;
	daddr_t blkno;
	long addr;
	int count;
{
	register int unit = pcdunit(dev);
	register struct wd *wp = &wd[unit];
	register struct wdc *wc = wp->wd_c;
	int s;
	struct partition *pp;
	static char reset;

	if (unit >= NWD || (wp->wd_dk.dk_flags & DKF_ALIVE) == 0)
		return (ENXIO);
	pp = &wp->wd_dk.dk_parts[dkpart(dev)];
	if (blkno < 0 || blkno + count > pp->p_size)
		return (EINVAL);
	if (!reset) {
		reset = 1;
		if (wdreset(wc) < 0)
			return (EFAULT);
	}
	if (wdsect(wp, blkno + wp->wd_start + pp->p_offset,
	    WDCTL_NOINTR, WDPATIENCE) < 0)
		return (EFAULT);
	outb(WD_SECCNT, count);
	outb(WD_COMMAND, WDC_WRITE);
	for (; count > 0; count--, addr += 512) {
		s = wdwait(wc, WDS_DRQ | WDS_ERR | WDS_WRFAULT, WDPATIENCE);
		if (s < 0 || (s & (WDS_ERR | WDS_WRFAULT)))
			return (EIO);
		wdsend(wc, addr, 1);
	}
	s = wdwait(wc, 0, WDPATIENCE);
	if (s < 0 || (s & (WDS_ERR | WDS_WRFAULT)))
		return (EIO);
	return (0);
}

/*
 * The system is stopping, and has written out its buffers (machdep.c,
 * boot).  A drive with a write cache is told to write the cache to the
 * disk, so that none of the cache is lost when the power goes off, as
 * NetBSD's wd.c does at shutdown.  When the machine halts, an ST-506
 * drive's heads go to the landing zone in the BIOS's table, where turning
 * the power off cannot harm the data, as DOS's PARK programs did.  IDE
 * drives park their heads themselves.  Called with interrupts off.
 */
wdshutdown(howto)
	int howto;
{
	register struct wd *wp;
	register struct wdc *wc;
	register int s;
	int unit;

	for (unit = 0; unit < wdcount; unit++) {
		wp = &wd[unit];
		wc = wp->wd_c;
		if (wc->wc_tab.b_active) {
			wc->wc_tab.b_active = 0;
			if (wdreset(wc) < 0)
				wc->wc_dead = 1;
		}
		if (wc->wc_dead)
			continue;
		outb(WD_CTL, (wp->wd_heads > 8 ? WDCTL_HD15 : 0) |
		    WDCTL_NOINTR);
		if (wp->wd_flush || (wdtest & 8)) {
			outb(WD_SDH, WDSD_CHS | wp->wd_drive << 4);
			outb(WD_COMMAND, WDC_FLUSH);
			s = wdwait(wc, 0, WDPATIENCE);
			if (s < 0 || ((s & WDS_ERR) &&
			    (inb(WD_ERROR) & WDE_ABORTED) == 0))
				printf("wd%d: cache not written\n", unit);
		}
		/*
		 * The seek command ends before the heads have stopped
		 * moving: the heads have stopped when the drive reports
		 * that the seek is complete.
		 */
		if ((howto & RB_HALT) && wp->wd_type && wp->wd_park) {
			outb(WD_CYLLO, wp->wd_park);
			outb(WD_CYLHI, wp->wd_park >> 8);
			if (wdsimple(wc, wp->wd_drive, WDC_SEEK, 0, 0) == 0 &&
			    wdwait(wc, WDS_SEEKED, WDPATIENCE) >= 0)
				printf("wd%d: parked\n", unit);
		}
	}
}

/*
 * For wdtest's 32: handle, a clock tick late, the interrupt that wdintr
 * put off.
 */
static
wdlate(arg)
	caddr_t arg;
{
	register int s = splbio();

	(void) wdintr((int)arg, (caddr_t)0);
	splx(s);
}

/*
 * Interrupt from controller arg: the drive has the sectors a read asked
 * for, or has written the ones it was given, or has failed.  wdwatch
 * and wdpoll call this with no tf when they find the same without an
 * interrupt.
 */
static
wdintr(arg, tf)
	int arg;
	caddr_t tf;
{
	register struct wdc *wc = &wdc[arg];
	register struct buf *bp = wc->wc_tab.b_actf;
	register struct wdxfer *xp = &wc->wc_x;
	struct wd *wp;
	int status;
	u_int n;
	static int count;

	if ((wdtest & 1) && tf && ++count == 20)
		return;
	if ((wdtest & 32) && tf) {
		timeout(wdlate, (caddr_t)arg, 1);
		return;
	}
	status = inb(WD_STATUS);
	if (wc->wc_tab.b_active == 0 || bp == NULL || xp->x_out == 0)
		return;			/* nothing was asked of it */
	if (status & WDS_BUSY)
		return;			/* not finished: not its interrupt */
	wp = &wd[pcdunit(bp->b_dev)];
	if (status & (WDS_ERR | WDS_WRFAULT)) {
		/*
		 * A sector marked bad, when the drive was formatted, stays
		 * bad, so the transfer is not tried again, as in Linux's
		 * hd.c.  Otherwise the drive recalibrates first, in case
		 * its heads are not on the cylinder it thinks they are.
		 */
		n = inb(WD_ERROR);
		if (n & WDE_BADBLOCK)
			xp->x_tries = WDTRIES;
		else if (xp->x_tries < WDTRIES) {
			printf("wd%d: sector %D: error=%b, recalibrating\n",
			    pcdunit(bp->b_dev), xp->x_sect, n, WDE_BITS);
			xp->x_recal = 1;
		}
		goto again;
	}
	if (bp->b_flags & B_READ) {
		if ((status & WDS_DRQ) == 0)
			goto again;
		n = xp->x_left < wp->wd_multi ? xp->x_left : wp->wd_multi;
		wdin(wc, xp->x_addr, n);
	} else
		n = xp->x_now;
	xp->x_sect += n;
	xp->x_addr += (long)n << 9;
	xp->x_left -= n;
	/* Progress was made, so start the retry count again. */
	if (n > 0)
		xp->x_tries = 1;
	xp->x_ticks = 0;
	if (xp->x_left == 0) {
		wddone(wc, bp);
		wdstart(wc);
	} else if ((bp->b_flags & B_READ) == 0) {
		if ((status & WDS_DRQ) == 0)
			goto again;
		wdout(wc, wp);
	}
	return;
again:
	wdstart(wc);
}

/*
 * Runs once a second, for each controller.  Has the drive finished, or
 * asked for the first sectors of a write, with no interrupt?  Has the
 * transfer waited too long for the drive?  Is a drive that was busy
 * ready now?
 */
static
wdwatch()
{
	register struct wdc *wc;
	register struct wdxfer *xp;
	register struct buf *bp;
	int s = splbio();
	int st;
	static char warned;

	for (wc = wdc; wc < &wdc[NWDC]; wc++) {
		bp = wc->wc_tab.b_actf;
		if (wc->wc_tab.b_active == 0 || bp == NULL)
			continue;
		xp = &wc->wc_x;
		xp->x_ticks++;
		st = inb(WD_ALTSTATUS);
		if (!wc->wc_noirq && xp->x_out && xp->x_ticks >= 2 &&
		    WDANSWERED(xp, st)) {
			/* A write's first sectors come with no interrupt. */
			if ((xp->x_now || (bp->b_flags & B_READ)) && !warned) {
				warned = 1;
				printf("wd%d: lost interrupt\n",
				    pcdunit(bp->b_dev));
			}
			(void) wdintr(wc - wdc, (caddr_t)0);
		} else if (xp->x_ticks >= wdtimeout) {
			printf("wd%d: timeout after %d s, resetting\n",
			    pcdunit(bp->b_dev), xp->x_ticks);
			if (xp->x_out == 0)
				xp->x_tries++;	/* the drive never took it */
			xp->x_ticks = 0;
			if (wdreset(wc) < 0) {
				printf("wd: reset failed\n");
				wc->wc_dead = 1;
			}
			wdstart(wc);
		} else if (xp->x_out == 0)
			wdstart(wc);
		if (wc->wc_noirq)
			wdpoll(wc, 1);
	}
	splx(s);
	timeout(wdwatch, (caddr_t)0, hz);
}
#endif /* NWD */

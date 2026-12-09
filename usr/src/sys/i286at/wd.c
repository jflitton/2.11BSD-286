/*
 * Hard disks on the PC/AT's disk controller: IDE drives, which answer
 * at the ports of the AT's WD1003 controller and take its commands.
 * The driver handles one controller, at 0x1F0 with IRQ 14, and its two
 * drives.  A drive must support the IDENTIFY command, which the ST-506
 * drives on a real WD1003 cannot.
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
#include "disklabel.h"
#include "disk.h"
#include "pcdisk.h"
#include "dk.h"

#define	WD_IRQ		14

/* The controller's ports. */
#define	WD_DATA		0x1F0	/* 16 bits wide */
#define	WD_ERROR	0x1F1	/* read */
#define	WD_SECCNT	0x1F2
#define	WD_SECTOR	0x1F3
#define	WD_CYLLO	0x1F4
#define	WD_CYLHI	0x1F5
#define	WD_SDH		0x1F6	/* drive, head, and CHS or LBA addressing */
#define	WD_STATUS	0x1F7	/* read: also clears the interrupt request */
#define	WD_COMMAND	0x1F7	/* write */
#define	WD_ALTSTATUS	0x3F6	/* read: the status, leaving the request */
#define	WD_CTL		0x3F6	/* write */

#define	WDS_BUSY	0x80
#define	WDS_READY	0x40
#define	WDS_WRFAULT	0x20
#define	WDS_DRQ		0x08	/* ready for a data transfer */
#define	WDS_ERR		0x01
#define	WDS_BITS	"\20\10busy\7ready\6fault\5seeked\4drq\3corrected\2index\1error"
#define	WDE_BITS	"\20\10badblock\7ecc\5noid\3aborted\2track0\1mark"

#define	WDSD_CHS	0xA0	/* address by cylinder, head and sector */
#define	WDSD_LBA	0xE0	/* address by sector number (LBA) */

#define	WDC_READ	0x20
#define	WDC_WRITE	0x30
#define	WDC_SETGEOM	0x91
#define	WDC_READM	0xC4	/* several sectors per interrupt */
#define	WDC_WRITEM	0xC5
#define	WDC_SETMULTI	0xC6
#define	WDC_IDENTIFY	0xEC

#define	WDCTL_HD15	0x08	/* a WD1003 needs this for heads 8 to 15 */
#define	WDCTL_RESET	0x04
#define	WDCTL_NOINTR	0x02

#define	WDTRIES		4	/* times a transfer is tried */
/*
 * How many times to read the status before giving up on a drive:
 * several seconds on a 286 when the driver polls, and 10 to 20 ms
 * before a transfer is left to wait for the drive in wdwatch.
 */
#define	WDPATIENCE	400000L
#define	WDBRIEF		2000L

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
 * (patchable)
 */
int	wdtest = 0;

struct wd {
	struct	dkdevice wd_dk;
	daddr_t	wd_start;	/* start of this system's PC partition */
	struct	pcgeom wd_geom;
#define	wd_size		wd_geom.pg_size
#define	wd_cyls		wd_geom.pg_cyls
#define	wd_heads	wd_geom.pg_heads
#define	wd_sects	wd_geom.pg_sects
	u_int	wd_spc;		/* sectors per cylinder */
	char	wd_multi;	/* sectors per interrupt */
	char	wd_lba;		/* sectors are addressed by number */
	char	wd_state;
} wd[NWD];
#ifdef UCB_METER
static	int	wd_dkn = -1;	/* number for iostat */
#endif
#define	WD_UNKNOWN	0	/* wd_state: not probed yet */
#define	WD_ABSENT	1
#define	WD_PRESENT	2

struct disklabel __far wdlabel[NWD];

/*
 * The most sectors to move per interrupt, for a drive that can move
 * several.  It must be a power of 2.  With 1, every drive moves one
 * sector per interrupt, as on the WD1003.  (patchable)
 */
int	wdmulti = 16;

/*
 * The queue of transfers for both drives, in the order disksort sets,
 * and the progress of the one at its head (wdx).  Until a transfer is
 * done, its b_resid holds no residual count: disksort keeps the
 * cylinder there (b_cylin).
 */
struct buf wdtab;
static char wdwant;		/* wdprobe waits for the queue to empty */
static struct {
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
} wdx;
static	char wddead;		/* the drives did not come back from a reset */

int	wdstrategy();
static int wdintr(), wdwatch();

/*
 * Wait for the controller to be free and, if bits is not 0, for one of
 * those status bits to be set.  Returns the status, or -1 if that does
 * not happen in time.
 */
static int
wdwait(bits, patience)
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
wdsimple(unit, cmd, count, head)
	int unit, cmd, count, head;
{
	register int s;

	outb(WD_SECCNT, count);
	outb(WD_SDH, WDSD_CHS | unit << 4 | head);
	outb(WD_COMMAND, cmd);
	s = wdwait(0, WDPATIENCE);
	return (s < 0 || (s & WDS_ERR));
}

/*
 * Reset the controller and its drives, and give each drive that is
 * present its geometry and sectors per interrupt again.  The drives'
 * interrupt requests are kept off.  Returns -1 if a drive does not
 * become ready.
 */
static int
wdreset()
{
	register struct wd *wp;
	register int i;

	outb(WD_CTL, WDCTL_RESET | WDCTL_NOINTR);
	for (i = 0; i < 10; i++)	/* at least 5 us */
		(void) inb(WD_CTL);
	outb(WD_CTL, WDCTL_NOINTR);
	for (i = 0; i < NWD; i++) {
		wp = &wd[i];
		if (wp->wd_state != WD_PRESENT)
			continue;
		outb(WD_SDH, WDSD_CHS | i << 4);
		if (wdwait(WDS_READY, WDPATIENCE) < 0)
			return (-1);
		(void) wdsimple(i, WDC_SETGEOM, wp->wd_sects, wp->wd_heads - 1);
		if (wp->wd_multi > 1 &&
		    wdsimple(i, WDC_SETMULTI, wp->wd_multi, 0))
			wp->wd_multi = 1;
	}
	return (0);
}

/*
 * Is the drive there, and what is it?
 */
static
wdprobe(unit)
	int unit;
{
	register struct wd *wp = &wd[unit];
	register struct buf *bp;
	u_short __far *id;
	char model[41];
	static char first = 1;
	int s, i, m;

	wp->wd_state = WD_ABSENT;
	bp = geteblk();
	s = splbio();
	/*
	 * The other drive's transfer may be out, and the two drives
	 * share the controller's registers.  Wait until nothing is
	 * queued.  Nothing can be queued again before the probe is
	 * done: it does not sleep, and stays at splbio.
	 */
	while (wdtab.b_actf != NULL) {
		wdwant = 1;
		sleep((caddr_t)&wdtab, PRIBIO);
	}
	/*
	 * The drive's interrupt requests are kept from the interrupt
	 * controller while the driver polls it for answers.
	 */
	outb(WD_CTL, WDCTL_NOINTR);
	outb(WD_SDH, WDSD_CHS | unit << 4);
	if (inb(WD_SDH) != (WDSD_CHS | unit << 4) ||
	    wdwait(0, WDPATIENCE) < 0)
		goto out;		/* no controller, or a dead one */
	outb(WD_COMMAND, WDC_IDENTIFY);
	if (inb(WD_STATUS) == 0)
		goto out;		/* nothing drives the bus: no drive */
	i = wdwait(WDS_DRQ | WDS_ERR, WDPATIENCE);
	if (i < 0 || (i & WDS_ERR))
		goto out;
	pinsw(WD_DATA, bfpaddr(bp), 256);
	id = (u_short __far *)mapin(bp);
	wp->wd_cyls = id[1];
	wp->wd_heads = id[3];
	wp->wd_sects = id[6];
	wp->wd_spc = wp->wd_heads * wp->wd_sects;
	wp->wd_size = (long)wp->wd_cyls * wp->wd_spc;
	wp->wd_lba = (id[49] & 0x200) != 0;
	if (wp->wd_lba && (id[60] | id[61]))
		wp->wd_size = (long)id[61] << 16 | id[60];
	m = id[47] & 0xFF;
	for (i = 0; i < 40; i += 2) {	/* its name, two characters a word */
		model[i] = id[27 + i / 2] >> 8;
		model[i + 1] = id[27 + i / 2];
	}
	mapout(bp);
	while (i > 0 && (model[i - 1] == ' ' || model[i - 1] == 0))
		i--;
	model[i] = 0;
	if (wp->wd_spc == 0 || wp->wd_size == 0)
		goto out;
	/*
	 * Tell the drive to use the geometry it reported, since an old
	 * drive may not do so until told.  Then have it move as many
	 * sectors per interrupt as it can.
	 */
	(void) wdsimple(unit, WDC_SETGEOM, wp->wd_sects, wp->wd_heads - 1);
	wp->wd_multi = 1;
	if (m > wdmulti)
		m = wdmulti;
	while (m & (m - 1))		/* round down to a power of 2 */
		m &= m - 1;
	if (m > 1 && wdsimple(unit, WDC_SETMULTI, m, 0) == 0)
		wp->wd_multi = m;
	wp->wd_geom.pg_type = DTYPE_ESDI;
	wp->wd_state = WD_PRESENT;
out:
	(void) inb(WD_STATUS);
	splx(s);
	bp->b_flags = B_INVAL | B_AGE;
	brelse(bp);
	if (wp->wd_state != WD_PRESENT)
		return;
	printf("wd%d: %s, %D MB: %d cylinders, %d heads, %d sectors\n",
	    unit, model, wp->wd_size / 2048, wp->wd_cyls, wp->wd_heads,
	    wp->wd_sects);
	printf("wd%d: sectors named by %s, moved %d at a time\n", unit,
	    wp->wd_lba ? "number" : "cylinder and head", wp->wd_multi);
	if (first) {
		first = 0;
		setirq(WD_IRQ, IPL_BIO, wdintr, 0);
		timeout(wdwatch, (caddr_t)0, hz);
	}
#ifdef UCB_METER
	/* words per second, for a drive at 3600 rpm */
	if (wd_dkn < 0)
		dk_alloc(&wd_dkn, NWD, "wd", 60L * wp->wd_sects * 256L);
#endif
}

wdopen(dev, flag, mode)
	dev_t dev;
	int flag, mode;
{
	register int unit = dkunit(dev);
	register struct wd *wp;

	if (unit >= NWD)
		return (ENXIO);
	wp = &wd[unit];
	while (wp->wd_dk.dk_flags & DKF_OPENING)
		sleep((caddr_t)&wp->wd_dk, PRIBIO);
	if (wp->wd_state == WD_UNKNOWN) {
		wp->wd_dk.dk_flags |= DKF_OPENING;
		wp->wd_dk.dk_label = &wdlabel[unit];
		wdprobe(unit);
		wp->wd_dk.dk_flags &= ~DKF_OPENING;
		wakeup((caddr_t)&wp->wd_dk);
	}
	if (wp->wd_state != WD_PRESENT)
		return (ENXIO);
	return (pcdkopen(&wp->wd_dk, dev, mode, wdstrategy, "wd",
	    &wp->wd_geom, &wp->wd_start));
}

wdclose(dev, flag, mode)
	dev_t dev;
	int flag, mode;
{
	return (pcdkclose(&wd[dkunit(dev)].wd_dk, dev, mode));
}

daddr_t
wdsize(dev)
	dev_t dev;
{
	register struct wd *wp = &wd[dkunit(dev)];

	if (dkunit(dev) >= NWD || (wp->wd_dk.dk_flags & DKF_ALIVE) == 0)
		return (-1);
	return (wp->wd_dk.dk_parts[dkpart(dev)].p_size);
}

wdioctl(dev, cmd, data, flag)
	dev_t dev;
	int cmd;
	caddr_t data;
	int flag;
{
	return (pcdkioctl(&wd[dkunit(dev)].wd_dk, dev, cmd, data, flag,
	    wdstrategy, &wd[dkunit(dev)].wd_geom));
}

/*
 * Send the drive the next sectors of a write, which it has asked for.
 */
static
wdout(wp)
	register struct wd *wp;
{
	wdx.x_now = wdx.x_left < wp->wd_multi ? wdx.x_left : wp->wd_multi;
	poutsw(WD_DATA, wdx.x_addr, wdx.x_now << 8);
}

/*
 * Give the controller the address of sector sect, counted from the
 * start of the drive, for the command that follows.  ctl holds any
 * other bits for the control register.  Returns -1 if the drive is not
 * ready after patience reads of its status.
 */
static int
wdsect(unit, sect, ctl, patience)
	int unit, ctl;
	daddr_t sect;
	long patience;
{
	register struct wd *wp = &wd[unit];
	u_int cyl, r;

	outb(WD_CTL, (wp->wd_heads > 8 ? WDCTL_HD15 : 0) | ctl);
	if (wp->wd_lba) {
		outb(WD_SDH, WDSD_LBA | unit << 4 | (int)(sect >> 24) & 0x0F);
		if (wdwait(WDS_READY, patience) < 0)
			return (-1);
		outb(WD_SECTOR, (int)sect);
		outb(WD_CYLLO, (int)(sect >> 8));
		outb(WD_CYLHI, (int)(sect >> 16));
	} else {
		cyl = sect / wp->wd_spc;
		r = sect % wp->wd_spc;
		outb(WD_SDH, WDSD_CHS | unit << 4 | r / wp->wd_sects);
		if (wdwait(WDS_READY, patience) < 0)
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
wdcmd(bp)
	register struct buf *bp;
{
	register struct wd *wp = &wd[dkunit(bp->b_dev)];
	int s;
	static int count;

	if (wdsect(dkunit(bp->b_dev), wdx.x_sect, 0, WDBRIEF) < 0)
		return (1);
	outb(WD_SECCNT, wdx.x_left);
	wdx.x_now = 0;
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
	s = wdwait(WDS_DRQ | WDS_ERR | WDS_WRFAULT, WDBRIEF);
	if (s < 0)
		return (0);
	if (s & (WDS_ERR | WDS_WRFAULT))
		return (-1);
	wdout(wp);
	return (0);
}

/*
 * The transfer at the head of the queue has finished, with or without
 * an error.
 */
static
wddone(bp)
	register struct buf *bp;
{
	wdtab.b_active = 0;
	wdtab.b_actf = bp->av_forw;
	bp->b_resid = wdx.x_left << 9;
#ifdef UCB_METER
	if (wd_dkn >= 0)
		dk_busy &= ~(1 << (wd_dkn + dkunit(bp->b_dev)));
#endif
	iodone(bp);
}

/*
 * Start the transfer at the head of the queue, or restart it after an
 * error.  When it has been tried WDTRIES times with nothing moved,
 * report the error and go on to the next transfer.  If the drive is
 * busy, leave the transfer for wdwatch to start.  Called at splbio.
 */
static
wdstart()
{
	register struct buf *bp;
	register struct wd *wp;
	int status, error;

	while ((bp = wdtab.b_actf) != NULL) {
		wp = &wd[dkunit(bp->b_dev)];
		if (wdtab.b_active == 0) {
			wdtab.b_active = 1;
			wdx.x_sect = bp->b_blkno + wp->wd_start +
			    wp->wd_dk.dk_parts[dkpart(bp->b_dev)].p_offset;
			wdx.x_addr = bfpaddr(bp);
			wdx.x_left = bp->b_bcount >> 9;
			wdx.x_tries = 0;
			wdx.x_ticks = 0;
#ifdef UCB_METER
			if (wd_dkn >= 0) {
				int dkn = wd_dkn + dkunit(bp->b_dev);

				dk_busy |= 1 << dkn;
				dk_xfer[dkn]++;
				dk_wds[dkn] += bp->b_bcount >> 6;
			}
#endif
		}
		if (wdx.x_tries < WDTRIES && !wddead) {
			wdx.x_out = 0;
			if ((status = wdcmd(bp)) > 0)
				return;
			wdx.x_tries++;
			if (status < 0)
				continue;
			wdx.x_out = 1;
			wdx.x_ticks = 0;
			return;
		}
		status = inb(WD_STATUS);
		error = inb(WD_ERROR);
		harderr(bp, "wd");
		printf("(sector %D of the drive) status=%b error=%b\n",
		    wdx.x_sect, status, WDS_BITS, error, WDE_BITS);
		bp->b_flags |= B_ERROR;
		bp->b_error = EIO;
		wddone(bp);
	}
	if (wdwant) {
		wdwant = 0;
		wakeup((caddr_t)&wdtab);
	}
}

wdstrategy(bp)
	register struct buf *bp;
{
	register struct wd *wp;
	register int s;

	if (dkunit(bp->b_dev) >= NWD ||
	    ((wp = &wd[dkunit(bp->b_dev)])->wd_dk.dk_flags & DKF_ALIVE) == 0) {
		bp->b_error = ENXIO;
		goto bad;
	}
	if (bp->b_bcount & 511) {	/* whole sectors only */
		bp->b_error = EINVAL;
		goto bad;
	}
	s = partition_check(bp, &wp->wd_dk);
	if (s < 0)
		goto bad;
	if (s == 0)			/* at the partition's end */
		goto done;
	if (bp->b_bcount == 0) {
		bp->b_resid = 0;
		goto done;
	}
	bp->b_cylin = (bp->b_blkno + wp->wd_start +
	    wp->wd_dk.dk_parts[dkpart(bp->b_dev)].p_offset) / wp->wd_spc;
	s = splbio();
	disksort(&wdtab, bp);
	if (wdtab.b_active == 0)
		wdstart();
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
	register int unit = dkunit(dev);
	register struct wd *wp = &wd[unit];
	register int s;
	struct partition *pp;
	static char reset;

	if (unit >= NWD || (wp->wd_dk.dk_flags & DKF_ALIVE) == 0)
		return (ENXIO);
	pp = &wp->wd_dk.dk_parts[dkpart(dev)];
	if (blkno < 0 || blkno + count > pp->p_size)
		return (EINVAL);
	if (!reset) {
		reset = 1;
		if (wdreset() < 0)
			return (EFAULT);
	}
	if (wdsect(unit, blkno + wp->wd_start + pp->p_offset,
	    WDCTL_NOINTR, WDPATIENCE) < 0)
		return (EFAULT);
	outb(WD_SECCNT, count);
	outb(WD_COMMAND, WDC_WRITE);
	for (; count > 0; count--, addr += 512) {
		s = wdwait(WDS_DRQ | WDS_ERR | WDS_WRFAULT, WDPATIENCE);
		if (s < 0 || (s & (WDS_ERR | WDS_WRFAULT)))
			return (EIO);
		poutsw(WD_DATA, addr, 256);
	}
	s = wdwait(0, WDPATIENCE);
	if (s < 0 || (s & (WDS_ERR | WDS_WRFAULT)))
		return (EIO);
	return (0);
}

/*
 * Interrupt: the drive has the sectors a read asked for, or has written
 * the ones it was given, or has failed.
 */
static
wdintr(arg, tf)
	int arg;
	caddr_t tf;
{
	register struct buf *bp = wdtab.b_actf;
	register struct wd *wp;
	register int status;
	u_int n;
	static int count;

	if ((wdtest & 1) && tf && ++count == 20)
		return;
	status = inb(WD_STATUS);
	if (wdtab.b_active == 0 || bp == NULL || wdx.x_out == 0)
		return;			/* nothing was asked of it */
	if (status & WDS_BUSY)
		return;			/* not finished: not its interrupt */
	wp = &wd[dkunit(bp->b_dev)];
	if (status & (WDS_ERR | WDS_WRFAULT))
		goto again;
	if (bp->b_flags & B_READ) {
		if ((status & WDS_DRQ) == 0)
			goto again;
		n = wdx.x_left < wp->wd_multi ? wdx.x_left : wp->wd_multi;
		pinsw(WD_DATA, wdx.x_addr, n << 8);
	} else
		n = wdx.x_now;
	wdx.x_sect += n;
	wdx.x_addr += (long)n << 9;
	wdx.x_left -= n;
	/* Progress was made, so start the retry count again. */
	if (n > 0)
		wdx.x_tries = 1;
	wdx.x_ticks = 0;
	if (wdx.x_left == 0) {
		wddone(bp);
		wdstart();
	} else if ((bp->b_flags & B_READ) == 0) {
		if ((status & WDS_DRQ) == 0)
			goto again;
		wdout(wp);
	}
	return;
again:
	wdstart();
}

/*
 * Runs once a second.  Has the drive finished, or asked for the first
 * sectors of a write, with no interrupt?  Has the transfer waited too
 * long for the drive?  Is a drive that was busy ready now?
 */
static
wdwatch()
{
	register struct buf *bp;
	register int s = splbio();
	int st;
	static char warned;

	bp = wdtab.b_actf;
	if (wdtab.b_active && bp != NULL) {
		wdx.x_ticks++;
		st = inb(WD_ALTSTATUS);
		if (wdx.x_out && wdx.x_ticks >= 2 && (st & WDS_BUSY) == 0 &&
		    ((st & (WDS_DRQ | WDS_ERR | WDS_WRFAULT)) || wdx.x_now)) {
			/* A write's first sectors come with no interrupt. */
			if ((wdx.x_now || (bp->b_flags & B_READ)) && !warned) {
				warned = 1;
				printf("wd%d: lost interrupt\n",
				    dkunit(bp->b_dev));
			}
			wdintr(0, (caddr_t)0);
		} else if (wdx.x_ticks >= wdtimeout) {
			printf("wd%d: timeout after %d s, resetting\n",
			    dkunit(bp->b_dev), wdx.x_ticks);
			if (wdx.x_out == 0)
				wdx.x_tries++;	/* the drive never took it */
			wdx.x_ticks = 0;
			if (wdreset() < 0) {
				printf("wd: reset failed\n");
				wddead = 1;
			}
			wdstart();
		} else if (wdx.x_out == 0)
			wdstart();
	}
	splx(s);
	timeout(wdwatch, (caddr_t)0, hz);
}
#endif /* NWD */

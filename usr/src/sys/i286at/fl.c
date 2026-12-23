/*
 * Diskettes on the PC/AT's diskette controller: an NEC 765 at 0x3F0,
 * with IRQ 6 and DMA channel 2, and its two drives.  As with the RX02
 * in rx(4), a diskette has no partitions: the minor device number is
 * the drive.  The machine's setup program records each drive's type in
 * the clock chip's CMOS memory.  A 3.5 inch high density drive takes
 * 1.44 MB and 720K diskettes, and a double density one 720K ones.  A
 * 5.25 inch high density drive takes 1.2 MB diskettes, and a double
 * density one 360K ones, which have 40 cylinders.
 *
 * The driver finds the type of the diskette in a drive the first time the
 * drive is used after it was last closed.  For each type the drive takes,
 * largest first, it sets that type's data rate and tries to read a sector
 * header, until one is read.  A diskette formatted by this driver is
 * known to be the type it was formatted as.  A request for a label
 * (DIOCGDINFO) gets one for the type found.
 */
#include "fl.h"
#if NFL > 0
#include "param.h"
#include "systm.h"
#include "user.h"
#include "buf.h"
#include "conf.h"
#include "file.h"
#include "stat.h"
#include "ioctl.h"
#include "disklabel.h"
#include "disk.h"
#include "kernel.h"
#include "flreg.h"

#define	FL_IRQ		6
#define	FL_HEADS	2

/* The controller's ports. */
#define	FL_DOR		0x3F2	/* motors, drive select, reset */
#define	FL_STATUS	0x3F4
#define	FL_DATA		0x3F5	/* commands in, results out */
#define	FL_RATE		0x3F7	/* write: the data rate */

#define	IO_DELAY	0x80	/* the BIOS's POST code port: a read takes
				   about 1 us and does nothing */

#define	FLD_RUN		0x04	/* without it the controller is reset */
#define	FLD_DMA		0x08	/* enable interrupts and DMA requests */
#define	FLD_MOTOR	0x10	/* drive 0's motor */

#define	FLS_READY	0x80	/* ready for a byte to be moved; */
#define	FLS_GIVES	0x40	/*   if set, from the controller */

#define	FLC_SPECIFY	0x03
#define	FLC_RECAL	0x07	/* to cylinder 0 */
#define	FLC_SENSE	0x08	/* what was the interrupt for? */
#define	FLC_SEEK	0x0F
#define	FLC_WRITE	0x45
#define	FLC_READ	0x46
#define	FLC_READID	0x4A	/* read the next sector header */
#define	FLC_FORMAT	0x4D	/* format a track */

#define	ST0_BAD		0xC0	/* the command did not end normally */
#define	ST0_SEEKEND	0x20
#define	ST0_BITS	"\20\10bad\7abnormal\6seekend\5check\4notready"
#define	ST1_PROTECTED	0x02
#define	ST1_BITS	"\20\10end\6crc\5overrun\3nodata\2protected\1nomark"

/* The clock chip's CMOS memory. */
#define	RTC_ADDR	0x70
#define	RTC_DATA	0x71
#define	RTC_DRIVES	0x10	/* drive 0 in the high four bits */
#define	RTCD_360	1	/* 5.25 inch, double density */
#define	RTCD_1200	2	/* 5.25 inch, high density */
#define	RTCD_720	3	/* 3.5 inch, double density */
#define	RTCD_1440	4	/* 3.5 inch, high density */

/* The DMA controller, for channel 2. */
#define	DMA_ADDR	0x04
#define	DMA_COUNT	0x05
#define	DMA_MASK	0x0A
#define	DMA_MODE	0x0B
#define	DMA_FLIP	0x0C	/* the next byte written is a low one */
#define	DMA_PAGE	0x81	/* address bits 16-23 */
#define	DMAM_READ	0x46	/* device to memory, single mode */
#define	DMAM_WRITE	0x4A
#define	DMA_SHUT	0x06	/* DMA_MASK: channel 2 off, */
#define	DMA_OPEN	0x02	/*   and on */

#define	FLTRIES		5	/* times a transfer is tried */
#define	FLPATIENCE	20000	/* status reads allowed for one byte */
#define	FLLATE		3	/* seconds to wait for an interrupt */
#define	FLIDLE		3	/* seconds with nothing to do before the
				   motor is stopped */

struct fltype {
	int	ft_size;	/* sectors on the diskette, */
	char	ft_cyls;	/*   its cylinders, */
	char	ft_sects;	/*   and the sectors on a track */
	char	ft_rate;	/* for FL_RATE */
	char	ft_gap;		/* gap between sectors: to read and write, */
	char	ft_fgap;	/*   and to format a track */
	char	*ft_name;
	char	*ft_type;	/* its name in disktab */
} fltypes[] = {
	{ 1440, 80, 9, 2, 0x2A, 0x50, "720K", "fl720" },
	{ 2400, 80, 15, 0, 0x1B, 0x54, "1.2 MB", "fl1200" },
	{ 2880, 80, 18, 0, 0x1B, 0x6C, "1.44 MB", "fl1440" },
	{ 720, 40, 9, 2, 0x2A, 0x50, "360K", "fl360" },
};

/*
 * The diskette types each type of drive takes, as indexes into
 * fltypes[], largest first.  The rows are for RTCD_360, RTCD_1200,
 * RTCD_720 and RTCD_1440.  -1 means no type.
 */
static int flkinds[4][2] = { { 3, -1 }, { 1, -1 }, { 0, -1 }, { 2, 0 } };

#define	flunit(dev)	minor(dev)

static char fldrive[NFL];	/* each drive's type: RTCD_..., */
static struct fltype *flfound[NFL];	/* the type found for its
					   diskette, or NULL, */
static char flopens[NFL];	/* and how it is open: */
#define	FLO_BLK		1	/*   as a block device, */
#define	FLO_CHR		2	/*   a character one */
static struct fltype *flftype;	/* the type flfbuf formats a diskette as */
static int flcyl[NFL];		/* its head's cylinder; -1 if not known */
static int flmotor = -1;	/* the drive whose motor is on */
static int flidle;		/* seconds with nothing to do */
static char flwatching;		/* flwatch is running */

/*
 * The queue of transfers, in the order disksort sets, and the progress
 * of the one at its head (flx).  Until a transfer is done, its b_resid
 * holds no residual count: disksort keeps the cylinder there (b_cylin).
 * flfbuf is the request to format a track.  It waits in the queue with
 * the others.
 */
struct buf fltab;
static struct buf flfbuf;
static struct {
	char	x_state;
	char	x_reset;	/* reset the controller first */
	char	x_bounce;	/* the sector is copied through flbuf */
	char	x_late;		/* no interrupt came */
	int	x_tries;
	int	x_wait;		/* seconds more to wait for the interrupt */
	int	x_cyl;		/* the cylinder the head was sent to */
	int	x_sect;		/* next sector of the diskette */
	u_int	x_left;		/* sectors still to move, */
	u_int	x_now;		/*   and how many this command moves */
	long	x_addr;		/* physical address of the data */
	struct fltype *x_kind;	/* the type tried by reading a sector
				   header; NULL if not reading one */
} flx;
#define	FL_IDLE		0	/* x_state: nothing in progress */
#define	FL_WAIT		1	/* a motor is starting, or a head settling */
#define	FL_RESET	2	/* waiting for the interrupt after a reset, */
#define	FL_RECAL	3	/*   a move to cylinder 0, */
#define	FL_SEEK		4	/*   a move to x_cyl, */
#define	FL_XFER		5	/*   a transfer, or a track format */

/*
 * A bounce buffer, in a segment of its own, out of the kernel's data
 * segment.  A sector whose buffer crosses a 64K boundary is copied
 * through here, because DMA cannot cross one.  The bounce buffer also
 * holds the sector headers a track is formatted with.  Of its 1024 bytes,
 * 512 do not cross a 64K boundary, and flbp and flbpa point to those.
 */
static char __far flbuf[1024];
static char __far *flbp;
static long flbpa;		/* its physical address */
static u_char flst[7];		/* the last command's results */

int	flstrategy();
static int flintr(), flwatch(), flwake();

static int
flout(c)
	int c;
{
	register int n = FLPATIENCE;

	while ((inb(FL_STATUS) & (FLS_READY | FLS_GIVES)) != FLS_READY)
		if (--n == 0)
			return (-1);
	outb(FL_DATA, c);
	return (0);
}

static int
flin()
{
	register int n = FLPATIENCE;

	while ((inb(FL_STATUS) & (FLS_READY | FLS_GIVES)) !=
	    (FLS_READY | FLS_GIVES))
		if (--n == 0)
			return (-1);
	return (inb(FL_DATA));
}

static int
flcmd(c, n)
	register u_char *c;
	register int n;
{
	while (--n >= 0)
		if (flout(*c++) < 0)
			return (-1);
	return (0);
}

/*
 * Ask the controller what an interrupt was for.  Returns -1 if it does
 * not answer, or has no interrupt to report.
 */
static int
flsense(st0, cyl)
	int *st0, *cyl;
{
	if (flout(FLC_SENSE) < 0 || (*st0 = flin()) < 0)
		return (-1);
	if ((*st0 & ST0_BAD) == 0x80)
		return (-1);
	if ((*cyl = flin()) < 0)
		return (-1);
	return (0);
}

static
fldma(mode, addr, count)
	int mode;
	long addr;
	u_int count;
{
	count--;
	outb(DMA_MASK, DMA_SHUT);
	outb(DMA_FLIP, 0);
	outb(DMA_MODE, mode);
	outb(DMA_ADDR, (int)addr);
	outb(DMA_ADDR, (int)addr >> 8);
	outb(DMA_PAGE, (int)(addr >> 16));
	outb(DMA_COUNT, count);
	outb(DMA_COUNT, count >> 8);
	outb(DMA_MASK, DMA_OPEN);
}

/*
 * The i'th diskette type the drive takes.  NULL if the drive takes no
 * more types, or there is no drive.
 */
static struct fltype *
fltry(unit, i)
	int unit, i;
{
	register int d = fldrive[unit] - RTCD_360;

	if (d < 0 || i > 1 || flkinds[d][i] < 0)
		return (NULL);
	return (&fltypes[flkinds[d][i]]);
}

/*
 * The type of the diskette in the drive.  Until the diskette's type is
 * found, this is the largest type the drive takes.  NULL if there is no
 * such drive.
 */
static struct fltype *
flkind(unit)
	register int unit;
{
	if (unit >= NFL)
		return (NULL);
	return (flfound[unit] ? flfound[unit] : fltry(unit, 0));
}

flopen(dev, flag, mode)
	dev_t dev;
	int flag, mode;
{
	static char looked;
	register int unit = flunit(dev), i, t;
	struct fltype *tp;

	if (!looked) {
		looked = 1;
		if (inb(FL_STATUS) == 0xFF)
			return (ENXIO);		/* no controller */
		outb(RTC_ADDR, RTC_DRIVES);
		t = inb(RTC_DATA);
		fldrive[0] = t >> 4 & 15;
		fldrive[1] = t & 15;
		for (i = 0; i < NFL; i++) {
			if (fldrive[i] > RTCD_1440)	/* 2.88 MB */
				fldrive[i] = RTCD_1440;
			flcyl[i] = -1;
			if ((tp = fltry(i, 0)) != NULL)
				printf("fl%d: %s\n", i, tp->ft_name);
		}
		flbpa = fartophys(flbuf);
		flbp = flbuf;
		if ((flbpa & 0xFFFF) > 0x10000L - 512) {
			flbpa += 512;
			flbp += 512;
		}
		flx.x_reset = 1;
		setirq(FL_IRQ, IPL_BIO, flintr, 0);
	}
	if (flkind(unit) == NULL)
		return (ENXIO);
	flopens[unit] |= mode == S_IFBLK ? FLO_BLK : FLO_CHR;
	return (0);
}

/*
 * Called on the last close of the drive as a block device, or as a
 * character device.  When the drive is open as neither, the next
 * diskette in it may be of another type, so the type found is
 * forgotten.  A transfer still to be done finds the type again.
 */
flclose(dev, flag, mode)
	dev_t dev;
	int flag, mode;
{
	register int unit = flunit(dev), s;

	s = splbio();
	flopens[unit] &= ~(mode == S_IFBLK ? FLO_BLK : FLO_CHR);
	if (flopens[unit] == 0)
		flfound[unit] = NULL;
	splx(s);
	return (0);
}

daddr_t
flsize(dev)
	dev_t dev;
{
	register struct fltype *tp = flkind(flunit(dev));

	return (tp ? (daddr_t)tp->ft_size : -1);
}

/*
 * The transfer at the head of the queue has finished, with or without
 * an error.
 */
static
fldone(bp)
	register struct buf *bp;
{
	fltab.b_active = 0;
	fltab.b_actf = bp->av_forw;
	bp->b_resid = bp == &flfbuf ? 0 :
	    bp->b_bcount - ((u_int)(flx.x_sect - (int)bp->b_blkno) << 9);
	iodone(bp);
}

/*
 * Start the next step of the transfer at the head of the queue.  An
 * interrupt or a timeout says when the step is done.  The step is one
 * of: reset the controller, start the motor, recalibrate to cylinder 0,
 * seek, read a sector header to find the diskette's type, or move
 * sectors.  A move takes as many sectors as are left on the track, and
 * stops at a 64K boundary in memory.  When a step has been tried
 * FLTRIES times with nothing moved, report the error and go on to the
 * next transfer.  Called at splbio.
 */
static
flgo()
{
	register struct buf *bp;
	register struct fltype *tp;
	int unit, head, s, n, i, finding;
	long room;
	u_char c[9];

	while ((bp = fltab.b_actf) != NULL) {
		unit = flunit(bp->b_dev);
		if (fltab.b_active == 0) {
			fltab.b_active = 1;
			flx.x_sect = bp->b_blkno;
			flx.x_addr = bfpaddr(bp);
			flx.x_left = bp == &flfbuf ? 1 : bp->b_bcount >> 9;
			flx.x_tries = 0;
			flx.x_late = 0;
		}
		/*
		 * Until the diskette's type is found, each type the drive
		 * takes is tried in turn.  The type found may be smaller
		 * than the one the transfer was checked against.
		 */
		finding = 0;
		if (bp == &flfbuf)
			tp = flftype;
		else if ((tp = flfound[unit]) == NULL) {
			finding = 1;
			if ((tp = fltry(unit, flx.x_tries & 1)) == NULL)
				tp = fltry(unit, 0);
		} else if (flx.x_sect + flx.x_left > tp->ft_size) {
			if (flx.x_sect >= tp->ft_size) {
				if (flx.x_sect > tp->ft_size) {
					bp->b_error = EINVAL;
					bp->b_flags |= B_ERROR;
				}
				fldone(bp);		/* at the end */
				continue;
			}
			flx.x_left = tp->ft_size - flx.x_sect;
		}
		if (flx.x_tries >= FLTRIES) {
			if (flx.x_late) {
				printf("fl%d: not ready\n", unit);
				bp->b_error = ENXIO;
			} else if (finding) {
				printf("fl%d: format unknown st0=%b st1=%b\n",
				    unit, flst[0], ST0_BITS, flst[1], ST1_BITS);
				bp->b_error = EIO;
			} else {
				printf("fl%d: hard error sn%D (sector %d) "
				    "st0=%b st1=%b\n", unit, bp->b_blkno,
				    flx.x_sect, flst[0], ST0_BITS,
				    flst[1], ST1_BITS);
				bp->b_error = flst[1] & ST1_PROTECTED ?
				    EROFS : EIO;
			}
			bp->b_flags |= B_ERROR;
			fldone(bp);
			continue;
		}
		flidle = 0;
		if (!flwatching) {
			flwatching = 1;
			timeout(flwatch, (caddr_t)0, hz);
		}
		if (flx.x_reset) {
			outb(DMA_MASK, DMA_SHUT);
			outb(FL_DOR, 0);
			/*
			 * Hold the reset for at least 4 us.  The delay reads a
			 * port that no device uses, not the controller's
			 * status: in QEMU, reading the status ends the reset,
			 * and then no interrupt comes.
			 */
			for (i = 0; i < 10; i++)
				(void) inb(IO_DELAY);
			flmotor = -1;
			flcyl[0] = flcyl[1] = -1;
			flx.x_state = FL_RESET;
			flx.x_wait = FLLATE;
			outb(FL_DOR, FLD_RUN | FLD_DMA);
			return;
		}
		if (flmotor != unit) {
			flmotor = unit;
			outb(FL_DOR, FLD_RUN | FLD_DMA | FLD_MOTOR << unit | unit);
			flx.x_state = FL_WAIT;
			timeout(flwake, (caddr_t)0, hz / 2);
			return;
		}
		outb(FL_RATE, tp->ft_rate);
		n = tp->ft_sects * FL_HEADS;
		flx.x_cyl = finding ? flcyl[unit] : flx.x_sect / n;
		if (flcyl[unit] < 0) {
			flx.x_cyl = 0;
			c[0] = FLC_RECAL;
			c[1] = unit;
			if (flcmd(c, 2) < 0)
				goto dead;
			flx.x_state = FL_RECAL;
			flx.x_wait = FLLATE;
			return;
		}
		if (flcyl[unit] != flx.x_cyl) {
			c[0] = FLC_SEEK;
			c[1] = unit;
			c[2] = flx.x_cyl;
			if (flcmd(c, 3) < 0)
				goto dead;
			flx.x_state = FL_SEEK;
			flx.x_wait = FLLATE;
			return;
		}
		s = flx.x_sect % n;
		head = s / tp->ft_sects;
		s %= tp->ft_sects;
		flx.x_kind = NULL;
		if (finding) {
			/* At whatever cylinder the head is on, side 0. */
			flx.x_kind = tp;
			c[0] = FLC_READID;
			c[1] = unit;
			n = 2;
		} else if (bp == &flfbuf) {
			/* The header each sector of the track gets. */
			for (i = 0; i < tp->ft_sects; i++) {
				flbp[i * 4] = flx.x_cyl;
				flbp[i * 4 + 1] = head;
				flbp[i * 4 + 2] = i + 1;
				flbp[i * 4 + 3] = 2;	/* 512 bytes */
			}
			fldma(DMAM_WRITE, flbpa, tp->ft_sects * 4);
			c[0] = FLC_FORMAT;
			c[1] = head << 2 | unit;
			c[2] = 2;
			c[3] = tp->ft_sects;
			c[4] = tp->ft_fgap;
			c[5] = 0xF6;		/* fill byte for the data */
			n = 6;
		} else {
			flx.x_now = flx.x_left;
			if (flx.x_now > tp->ft_sects - s)
				flx.x_now = tp->ft_sects - s;
			room = 0x10000L - (flx.x_addr & 0xFFFF);
			flx.x_bounce = room < 512;
			if (flx.x_bounce) {
				flx.x_now = 1;
				if ((bp->b_flags & B_READ) == 0)
					ipcopy(flx.x_addr, flbpa, 512);
			} else if ((long)flx.x_now << 9 > room)
				flx.x_now = room >> 9;
			fldma(bp->b_flags & B_READ ? DMAM_READ : DMAM_WRITE,
			    flx.x_bounce ? flbpa : flx.x_addr, flx.x_now << 9);
			c[0] = bp->b_flags & B_READ ? FLC_READ : FLC_WRITE;
			c[1] = head << 2 | unit;
			c[2] = flx.x_cyl;
			c[3] = head;
			c[4] = s + 1;
			c[5] = 2;		/* 512 bytes */
			c[6] = tp->ft_sects;
			c[7] = tp->ft_gap;
			c[8] = 0xFF;
			n = 9;
		}
		if (flcmd(c, n) < 0)
			goto dead;
		flx.x_state = FL_XFER;
		flx.x_wait = FLLATE;
		return;
	dead:
		flx.x_reset = 1;
		flx.x_late = 1;
		flx.x_tries = FLTRIES;
	}
	flx.x_state = FL_IDLE;
}

flstrategy(bp)
	register struct buf *bp;
{
	register struct fltype *tp = flkind(flunit(bp->b_dev));
	register int s;

	if (tp == NULL) {
		bp->b_error = ENXIO;
		goto bad;
	}
	if ((bp->b_bcount & 511) || bp->b_blkno < 0 ||
	    bp->b_blkno > tp->ft_size) {	/* whole sectors only */
		bp->b_error = EINVAL;
		goto bad;
	}
	if (bp->b_blkno == tp->ft_size || bp->b_bcount == 0) {
		bp->b_resid = bp->b_bcount;	/* at the diskette's end */
		goto done;
	}
	bp->b_cylin = (int)bp->b_blkno / (tp->ft_sects * FL_HEADS);
	s = splbio();
	disksort(&fltab, bp);
	if (flx.x_state == FL_IDLE)
		flgo();
	splx(s);
	return;
bad:
	bp->b_flags |= B_ERROR;
	bp->b_resid = bp->b_bcount;
done:
	iodone(bp);
}

/*
 * Make a label for the diskette, which has none of its own.  The label
 * has one partition covering the whole diskette, like the one pcdisk.c
 * makes for a disk without a label.  If the diskette's type is not known
 * yet, a sector is read first to find it.
 */
static
fllabel(dev, lp)
	dev_t dev;
	register struct disklabel *lp;
{
	register struct fltype *tp;
	register struct buf *bp;
	struct partition *pi = &lp->d_partitions[0];
	int unit = flunit(dev), i, error;

	if (flfound[unit] == NULL) {
		bp = geteblk();
		bp->b_dev = dev;
		bp->b_blkno = 0;
		bp->b_bcount = 512;
		bp->b_flags = B_READ;
		flstrategy(bp);
		iowait(bp);
		error = geterror(bp);
		brelse(bp);
		if (error)
			return (error);
	}
	if ((tp = flfound[unit]) == NULL)
		return (EIO);
	bzero(lp, sizeof (*lp));
	lp->d_magic = DISKMAGIC;
	lp->d_type = DTYPE_FLOPPY;
	for (i = 0; tp->ft_type[i]; i++)
		lp->d_typename[i] = tp->ft_type[i];
	lp->d_secsize = 512;
	lp->d_nsectors = tp->ft_sects;
	lp->d_ntracks = FL_HEADS;
	lp->d_ncylinders = tp->ft_cyls;
	lp->d_secpercyl = tp->ft_sects * FL_HEADS;
	lp->d_secperunit = tp->ft_size;
	lp->d_rpm = 300;
	lp->d_interleave = 1;
	lp->d_magic2 = DISKMAGIC;
	lp->d_bbsize = 512;
	lp->d_sbsize = 1024;
	lp->d_npartitions = 1;
	pi->p_size = tp->ft_size;
	pi->p_fstype = FS_V71K;
	pi->p_frag = 1;
	pi->p_fsize = 1024;
	lp->d_checksum = dkcksum(lp);
	return (0);
}

/*
 * FLIOC_FORMAT formats the diskette as the type the drive takes with
 * the kilobytes asked for, or, if 0 is asked for, the largest type.
 * Each track is formatted in turn, through the queue.  The diskette is
 * then known to be that type.
 */
flioctl(dev, cmd, data, flag)
	dev_t dev;
	u_int cmd;
	caddr_t data;
	int flag;
{
	register struct buf *bp = &flfbuf;
	register struct fltype *tp;
	int unit = flunit(dev), track, s, i, error = 0;

	if (cmd == DIOCGDINFO)
		return (fllabel(dev, (struct disklabel *)data));
	if (cmd != FLIOC_FORMAT)
		return (ENXIO);
	if ((flag & FWRITE) == 0)
		return (EBADF);
	for (i = 0; (tp = fltry(unit, i)) != NULL; i++)
		if (*(int *)data == 0 || *(int *)data * 2 == tp->ft_size)
			break;
	if (tp == NULL)
		return (EINVAL);
	s = splbio();
	while (bp->b_flags & B_BUSY) {
		bp->b_flags |= B_WANTED;
		sleep((caddr_t)bp, PRIBIO);
	}
	bp->b_flags = B_BUSY;
	flftype = tp;
	splx(s);
	for (track = 0; track < tp->ft_cyls * FL_HEADS && error == 0;
	    track++) {
		bp->b_flags &= ~(B_DONE | B_ERROR);
		bp->b_dev = dev;
		bp->b_blkno = track * tp->ft_sects;
		bp->b_bcount = 0;
		bp->b_error = 0;
		bp->b_cylin = track / FL_HEADS;
		s = splbio();
		disksort(&fltab, bp);
		if (flx.x_state == FL_IDLE)
			flgo();
		splx(s);
		iowait(bp);
		error = geterror(bp);
	}
	s = splbio();
	flfound[unit] = error ? NULL : tp;
	splx(s);
	if (bp->b_flags & B_WANTED)
		wakeup((caddr_t)bp);
	bp->b_flags = 0;
	return (error);
}

/*
 * The controller has finished a command, or failed it.
 */
static
flintr(arg, tf)
	int arg;
	caddr_t tf;
{
	register struct buf *bp = fltab.b_actf;
	register int unit;
	int st0, cyl, i;
	u_char c[3];

	if (bp)
		unit = flunit(bp->b_dev);
	switch (flx.x_state) {
	case FL_RESET:
		/* After a reset it reports once for each of 4 drives. */
		for (i = 0; i < 4; i++)
			(void) flsense(&st0, &cyl);
		c[0] = FLC_SPECIFY;
		c[1] = 0xDF;		/* 3 ms a step at high density */
		c[2] = 0x02;		/* 2 ms head load; use DMA */
		if (flcmd(c, 3) == 0)
			flx.x_reset = 0;
		else {
			flx.x_late = 1;
			flx.x_tries = FLTRIES;
		}
		break;
	case FL_RECAL:
	case FL_SEEK:
		if (flsense(&st0, &cyl) < 0 ||
		    (st0 & (ST0_BAD | ST0_SEEKEND)) != ST0_SEEKEND ||
		    cyl != flx.x_cyl) {
			flst[0] = st0;
			flst[1] = 0;
			flcyl[unit] = -1;
			flx.x_tries++;
			break;
		}
		flcyl[unit] = cyl;
		/* The head needs 15 ms to settle. */
		flx.x_state = FL_WAIT;
		timeout(flwake, (caddr_t)0, hz / 50 + 1);
		return;
	case FL_XFER:
		for (i = 0; i < 7; i++) {
			if ((cyl = flin()) < 0)
				break;
			flst[i] = cyl;
		}
		if (i < 7) {
			flx.x_reset = 1;
			flx.x_tries++;
			break;
		}
		if (flst[0] & ST0_BAD) {
			if (flst[1] & ST1_PROTECTED)
				flx.x_tries = FLTRIES;
			else if ((++flx.x_tries & 1) == 0)
				flcyl[unit] = -1;	/* head may be lost */
			break;
		}
		if (flx.x_kind) {
			flfound[unit] = flx.x_kind;	/* found its type */
			flx.x_tries = 0;
			break;
		}
		if (bp == &flfbuf)
			flx.x_left = 0;
		else {
			if (flx.x_bounce && (bp->b_flags & B_READ))
				ipcopy(flbpa, flx.x_addr, 512);
			flx.x_sect += flx.x_now;
			flx.x_addr += (long)flx.x_now << 9;
			flx.x_left -= flx.x_now;
		}
		flx.x_tries = 0;
		if (flx.x_left == 0)
			fldone(bp);
		break;
	default:
		(void) flsense(&st0, &cyl);	/* unexpected: clear it */
		return;
	}
	flgo();
}

/*
 * The motor has had time to start, or the head to settle.
 */
static
flwake()
{
	register int s = splbio();

	if (flx.x_state == FL_WAIT) {
		flx.x_state = FL_IDLE;
		flgo();
	}
	splx(s);
}

/*
 * Runs each second while there is work to do, and after that until the
 * motor is stopped.  An interrupt that has not come in FLLATE seconds
 * will not come, as when the drive has no diskette in it.
 */
static
flwatch()
{
	register int s = splbio();

	switch (flx.x_state) {
	case FL_IDLE:
		if (++flidle >= FLIDLE) {
			outb(FL_DOR, FLD_RUN | FLD_DMA);
			flmotor = -1;
			flwatching = 0;
			splx(s);
			return;
		}
		break;
	case FL_WAIT:
		break;
	default:
		if (--flx.x_wait > 0)
			break;
		flx.x_reset = 1;
		flx.x_late = 1;
		flx.x_tries = FLTRIES;
		flx.x_state = FL_IDLE;
		flgo();
	}
	timeout(flwatch, (caddr_t)0, hz);
	splx(s);
}
#endif /* NFL */

/*
 * SCSI disks on the Adaptec host adapter (aha.c).
 *
 * The driver scans the bus once: at start-up, before the network's
 * drivers look for their cards (devattach), or at the first open of any
 * disk if that comes sooner, as the open of the root's disk does.  Each
 * disk the driver finds becomes the next drive, in order of SCSI id.  A
 * disk, to this driver, is a direct-access device with 512-byte sectors
 * at unit 0 of its target.
 *
 * A minor device number has the drive in bits 3 to 5 and the
 * partition in the low three bits.  Bit 6 makes it the device for the
 * whole drive (pcdisk.h).
 */
#include "sd.h"
#if NSD > 0
#include "st.h"
#include "wd.h"
#include "param.h"
#include "systm.h"
#include "user.h"
#include "buf.h"
#include "conf.h"
#include "disklabel.h"
#include "disk.h"
#include "pcdisk.h"
#include "ahareg.h"
#include "dk.h"

#define	SDTRIES		4	/* times a transfer is tried */

struct sd {
	struct	dkdevice sd_dk;
	daddr_t	sd_start;	/* start of this system's PC partition */
	struct	pcgeom sd_geom;
	u_int	sd_spc;		/* sectors per cylinder */
	int	sd_target;
	int	sd_queued;	/* its transfers, queued or in the command
				   that is out (pcdkclose) */
} sd[NSD];
int	nsd;			/* how many were found */
static char sdlooked;		/* 1 while scanning, 2 when done */
#ifdef UCB_METER
static	int	sd_dkn = -1;	/* number for iostat */
#endif

struct disklabel __far sdlabel[NSD];

/*
 * The queue of transfers for all the drives, in the order disksort
 * sets.  Until a transfer is done, its b_resid holds no residual count:
 * disksort keeps the cylinder there (b_cylin).
 */
struct buf sdtab;
static int sdtries;		/* tries so far of the command that is out */

/*
 * Transfers that are queued together and are contiguous on a disk go
 * in one command, each to or from its own buffer.  A command costs the
 * processor and the disk as much for 1K as for 16K, and a file read or
 * written in order is a run of such transfers, one block each.  The
 * transfers for a file being read are queued together, and the disk is
 * held back until they all are queued (breadrun, bioplug).  SDNSEG is
 * the most transfers in one command, and SDMAXLEN the most sectors.
 */
#define	SDNSEG		AHA_NSEG
#define	SDMAXLEN	64		/* sectors */

/*
 * The transfers of the command that is out, in order, and their count.
 * These transfers are off the queue while the command is out.  disksort
 * puts a read after the first write it finds.  If it put a read among a
 * command's transfers, the read would be returned with them when the
 * command ended, without ever having been read.
 */
static struct buf *sdcur;
static int sdn;
static int sdalone;		/* send this many more one per command:
				   a command for several failed, and the
				   one that failed must be found */
static struct ccb sdccb;	/* shared by all disks, in turn */
static struct ahaseg sdsegs[SDNSEG];	/* where each piece of the data is */
static u_char sdbuf[8];		/* READ CAPACITY reply */

int	sdstrategy();
static int sdintr();

static long
get4(p)
	register u_char *p;
{
	return ((long)p[0] << 24 | (long)p[1] << 16 | (u_int)(p[2] << 8) | p[3]);
}

/*
 * Probe a target.  If the target is a disk that can be used, make it the
 * next drive.  Called at splbio.
 */
static
sdprobe(target)
	int target;
{
	register struct ccb *cp = &sdccb;
	register struct sd *sp;
	register int i;
	int st, type;
	long size, secsize, cyls;
	char name[32];

	if ((type = ahainquiry(cp, target, name, "sd")) < 0)
		return;
	if (type != 0) {
#if NST > 0
		if (type == 1)
			return;		/* a tape: st.c handles it */
#endif
		printf("sd: id %d: %s, type %d, not a disk\n", target, name,
		    type);
		return;
	}
	/* A target just switched on or reset refuses the first command. */
	for (i = 0; i < SDTRIES; i++) {
		bzero(sdbuf, sizeof (sdbuf));
		ahafill(cp, target, CCB_DATAIN, 10, fartophys(sdbuf),
		    sizeof (sdbuf));
		cp->cc_cdb[0] = SC_RDCAP;
		if ((st = ahapoll(cp)) == MBI_OK)
			break;
	}
	if (st != MBI_OK) {
		printf("sd: id %d: %s: read capacity failed (%d, %x, %x, key %d)\n",
		    target, name, st, cp->cc_hastat, cp->cc_tarstat,
		    ahasense(cp, st));
		return;
	}
	size = get4(sdbuf) + 1;
	secsize = get4(sdbuf + 4);
	if (secsize != 512) {
		printf("sd: id %d: %s: %D-byte sectors unsupported\n", target,
		    name, secsize);
		return;
	}
	if (nsd >= NSD) {
		printf("sd: id %d: %s: too many disks\n", target, name);
		return;
	}
	/*
	 * A SCSI disk has no cylinders or heads of its own.  The label
	 * gets the geometry the adapter's BIOS makes up, because the
	 * partition table and the boot code count in that geometry.
	 */
	sp = &sd[nsd];
	sp->sd_target = target;
	sp->sd_geom.pg_size = size;
	sp->sd_geom.pg_type = DTYPE_SCSI;
	if (ahaxlate() && size > 0x200000L) {
		sp->sd_geom.pg_heads = 255;
		sp->sd_geom.pg_sects = 63;
	} else {
		sp->sd_geom.pg_heads = 64;
		sp->sd_geom.pg_sects = 32;
	}
	sp->sd_spc = sp->sd_geom.pg_heads * sp->sd_geom.pg_sects;
	cyls = size / sp->sd_spc;
	sp->sd_geom.pg_cyls = cyls > 65535L ? 65535 : cyls;
	sp->sd_dk.dk_label = &sdlabel[nsd];
	printf("sd%d: %s, %D MB, id %d", nsd, name, size / 2048, target);
	if ((i = ahasync(target)) > 0)
		printf(", sync %d.%d MB/s", i / 10, i % 10);
	else if (i == 0)
		printf(", async");
	printf("\n");
	nsd++;
#ifdef UCB_METER
	/* transfer rate unknown: iostat leaves it out */
	if (sd_dkn < 0)
		dk_alloc(&sd_dkn, NSD, "sd", 0L);
#endif
}

/*
 * Find the disks, once.
 */
sdattach()
{
	register int s, t;

	while (sdlooked == 1)
		sleep((caddr_t)&sdlooked, PRIBIO);
	if (sdlooked == 0) {
		sdlooked = 1;
		s = splbio();
		if (ahaattach() == 0)
			for (t = 0; t < 8; t++)
				if (t != ahaid())
					sdprobe(t);
		splx(s);
		sdlooked = 2;
		wakeup((caddr_t)&sdlooked);
	}
}

sdopen(dev, flag, mode)
	dev_t dev;
	int flag, mode;
{
	register int unit = pcdunit(dev);

	sdattach();
	if (unit >= nsd)
		return (ENXIO);
	return (pcdkopen(&sd[unit].sd_dk, dev, mode, sdstrategy, "sd",
	    &sd[unit].sd_geom, &sd[unit].sd_start));
}

sdclose(dev, flag, mode)
	dev_t dev;
	int flag, mode;
{
	register struct sd *sp = &sd[pcdunit(dev)];

	return (pcdkclose(&sp->sd_dk, dev, mode, &sp->sd_queued));
}

daddr_t
sdsize(dev)
	dev_t dev;
{
	register struct sd *sp = &sd[pcdunit(dev)];

	if (pcdunit(dev) >= nsd || (sp->sd_dk.dk_flags & DKF_ALIVE) == 0)
		return (-1);
	return (sp->sd_dk.dk_parts[dkpart(dev)].p_size);
}

/*
 * The BIOS numbers the disks on the AT disk controller first, then
 * those of adapters with a BIOS of their own.  So a SCSI disk's place
 * among the BIOS's disks is its unit, after the wd drives there are.
 */
sdioctl(dev, cmd, data, flag)
	dev_t dev;
	int cmd;
	caddr_t data;
	int flag;
{
	int bios = pcdunit(dev);
#if NWD > 0
	extern int wdcount;

	if (pcdwhole(dev)) {
		wdattach();
		bios += wdcount;
	}
#endif
	return (pcdkioctl(&sd[pcdunit(dev)].sd_dk, dev, cmd, data, flag,
	    sdstrategy, &sd[pcdunit(dev)].sd_geom, bios,
	    &sd[pcdunit(dev)].sd_start));
}

/*
 * Send a command.  If a command is out, send it again.  Otherwise take
 * the transfer at the head of the queue off the queue, along with each
 * following transfer that continues on the disk where the run so far
 * ends, and send one command for them all.  Each transfer moves whole,
 * directly to or from its buffer.  Called at splbio.
 */
static
sdstart()
{
	register struct buf *bp, *np;
	register struct ccb *cp = &sdccb;
	struct sd *sp;
	daddr_t sect;
	int dir, i;
	u_int n;		/* sectors.  No count here is a long,
				   because long shifts are slow */

	if ((bp = sdcur) == NULL) {
		if ((bp = sdtab.b_actf) == NULL)
			return;
		n = bp->b_bcount >> 9;
		sdn = 1;
		np = bp;
		if (sdalone == 0)
			while (np->av_forw != NULL && sdn < SDNSEG &&
			    np->av_forw->b_dev == bp->b_dev &&
			    ((np->av_forw->b_flags ^ bp->b_flags) & B_READ) == 0 &&
			    np->av_forw->b_blkno == bp->b_blkno + n &&
			    n < SDMAXLEN &&
			    (np->av_forw->b_bcount >> 9) <= SDMAXLEN - n) {
				np = np->av_forw;
				n += np->b_bcount >> 9;
				sdn++;
			}
		sdcur = bp;
		sdtab.b_actf = np->av_forw;
		np->av_forw = NULL;
	} else
		for (n = 0, np = bp; np != NULL; np = np->av_forw)
			n += np->b_bcount >> 9;
	sdtab.b_active = 1;
	sp = &sd[pcdunit(bp->b_dev)];
#ifdef UCB_METER
	if (sd_dkn >= 0 && sdtries == 0) {
		int dkn = sd_dkn + pcdunit(bp->b_dev);

		dk_busy |= 1 << dkn;
		dk_xfer[dkn]++;
		dk_wds[dkn] += n << 3;
	}
#endif
	sect = bp->b_blkno + pcdkfirst(&sp->sd_dk, bp->b_dev, sp->sd_start);
	dir = bp->b_flags & B_READ ? CCB_DATAIN : CCB_DATAOUT;
	if (sdn == 1)
		ahafill(cp, sp->sd_target, dir, 10, bfpaddr(bp), bp->b_bcount);
	else {
		for (np = bp, i = 0; np != NULL; i++, np = np->av_forw)
			ahaseg(sdsegs, i, bfpaddr(np), np->b_bcount);
		ahafillsegs(cp, sdsegs, sp->sd_target, dir, 10, sdn);
	}
	cp->cc_cdb[0] = bp->b_flags & B_READ ? SC_READ10 : SC_WRITE10;
	cp->cc_cdb[2] = sect >> 24;
	cp->cc_cdb[3] = sect >> 16;
	cp->cc_cdb[4] = sect >> 8;
	cp->cc_cdb[5] = sect;
	cp->cc_cdb[7] = n >> 8;
	cp->cc_cdb[8] = n;
	ahago(cp, sdintr, 0);
}

/*
 * The command that was out is done.  how is its status from ahago.
 */
static
sdintr(how)
	int how;
{
	register struct buf *bp = sdcur, *np;
	register struct ccb *cp = &sdccb;
	register int key;
	struct sd *sp;
	static int failed;

	if (bp == NULL || sdtab.b_active == 0)
		return;
	if ((ahatest & 4) && sdn > 1 && failed < SDTRIES) {
		failed++;
		how = MBI_ABORTED;
	}
	key = ahasense(cp, how);
	if (how != MBI_OK && key != SK_RECOVERED) {
		/*
		 * Try again, unless a retry cannot help: the adapter is
		 * dead, the target is gone, or the target understood the
		 * command and refused it.
		 */
		if (how != AHA_DEAD && key != SK_ILLEGAL && key != SK_PROTECT &&
		    !(how == MBI_ERROR && cp->cc_hastat == HS_SELTIMEOUT) &&
		    ++sdtries < SDTRIES) {
			sdstart();
			return;
		}
		/*
		 * A command for several transfers failed, so one of them
		 * has the error.  The transfers all go back to the head of
		 * the queue and each is sent by itself.  Each then succeeds
		 * or gets the error.
		 */
		if (sdn > 1) {
			printf("sd%d: %d-block command failed, retrying singly\n",
			    pcdunit(bp->b_dev), sdn);
			for (np = bp; np->av_forw != NULL; np = np->av_forw)
				;
			if ((np->av_forw = sdtab.b_actf) == NULL)
				sdtab.b_actl = np;
			sdtab.b_actf = bp;
			sdcur = NULL;
			sdalone = sdn;
			sdtries = 0;
			sdstart();
			return;
		}
		harderr(bp, "sd");
		if (how < 0)
			printf("%s\n", how == AHA_DEAD ? "adapter dead" :
			    "timeout");
		else if (key >= 0)
			printf("sense key %d, code %x/%x\n", key,
			    cp->cc_cdb[cp->cc_cdblen + 12],
			    cp->cc_cdb[cp->cc_cdblen + 13]);
		else
			printf("mailbox %d, adapter %x, target %x\n", how,
			    cp->cc_hastat, cp->cc_tarstat);
		bp->b_flags |= B_ERROR;
		bp->b_error = EIO;
	}
	sdtries = 0;
#ifdef UCB_METER
	if (sd_dkn >= 0)
		dk_busy &= ~(1 << (sd_dkn + pcdunit(bp->b_dev)));
#endif
	sdcur = NULL;
	sp = &sd[pcdunit(bp->b_dev)];	/* a command's are all one drive's */
	while (bp != NULL) {
		np = bp->av_forw;
		bp->b_resid = bp->b_flags & B_ERROR ? bp->b_bcount : 0;
		iodone(bp);
		sp->sd_queued--;
		bp = np;
	}
	if (sp->sd_queued == 0 && (sp->sd_dk.dk_flags & DKF_CLOSING))
		wakeup((caddr_t)&sp->sd_queued);
	if (sdalone)
		sdalone--;
	sdtab.b_active = 0;
	sdstart();
}

/*
 * Write count sectors from physical address addr to sector blkno of a
 * partition, by polling.  This is for a crash dump (machdep.c,
 * dumpsys).  Interrupts are off and a command may be out, so the
 * adapter and the bus are reset first.  A target refuses the first
 * command after a reset, so each write is tried up to SDTRIES times.
 * Returns 0, or an error number.
 */
sddump(dev, blkno, addr, count)
	dev_t dev;
	daddr_t blkno;
	long addr;
	int count;
{
	register struct sd *sp = &sd[pcdunit(dev)];
	register struct ccb *cp = &sdccb;
	register int i;
	struct partition *pp;
	daddr_t sect;
	static char reset;

	if (pcdunit(dev) >= nsd || (sp->sd_dk.dk_flags & DKF_ALIVE) == 0)
		return (ENXIO);
	pp = &sp->sd_dk.dk_parts[dkpart(dev)];
	if (blkno < 0 || blkno + count > pp->p_size)
		return (EINVAL);
	if (!reset) {
		reset = 1;
		if (ahadumpreset())
			return (EFAULT);
	}
	sect = blkno + sp->sd_start + pp->p_offset;
	for (i = 0; i < SDTRIES; i++) {
		ahafill(cp, sp->sd_target, CCB_DATAOUT, 10, addr,
		    (u_int)count << 9);
		cp->cc_cdb[0] = SC_WRITE10;
		cp->cc_cdb[2] = sect >> 24;
		cp->cc_cdb[3] = sect >> 16;
		cp->cc_cdb[4] = sect >> 8;
		cp->cc_cdb[5] = sect;
		cp->cc_cdb[7] = count >> 8;
		cp->cc_cdb[8] = count;
		if (ahapoll(cp) == MBI_OK)
			return (0);
	}
	return (EIO);
}

sdstrategy(bp)
	register struct buf *bp;
{
	register struct sd *sp;
	register int s;

	if (bp == NULL) {		/* start what bioplug held back */
		s = splbio();
		if (sdtab.b_active == 0)
			sdstart();
		splx(s);
		return;
	}
	if (pcdunit(bp->b_dev) >= nsd ||
	    ((sp = &sd[pcdunit(bp->b_dev)])->sd_dk.dk_flags & DKF_ALIVE) == 0) {
		bp->b_error = ENXIO;
		goto bad;
	}
	if (bp->b_bcount & 511) {	/* whole sectors only */
		bp->b_error = EINVAL;
		goto bad;
	}
	s = pcdkcheck(bp, &sp->sd_dk, &sp->sd_geom);
	if (s < 0)
		goto bad;
	if (s == 0)			/* at the partition's end */
		goto done;
	if (bp->b_bcount == 0) {
		bp->b_resid = 0;
		goto done;
	}
	bp->b_cylin = (bp->b_blkno +
	    pcdkfirst(&sp->sd_dk, bp->b_dev, sp->sd_start)) / sp->sd_spc;
	s = splbio();
	sp->sd_queued++;
	disksort(&sdtab, bp);
	if (sdtab.b_active == 0 && bioplug == 0)
		sdstart();
	splx(s);
	return;
bad:
	bp->b_flags |= B_ERROR;
	bp->b_resid = bp->b_bcount;
done:
	iodone(bp);
}
#endif /* NSD */

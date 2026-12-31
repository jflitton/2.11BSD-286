/*
 * Code shared by the drivers for a PC's hard disks.
 *
 * Several systems can share a PC's hard disk.  The partition table at the
 * end of the disk's first sector gives up to four of them a run of
 * sectors each, called a PC partition here.  A type number in each entry
 * says which system the PC partition belongs to.  A driver treats this
 * system's PC partition as the whole disk.  The disklabel is in that PC
 * partition's second sector, and the label's partitions count from the PC
 * partition's start.  If the disk has no table, or no entry for this
 * system, the whole disk is this system's.
 *
 * Each drive also has a device for the whole of it (PCD_WHOLE in
 * pcdisk.h), which has no partitions, and which fdisk(8) uses.
 */
#include "wd.h"
#include "sd.h"
#if NWD > 0 || NSD > 0
#include "param.h"
#include "systm.h"
#include "user.h"
#include "buf.h"
#include "stat.h"
#include "ioctl.h"
#include "syslog.h"
#include "disklabel.h"
#include "disk.h"
#include "pcdisk.h"

/*
 * Read the partition table.  dev is a partition that the driver has, for
 * now, made the whole disk, and strat is the driver's strategy routine.
 * Returns the first sector of this system's PC partition and stores its
 * size in *sizep.  Returns 0 if the disk has no table, has no entry for
 * this system, or cannot be read.
 */
static daddr_t
pcpart(dev, strat, sizep)
	dev_t dev;
	int (*strat)();
	daddr_t *sizep;
{
	register struct buf *bp;
	register struct pcpart __far *pp;
	u_char __far *sect;
	daddr_t start = 0;
	int i;

	bp = geteblk();
	bp->b_dev = dev;
	bp->b_blkno = 0;
	bp->b_bcount = 512;
	bp->b_flags = B_BUSY | B_READ;
	bp->b_cylin = 0;
	(*strat)(bp);
	biowait(bp);
	if ((bp->b_flags & B_ERROR) == 0) {
		sect = (u_char __far *)mapin(bp);
		pp = (struct pcpart __far *)(sect + PCP_TABLE);
		if (sect[510] == 0x55 && sect[511] == 0xAA)
			for (i = 0; i < PCP_NPART; i++, pp++)
				if (pp->pp_type == PCP_2BSD && pp->pp_start &&
				    pp->pp_size) {
					start = pp->pp_start;
					*sizep = pp->pp_size;
					break;
				}
		mapout(bp);
	}
	u.u_error = 0;
	bp->b_flags = B_INVAL | B_AGE;
	brelse(bp);
	return (start);
}

/*
 * This system's part of a drive, by the partition table that is on the
 * drive now: returns its first sector, and stores its size in *sizep.
 * It is the whole drive if the table gives the system no part, or one
 * that runs past the drive's end.  dev and strat are as for pcpart.
 */
static daddr_t
pcarea(dev, strat, gp, sizep)
	dev_t dev;
	int (*strat)();
	register struct pcgeom *gp;
	daddr_t *sizep;
{
	daddr_t start, psize;

	*sizep = gp->pg_size;
	start = pcpart(dev, strat, &psize);
	if (start == 0 || start >= gp->pg_size ||
	    psize > gp->pg_size - start)
		return (0);
	*sizep = psize;
	return (start);
}

/*
 * Make a label with one partition, of size sectors.  The speed, the
 * interleave, and the boot block and super block sizes are the ones
 * tools/mkdisk.py writes in a label.  disklabel complains if they are
 * missing.
 */
static
mklabel(lp, gp, size)
	register struct disklabel *lp;
	register struct pcgeom *gp;
	daddr_t size;
{
	register struct partition *pi = &lp->d_partitions[0];

	bzero(lp, sizeof (*lp));
	lp->d_type = gp->pg_type;
	lp->d_secsize = 512;
	lp->d_nsectors = gp->pg_sects;
	lp->d_ntracks = gp->pg_heads;
	lp->d_ncylinders = gp->pg_cyls;
	lp->d_secpercyl = gp->pg_heads * gp->pg_sects;
	lp->d_secperunit = size;
	lp->d_rpm = 3600;
	lp->d_interleave = 1;
	lp->d_bbsize = 512;
	lp->d_sbsize = 1024;
	lp->d_npartitions = 1;
	pi->p_size = size;
	pi->p_fstype = FS_V71K;
	pi->p_frag = 1;
	pi->p_fsize = 1024;
}

/*
 * Give a drive such a label: it has none, or its own is not read yet.
 */
static
dfltlabel(dk, lp, gp, size)
	struct dkdevice *dk;
	register struct disklabel *lp;
	struct pcgeom *gp;
	daddr_t size;
{
	mklabel(lp, gp, size);
	bcopy(lp->d_partitions, dk->dk_parts, sizeof (lp->d_partitions));
}

/*
 * The geometry the BIOS has for each of its first four hard disks, as
 * heads and sectors per track, or 0 if the BIOS has no such disk.  The
 * kernel asked as it started (mch_start.s).
 */
extern	u_int biosgeom[4][2];

/*
 * The label of the device for a whole drive.  It gives the drive's
 * size, and the geometry the BIOS has for the drive, if the BIOS knows
 * it.  The partition table counts in the BIOS's geometry, and so does
 * the program that reads the table to start a system.  For an IDE
 * drive this can differ from the geometry the drive reports.  bios is
 * the drive's place among the BIOS's hard disks, from 0.
 */
static
wholelabel(lp, gp, bios)
	register struct disklabel *lp;
	register struct pcgeom *gp;
	int bios;
{
	daddr_t cyls;

	mklabel(lp, gp, gp->pg_size);
	if (bios >= 0 && bios < 4 && biosgeom[bios][0] && biosgeom[bios][1]) {
		lp->d_ntracks = biosgeom[bios][0];
		lp->d_nsectors = biosgeom[bios][1];
	}
	lp->d_secpercyl = lp->d_ntracks * lp->d_nsectors;
	cyls = gp->pg_size / lp->d_secpercyl;
	lp->d_ncylinders = cyls > 65535L ? 65535 : cyls;
	lp->d_magic = lp->d_magic2 = DISKMAGIC;
	lp->d_checksum = dkcksum(lp);
}

/*
 * The drive's sector where the device dev begins: for a partition, the
 * partition's start within this system's PC partition, which starts at
 * sector start.
 */
daddr_t
pcdkfirst(dk, dev, start)
	struct dkdevice *dk;
	dev_t dev;
	daddr_t start;
{
	if (pcdwhole(dev))
		return (0);
	return (start + dk->dk_parts[dkpart(dev)].p_offset);
}

/*
 * Check that a transfer lies within its device, as partition_check
 * does for a partition, and returns what partition_check returns.  The
 * device for the whole drive ends where the drive ends, and none of its
 * sectors is kept from being written.
 */
pcdkcheck(bp, dk, gp)
	register struct buf *bp;
	struct dkdevice *dk;
	struct pcgeom *gp;
{
	daddr_t sz;

	if (!pcdwhole(bp->b_dev))
		return (partition_check(bp, dk));
	sz = (bp->b_bcount + 511) >> 9;
	if (bp->b_blkno < 0 || bp->b_blkno + sz > gp->pg_size) {
		sz = gp->pg_size - bp->b_blkno;
		if (sz == 0) {
			bp->b_resid = bp->b_bcount;
			return (0);
		}
		if (sz < 0) {
			bp->b_error = EINVAL;
			return (-1);
		}
		bp->b_bcount = sz << 9;
	}
	return (1);
}

/*
 * Does each of a label's partitions fit within this system's PC
 * partition, of size sectors?  A partition that ran past the PC
 * partition's end would overlap another system's.
 */
static
pcfits(lp, size)
	register struct disklabel *lp;
	daddr_t size;
{
	register struct partition *pi;
	int i;

	if (lp->d_npartitions > MAXPARTITIONS)
		return (0);
	for (pi = lp->d_partitions, i = 0; i < lp->d_npartitions; i++, pi++)
		if (pi->p_offset > size || pi->p_size > size - pi->p_offset)
			return (0);
	return (1);
}

/*
 * On the first open of a drive, find this system's PC partition and
 * read the label in it.  dev is any partition of the drive.  strat and
 * name are the driver's strategy routine and name.  dk->dk_label points
 * to where the label is kept.  *startp is where the driver keeps the
 * first sector of this system's PC partition, which its strategy
 * routine adds to every sector number.  *startp is 0 while the drive's
 * first sector is read, and is set after that.  May sleep.
 */
static
pcdklabel(dk, dev, strat, name, gp, startp)
	register struct dkdevice *dk;
	dev_t dev;
	int (*strat)();
	char *name;
	struct pcgeom *gp;
	daddr_t *startp;
{
	struct disklabel locallabel;
	register struct disklabel *lp = &locallabel;
	daddr_t start, size;
	char *msg;

	dev &= ~7;			/* partition a */
	*startp = 0;
	dfltlabel(dk, lp, gp, gp->pg_size);	/* the whole drive */
	start = pcarea(dev, strat, gp, &size);
	if (start != 0) {
		*startp = start;
		dfltlabel(dk, lp, gp, size);
	}
	gp->pg_part = size;
	msg = readdisklabel(dev, strat, lp);
	if (msg == 0 && !pcfits(lp, size))
		msg = "label does not fit";
	if (msg != 0) {
		log(LOG_NOTICE, "%s%da is entire disk: %s\n", name,
		    pcdunit(dev), msg);
		dfltlabel(dk, lp, gp, size);
	} else if (lp->d_secperunit != size) {
		/*
		 * The label may have been made for a smaller drive.  The
		 * kernel's copy gives the size of this drive, which
		 * partition(8) reads from disklabel's output.
		 */
		lp->d_secperunit = size;
		lp->d_checksum = 0;
		lp->d_checksum = dkcksum(lp);
	}
	bcopy(lp, dk->dk_label, sizeof (struct disklabel));
	bcopy(lp->d_partitions, dk->dk_parts, sizeof (lp->d_partitions));
}

/*
 * The rest of a disk driver's open routine, once the drive is known to
 * be there.  Reads the label on the first open, and records which
 * partition is open, as a block or a character device.  *startp is
 * where the driver keeps the first sector of this system's PC
 * partition.  The device for the whole drive has no label to read, and
 * is not counted as an open partition: the partition table that was
 * written through it is read at the next first open of a partition.
 */
pcdkopen(dk, dev, mode, strat, name, gp, startp)
	register struct dkdevice *dk;
	dev_t dev;
	int mode;
	int (*strat)();
	char *name;
	struct pcgeom *gp;
	daddr_t *startp;
{
	register int mask = 1 << dkpart(dev);

	if (pcdwhole(dev)) {
		if (mode != S_IFCHR)
			return (ENXIO);
		dk->dk_flags |= DKF_ALIVE;
		return (0);
	}
	while (dk->dk_flags & (DKF_OPENING | DKF_CLOSING))
		sleep((caddr_t)dk, PRIBIO);
	if (dk->dk_openmask == 0) {
		dk->dk_flags |= DKF_OPENING | DKF_ALIVE;
		pcdklabel(dk, dev, strat, name, gp, startp);
		dk->dk_flags &= ~DKF_OPENING;
		wakeup((caddr_t)dk);
	}
	if (dkpart(dev) >= dk->dk_label->d_npartitions)
		return (ENXIO);
	dkoverlapchk(dk->dk_openmask, dev, dk->dk_label, name);
	if (mode == S_IFCHR)
		dk->dk_copenmask |= mask;
	else if (mode == S_IFBLK)
		dk->dk_bopenmask |= mask;
	else
		return (EINVAL);
	dk->dk_openmask |= mask;
	return (0);
}

/*
 * A disk driver's close routine.  When the drive's last open partition
 * is closed, wait until the drive has no transfer left to do, as
 * raclose does (pdpuba/ra.c).  The next open reads the label again, and
 * while it does the drive has no partitions and no PC partition
 * (pcdklabel).  A block written through the buffers can still be in the
 * driver's queue when its device is closed.  The driver works out the
 * block's sector when it starts the transfer, so a block left in the
 * queue would be written over some other part of the drive.
 *
 * *queued is the driver's count of the drive's transfers, queued or
 * with the drive.  The driver changes it at splbio.  When the count
 * reaches 0 and DKF_CLOSING is set, the driver wakes up whoever sleeps
 * on queued.  May sleep.
 */
pcdkclose(dk, dev, mode, queued)
	register struct dkdevice *dk;
	dev_t dev;
	int mode;
	register int *queued;
{
	register int mask = 1 << dkpart(dev);
	int s;

	if (pcdwhole(dev))
		return (0);
	if (mode == S_IFCHR)
		dk->dk_copenmask &= ~mask;
	else if (mode == S_IFBLK)
		dk->dk_bopenmask &= ~mask;
	else
		return (EINVAL);
	dk->dk_openmask = dk->dk_bopenmask | dk->dk_copenmask;
	if (dk->dk_openmask == 0) {
		dk->dk_flags |= DKF_CLOSING;
		s = splbio();
		while (*queued)
			sleep((caddr_t)queued, PRIBIO);
		splx(s);
		dk->dk_flags &= ~DKF_CLOSING;
		wakeup((caddr_t)dk);
	}
	return (0);
}

/*
 * A driver's ioctl routine, for the label.  A new label is checked the
 * same way as one read from the drive: a partition that runs past this
 * system's PC partition is refused, before the label is set or written.
 * The device for the whole drive has a label only to be read, for the
 * drive's size and geometry.  bios is the drive's place among the BIOS's
 * hard disks, from 0.  PCDIOCRRPART (pcdisk.h) on that device compares
 * the part of the drive that the system is using, which starts at
 * *startp, with the one the table on the drive gives it now.
 */
pcdkioctl(dk, dev, cmd, data, flag, strat, gp, bios, startp)
	struct dkdevice *dk;
	dev_t dev;
	int cmd;
	caddr_t data;
	int flag;
	int (*strat)();
	struct pcgeom *gp;
	int bios;
	daddr_t *startp;
{
	daddr_t start, size;

	if (pcdwhole(dev)) {
		if (cmd == PCDIOCRRPART) {
			if (dk->dk_openmask == 0)
				return (0);
			start = pcarea(dev, strat, gp, &size);
			return (start == *startp && size == gp->pg_part ?
			    0 : EBUSY);
		}
		if (cmd != DIOCGDINFO)
			return (EINVAL);
		wholelabel((struct disklabel *)data, gp, bios);
		return (0);
	}
	if ((cmd == DIOCSDINFO || cmd == DIOCWDINFO) &&
	    !pcfits((struct disklabel *)data, gp->pg_part))
		return (ENOSPC);
	return (ioctldisklabel(dev, cmd, data, flag, dk, strat));
}
#endif /* NWD || NSD */

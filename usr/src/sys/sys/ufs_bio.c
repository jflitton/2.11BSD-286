/*
 * Copyright (c) 1986 Regents of the University of California.
 * All rights reserved.  The Berkeley software License Agreement
 * specifies the terms and conditions for redistribution.
 *
 *	@(#)ufs_bio.c	2.3 (2.11BSD) 2026/5/13
 */

#include "param.h"
#include "buf.h"
#include "user.h"
#include "conf.h"
#include "fs.h"
#include "dk.h"
#include "systm.h"
#include "map.h"
#include "uba.h"
#include "trace.h"
#include "ram.h"

/*
 * moved here from trace.h since all but one entry are used in this file
*/
#if defined(KERNEL) && defined(UCB_METER) && !defined(SUPERVISOR)
u_long tracebuf[TR_NUM_210];
#endif

/*
 * The aged queue holds buffers whose blocks are not expected to be
 * wanted again soon: file data read or written up to the end of the
 * block, and blocks written because their buffer was wanted or because
 * the disks were being synced.  These buffers used to be reused first,
 * before any buffer on the LRU queue.  So however many buffers there
 * were, a file read twice came from the disk twice, and the other
 * blocks (directories, inodes and indirect blocks) had nearly all the
 * buffers.
 *
 * Now agekeep of the aged buffers are kept (getnewbuf).  agekeep is the
 * number of buffers beyond NBUFMIN, so the other blocks still have what
 * they always had, and a machine with only NBUFMIN buffers works as it
 * did.  nage is how many buffers the aged queue holds, not counting
 * empty ones, which are at its head and are reused first.
 */
int	nage;
int	agekeep;

/* The most blocks breada reads ahead, RAMAX or fewer.  (patchable) */
int	ramax = RAMAX;

/*
 * Not zero while breadrun puts transfers that are to go together in a
 * driver's queue.  Meanwhile, a driver that can do several transfers in
 * one command (D_RUNS) does not start an idle disk.  It starts the disk
 * when its strategy routine is called with no buffer.
 */
int	bioplug;

static struct buf *breadrun();

/*
 * Read in (if necessary) the block and return a buffer pointer.
 */
struct buf *
bread(dev, blkno)
	dev_t dev;
	daddr_t blkno;
{
	register struct buf *bp;

	bp = getblk(dev, blkno);
	if (bp->b_flags&(B_DONE|B_DELWRI)) {
		trace(TR_BREADHIT);
		return (bp);
	}
	bp->b_flags |= B_READ;
	bp->b_bcount = DEV_BSIZE;	/* XXX? KB */
	(*bdevsw[major(dev)].d_strategy)(bp);
	trace(TR_BREADMISS);
	u.u_ru.ru_inblock++;		/* pay for read */
	biowait(bp);
	return(bp);
}

/*
 * Read in the block, like bread, but also start I/O on the
 * read-ahead block (which is not allocated to the caller).
 * With more than one block to read ahead, breadrun does the work.
 *
 * First check whether there is anything to start, by looking for the
 * last of the blocks ahead only.  If that block is in the cache, all are
 * taken to be, and bread handles the block.  So a file read again from
 * the buffers, or a program run again, costs only that check here.  If
 * the last block is here and some before it are not, those are read as
 * the reader reaches them.
 */
struct buf *
breada(dev, blkno, rablkno, n)
	register dev_t dev;
	daddr_t blkno;
	daddr_t rablkno;
	int n;
{
	register struct buf *bp, *rabp;

	if (rablkno == 0)
		return (bread(dev, blkno));
	if (n > ramax)
		n = ramax;
	if (n > RAMAX)
		n = RAMAX;
	if (n < 1)
		n = 1;
	if (incore(dev, rablkno + (n - 1))) {
		trace(TR_BREADHITRA);
		return (bread(dev, blkno));
	}
	if (n > 1 && (bdevsw[major(dev)].d_flags & D_RUNS))
		return (breadrun(dev, blkno, rablkno, n));
	bp = NULL;
	/*
	 * If the block isn't in core, then allocate
	 * a buffer and initiate i/o (getblk checks
	 * for a cache hit).
	 */
	if (!incore(dev, blkno)) {
		bp = getblk(dev, blkno);
		if ((bp->b_flags&(B_DONE|B_DELWRI)) == 0) {
			bp->b_flags |= B_READ;
			bp->b_bcount = DEV_BSIZE;	/* XXX? KB */
			(*bdevsw[major(dev)].d_strategy)(bp);
			trace(TR_BREADMISS);
			u.u_ru.ru_inblock++;		/* pay for read */
		}
		else
			trace(TR_BREADHIT);
	}

	/*
	 * Start i/o on the read-ahead block, which was not in the
	 * cache when checked above (as above).
	 */
	rabp = getblk(dev, rablkno);
	if (rabp->b_flags & (B_DONE|B_DELWRI)) {
		brelse(rabp);
		trace(TR_BREADHITRA);
	} else {
		rabp->b_flags |= B_READ|B_ASYNC;
		rabp->b_bcount = DEV_BSIZE;	/* XXX? KB */
		(*bdevsw[major(dev)].d_strategy)(rabp);
		trace(TR_BREADMISSRA);
		u.u_ru.ru_inblock++;	/* pay in advance */
	}

	/*
	 * If block was in core, let bread get it.
	 * If block wasn't in core, then the read was started
	 * above, and just wait for it.
	 */
	if (bp == NULL)
		return (bread(dev, blkno));
	biowait(bp);
	return (bp);
}

/*
 * breada with n blocks to read ahead, from rablkno on.  The blocks
 * follow one another on the disk, and the disk's driver sends waiting
 * transfers for consecutive blocks as one command (D_RUNS, sdstart).
 * A disk command costs as much for one block as for sixteen, so the
 * blocks are not read one at a time as the reader reaches each.
 * Instead the caller comes here only at some of a file's blocks
 * (RATIME, rwip), RAMAX/2 apart.  After the first time, half of the
 * RAMAX blocks ahead are not here yet, and the reader still has the
 * other half to go through.  So the disk and the reader work at the
 * same time.
 *
 * The block itself, if it has to be read, and the blocks ahead go to
 * the driver together.  The driver is held back (bioplug) until all are
 * in its queue, then told to go by a call with no transfer.  A buffer is
 * taken for a block ahead only if one is free without waiting.  So
 * nothing here waits while it holds buffers that no command has been
 * sent for.
 */
static struct buf *
breadrun(dev, blkno, rablkno, n)
	register dev_t dev;
	daddr_t blkno;
	daddr_t rablkno;
	int n;
{
	register struct buf *bp, *rabp;
	register int k;
	struct buf *dp, *rab[RAMAX];
	int (*strategy)() = bdevsw[major(dev)].d_strategy;
	int nra, start;

	bp = NULL;
	start = 0;
	if (!incore(dev, blkno)) {
		bp = getblk(dev, blkno);
		if ((bp->b_flags&(B_DONE|B_DELWRI)) == 0) {
			bp->b_flags |= B_READ;
			bp->b_bcount = DEV_BSIZE;
			start = 1;
			trace(TR_BREADMISS);
			u.u_ru.ru_inblock++;		/* pay for read */
		}
		else
			trace(TR_BREADHIT);
	}
	for (nra = 0, k = 0; k < n; k++, rablkno++) {
		if (incore(dev, rablkno)) {
			trace(TR_BREADHITRA);
			continue;
		}
		if ((rabp = getnewbuf(1)) == NULL)
			break;
		dp = BUFHASH(dev, rablkno);
		bfree(rabp);
		bremhash(rabp);
		binshash(rabp, dp);
		rabp->b_dev = dev;
		rabp->b_blkno = fsbtodb(rablkno);
		rabp->b_error = 0;
		rabp->b_flags |= B_READ|B_ASYNC;
		rabp->b_bcount = DEV_BSIZE;
		rab[nra++] = rabp;
		trace(TR_BREADMISSRA);
		u.u_ru.ru_inblock++;		/* pay in advance */
	}
	bioplug++;
	if (start)
		(*strategy)(bp);
	for (k = 0; k < nra; k++)
		(*strategy)(rab[k]);
	bioplug--;
	(*strategy)((struct buf *)NULL);
	if (bp == NULL)
		return (bread(dev, blkno));
	biowait(bp);
	return (bp);
}

/*
 * Write the buffer, waiting for completion.
 * Then release the buffer.
 */
bwrite(bp)
	register struct buf *bp;
{
	register flag;

	flag = bp->b_flags;
	bp->b_flags &= ~(B_READ | B_DONE | B_ERROR | B_DELWRI);
	if ((flag&B_DELWRI) == 0)
		u.u_ru.ru_oublock++;		/* noone paid yet */
	trace(TR_BWRITE);
	bp->b_bcount = DEV_BSIZE;		/* XXX? KB */
	(*bdevsw[major(bp->b_dev)].d_strategy)(bp);

	/*
	 * If the write was synchronous, then await i/o completion.
	 * If the write was "delayed", then we put the buffer on
	 * the q of blocks awaiting i/o completion status.
	 */
	if ((flag&B_ASYNC) == 0) {
		biowait(bp);
		brelse(bp);
	} else if (flag & B_DELWRI)
		bp->b_flags |= B_AGE;
}

/*
 * Release the buffer, marking it so that if it is grabbed
 * for another purpose it will be written out before being
 * given up (e.g. when writing a partial block where it is
 * assumed that another write for the same block will soon follow).
 * This can't be done for magtape, since writes must be done
 * in the same order as requested.
 */
bdwrite(bp)
	register struct buf *bp;
{

	if ((bp->b_flags&B_DELWRI) == 0)
		u.u_ru.ru_oublock++;		/* noone paid yet */
	if (bdevsw[major(bp->b_dev)].d_flags & B_TAPE) {
		bawrite(bp);
	}
	else {
		bp->b_flags |= B_DELWRI | B_DONE;
		brelse(bp);
	}
}

/*
 * Release the buffer, with no I/O implied.
 */
brelse(bp)
	register struct buf *bp;
{
	register struct buf *flist;
	register s;

	trace(TR_BRELSE);
	/*
	 * If someone's waiting for the buffer, or
	 * is waiting for a buffer, wake 'em up.
	 */
	if (bp->b_flags&B_WANTED)
		wakeup((caddr_t)bp);
	if (bfreelist[0].b_flags&B_WANTED) {
		bfreelist[0].b_flags &= ~B_WANTED;
		wakeup((caddr_t)bfreelist);
	}
	if (bp->b_flags&B_ERROR)
		if (bp->b_flags & B_LOCKED)
			bp->b_flags &= ~B_ERROR;	/* try again later */
		else
			bp->b_dev = NODEV;  		/* no assoc */

	/*
	 * Stick the buffer back on a free list.
	 */
	s = splbio();
	if (bp->b_flags & (B_ERROR|B_INVAL)) {
		/* block has no info ... put at front of most free list */
		flist = &bfreelist[BQ_AGE];
		binsheadfree(bp, flist);
	} else {
		if (bp->b_flags & B_LOCKED)
			flist = &bfreelist[BQ_LOCKED];
		else if (bp->b_flags & B_AGE) {
			flist = &bfreelist[BQ_AGE];
			bp->b_flags |= B_AGED;
			nage++;
		} else
			flist = &bfreelist[BQ_LRU];
		binstailfree(bp, flist);
	}
	bp->b_flags &= ~(B_WANTED|B_BUSY|B_ASYNC|B_AGE);
	splx(s);
}

/*
 * See if the block is associated with some buffer
 * (mainly to avoid getting hung up on a wait in breada)
 */
incore(dev, blkno)
	register dev_t dev;
	daddr_t blkno;
{
	register struct buf *bp;
	register struct buf *dp;

	dp = BUFHASH(dev, blkno);
	blkno = fsbtodb(blkno);
	for (bp = dp->b_forw; bp != dp; bp = bp->b_forw)
		if (bp->b_blkno == blkno && bp->b_dev == dev &&
		    (bp->b_flags & B_INVAL) == 0)
			return (1);
	return (0);
}

/*
 * Assign a buffer for the given block.  If the appropriate
 * block is already associated, return it; otherwise search
 * for the oldest non-busy buffer and reassign it.
 *
 * We use splx here because this routine may be called
 * on the interrupt stack during a dump, and we don't
 * want to lower the ipl back to 0.
 */
struct buf *
getblk(dev, blkno)
	register dev_t dev;
	daddr_t blkno;
{
	register struct buf *bp, *dp;
	daddr_t dblkno;
	int s;

#ifdef DIAGNOSTIC
	if (major(dev) >= nblkdev)
		panic("blkdev");
#endif
	/*
	 * Search the cache for the block.  If we hit, but
	 * the buffer is in use for i/o, then we wait until
	 * the i/o has completed.
	 */
	dp = BUFHASH(dev, blkno);
	dblkno = fsbtodb(blkno);
loop:
	for (bp = dp->b_forw; bp != dp; bp = bp->b_forw) {
		if (bp->b_blkno != dblkno || bp->b_dev != dev ||
		    bp->b_flags&B_INVAL)
			continue;
		s = splbio();
		if (bp->b_flags&B_BUSY) {
			bp->b_flags |= B_WANTED;
			sleep((caddr_t)bp, PRIBIO+1);
			splx(s);
			goto loop;
		}
		splx(s);
		notavail(bp);
		return (bp);
	}
	bp = getnewbuf(0);
	bfree(bp);
	bremhash(bp);
	binshash(bp, dp);
	bp->b_dev = dev;
	bp->b_blkno = dblkno;
	bp->b_error = 0;
	return (bp);
}

/*
 * get an empty block,
 * not assigned to any particular device
 */
struct buf *
geteblk()
{
	register struct buf *bp, *flist;

	bp = getnewbuf(0);
	bp->b_flags |= B_INVAL;
	bfree(bp);
	bremhash(bp);
	flist = &bfreelist[BQ_AGE];
	binshash(bp, flist);
	bp->b_dev = (dev_t)NODEV;
	bp->b_error = 0;
	return (bp);
}

/*
 * Find a buffer which is available for use.
 * Select something from a free list.
 * Preference is to the AGE list while it has an empty buffer, or more
 * than agekeep buffers with data in them.  Next comes the LRU list,
 * then the AGE list again.  If no buffer is free now, wait for one, or
 * with nowait return NULL.
 */
struct buf *
getnewbuf(nowait)
	int nowait;
{
	register struct buf *bp, *dp;
	int s;

loop:
	s = splbio();
	dp = &bfreelist[BQ_AGE];
	if (dp->av_forw == dp ||
	    (dp->av_forw->b_flags & B_AGED) && nage <= agekeep)
		if (bfreelist[BQ_LRU].av_forw != &bfreelist[BQ_LRU])
			dp = &bfreelist[BQ_LRU];
	if (dp->av_forw == dp) {
		if (nowait) {
			splx(s);
			return (NULL);
		}
		dp = bfreelist;		/* no free blocks */
		dp->b_flags |= B_WANTED;
		sleep((caddr_t)dp, PRIBIO+1);
		splx(s);
		goto loop;
	}
	splx(s);
	bp = dp->av_forw;
	notavail(bp);
	if (bp->b_flags & B_DELWRI) {
		bawrite(bp);
		goto loop;
	}
	if(bp->b_flags & (B_RAMREMAP|B_PHYS)) {
		long paddr;		/* address of real buffer */
		extern memaddr bpaddr;

#ifdef DIAGNOSTIC
		if ((bp < &buf[0]) || (bp >= &buf[nbuf]))
			panic("getnewbuf: RAMREMAP bp addr");
#endif
		paddr = ctob((long)bpaddr) + (long)(bp - buf) * MAXBSIZE;
		bp->b_un.b_addr = (caddr_t)loint(paddr);
		bp->b_xmem = hiint(paddr);
	}
	trace(TR_BRELSE);
	bp->b_flags = B_BUSY;
	return (bp);
}


/*
 * Wait for I/O completion on the buffer; return errors
 * to the user.
 */
biowait(bp)
	register struct buf *bp;
{
	register int s;

	s = splbio();
	while ((bp->b_flags&B_DONE)==0)
		sleep((caddr_t)bp, PRIBIO);
	splx(s);
	if (!u.u_error)				/* XXX */
		u.u_error = geterror(bp);
}

/*
 * Mark I/O complete on a buffer.
 * Wake up anyone waiting for it.
 */
biodone(bp)
	register struct buf *bp;
{

	if (bp->b_flags & B_DONE)
		panic("dup biodone");
	bp->b_flags |= B_DONE;
	if (bp->b_flags&B_ASYNC)
		brelse(bp);
	else {
		bp->b_flags &= ~B_WANTED;
		wakeup((caddr_t)bp);
	}
}

/*
 * Insure that no part of a specified block is in an incore buffer.
 */
blkflush(dev, blkno)
	register dev_t dev;
	daddr_t blkno;
{
	register struct buf *ep;
	struct buf *dp;
	register int s;

	dp = BUFHASH(dev, blkno);
	blkno = fsbtodb(blkno);
loop:
	for (ep = dp->b_forw; ep != dp; ep = ep->b_forw) {
		if (ep->b_blkno != blkno || ep->b_dev != dev ||
		    (ep->b_flags&B_INVAL))
			continue;
		s = splbio();
		if (ep->b_flags&B_BUSY) {
			ep->b_flags |= B_WANTED;
			sleep((caddr_t)ep, PRIBIO+1);
			splx(s);
			goto loop;
		}
		if (ep->b_flags & B_DELWRI) {
			splx(s);
			notavail(ep);
			bwrite(ep);
			goto loop;
		}
		splx(s);
	}
}

/*
 * Make sure all write-behind blocks on dev are flushed out.
 * (from umount and sync)
 */
bflush(dev)
	register dev_t dev;
{
	register struct buf *bp;
	register struct buf *flist;
	int s;

loop:
	s = splbio();
	for (flist = bfreelist; flist < &bfreelist[BQ_EMPTY]; flist++)
	for (bp = flist->av_forw; bp != flist; bp = bp->av_forw) {
		if ((bp->b_flags & B_DELWRI) == 0)
			continue;
		if (dev == bp->b_dev) {
			bp->b_flags |= B_ASYNC;
			notavail(bp);
			bwrite(bp);
			splx(s);
			goto loop;
		}
	}
	splx(s);
}

/*
 * Pick up the device's error number and pass it to the user;
 * if there is an error but the number is 0 set a generalized code.
 */
geterror(bp)
	register struct buf *bp;
{
	register int error = 0;

	if (bp->b_flags&B_ERROR)
		if ((error = bp->b_error)==0)
			return(EIO);
	return (error);
}

/*
 * Invalidate in core blocks belonging to closed or umounted filesystem
 *
 * This is not nicely done at all - the buffer ought to be removed from the
 * hash chains & have its dev/blkno fields clobbered, but unfortunately we
 * can't do that here, as it is quite possible that the block is still
 * being used for i/o. Eventually, all disc drivers should be forced to
 * have a close routine, which ought ensure that the queue is empty, then
 * properly flush the queues. Until that happy day, this suffices for
 * correctness.						... kre
 */
binval(dev)
	register dev_t dev;
{
	register struct buf *bp;
	register struct bufhd *hp;
#define dp ((struct buf *)hp)

	for (hp = bufhash; hp < &bufhash[BUFHSZ]; hp++)
		for (bp = dp->b_forw; bp != dp; bp = bp->b_forw)
			if (bp->b_dev == dev)
				bp->b_flags |= B_INVAL;
}

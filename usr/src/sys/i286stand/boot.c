/*
 * /boot: load the kernel from a file system and start it.
 *
 * The boot block (hdboot.s, or flboot.s on a diskette) loads this
 * program from the root directory of the disk the machine was booted
 * from.  It asks what to load, like this:
 *
 *	Boot from sd(0,0)
 *	:
 *	sd(0,0)unix: 64316+23002+57230+41288
 *
 * The answer is the name of a file, by default unix.  The name may be
 * preceded by the device the file is on, named as the kernel knows it:
 * the driver, then in brackets the drive and the partition, counted
 * from 0.  The kernel takes that device as its root.  If nothing is
 * typed for some seconds, the default file is loaded from the device
 * shown.  The last line shows what is being loaded and the size in
 * memory of each of its segments.  memtest, beside the kernel, tests
 * the machine's memory (memtest.s).
 *
 * Options can follow the name, as in unix -s: see options().
 *
 * Disks are read through the BIOS, and only the disk booted from is read.
 * The drive number typed is only passed on to the kernel.  When booted
 * from a diskette, the kernel is told that its root is the first hard
 * disk, unless another device is typed, such as sd(0,3).  Then the
 * partition typed is also only passed to the kernel: the named file is
 * read from the diskette's own file system.  But if the diskette has a
 * file miniroot beside the kernel, that file is loaded too, above 1M, and
 * becomes the root.  The miniroot is not loaded with a small-model
 * program, such as memtest: the kernel is medium model.  Which device the
 * kernel will make of the BIOS's drive is a guess, shown in the first
 * line.  docs/boot.md says how the guess is made and when it is wrong.
 *
 * A device with only a drive, such as sd(1), names another disk to start
 * as the BIOS would, such as another system's disk: see chain().
 *
 * The console is the display and keyboard, through the BIOS.  It is also
 * the first serial port, if there is one, set up as the kernel sets it.
 *
 * srt0.s starts this program and makes the BIOS calls.  The program is
 * one segment of code and data, at most 56K including the memory its
 * file does not hold.
 */
#include <sys/param.h>
#include <sys/fs.h>
#include <sys/inode.h>
#include <sys/dir.h>
#include <sys/disklabel.h>
#include <sys/exec.h>
#include <sys/reboot.h>
#include "../i286/boot.h"
#include "../i286at/pcdisk.h"

#define	KERNSEG	0x1000		/* where the kernel goes, as a segment */
#define	WAIT	5		/* seconds before the default is loaded */
#define	SECTOR	512
#define	TRKSECT	18		/* sectors read at once: a diskette's track */

#define	FAR(seg, off)	((char __far *)((u_long)(seg) << 16 | (u_int)(off)))

struct devname {
	char	*dn_name;
	int	dn_major;	/* block device major (../i286/conf.c) */
} devname[] = {
	"wd",	1,
	"sd",	2,
	0
};

int	drive;			/* the BIOS's number for the disk */
int	nhead, nsect;		/* its geometry, as the BIOS reports it */
daddr_t	syspart;		/* the first sector of the system's part, */
daddr_t	fsstart;		/*   and of the file system in it */
struct	disklabel label;
int	labelled;		/* a label was found, and is in label */

char	trk[TRKSECT * SECTOR];	/* sectors read from one track, */
daddr_t	trksn;			/*   the first of them, */
int	trkn;			/*   and how many */

struct	dinode ino;		/* the file being read, */
long	fpos;			/*   and the offset read up to */
char	blk[DEV_BSIZE];		/* a block of the file, */
daddr_t	blklbn;			/*   and its block number in the file */
daddr_t	ind[2][NINDIR];		/* two of its indirect blocks, */
daddr_t	indbn[2];		/*   and their file system block numbers */

struct	bootinfo bi;
int	quiet;			/* fopen does not report a missing file */

extern	char swap13[], swapend[];	/* srt0.s: INT 13h for chain(), */
extern	u_int swapold[2];		/*   the BIOS's own handler, */
extern	char swapdrv, swapxor;		/*   the drive swapped with 80h */

int	printf(char *, ...);

/*
 * The console.
 */
#define	COM1		0x3F8
#define	LCR		3
#define	MCR		4
#define	LSR		5
#define	LSR_RXRDY	0x01
#define	LSR_THRE	0x20

int	com;			/* the serial port, if there is one */

cninit()
{
	/* A port that exists reads back what was written to it. */
	outb(COM1 + LCR, 0x1B);
	if (inb(COM1 + LCR) != 0x1B)
		return;
	outb(COM1 + LCR, 0x80);
	outb(COM1, (int)(115200L / 9600));
	outb(COM1 + 1, 0);
	outb(COM1 + LCR, 3);		/* 8 bits, no parity */
	outb(COM1 + 1, 0);		/* no interrupts */
	outb(COM1 + MCR, 3);
	com = COM1;
}

putchar(c)
	int c;
{
	register int n;

	if (c == '\n')
		putchar('\r');
	biosputc(c);
	if (com) {
		for (n = 0; --n && (inb(com + LSR) & LSR_THRE) == 0; )
			;
		outb(com, c);
	}
}

/*
 * A character that has been typed, or -1.
 */
typed()
{
	register int c;

	if ((c = bioskey()) >= 0)
		return (c);
	if (com && (inb(com + LSR) & LSR_RXRDY))
		return (inb(com) & 0177);
	return (-1);
}

/*
 * Read a line.  If secs is not 0 and nothing at all is typed in that
 * many seconds, the line is empty.
 */
getline(buf, size, secs)
	char *buf;
	int size, secs;
{
	register char *cp = buf;
	register int c;
	u_int __far *clock = (u_int __far *)FAR(0x40, 0x6C);
	u_int since = *clock;

	for (;;) {
		if ((c = typed()) < 0) {
			/* The BIOS's clock ticks 18.2 times a second. */
			if (secs && *clock - since > secs * 182 / 10)
				break;
			continue;
		}
		secs = 0;
		if (c == '\r' || c == '\n')
			break;
		if (c == '\b' || c == 0177) {
			if (cp > buf) {
				cp--;
				printf("\b \b");
			}
		} else if (c >= ' ' && cp < buf + size - 1) {
			*cp++ = c;
			putchar(c);
		}
	}
	putchar('\n');
	*cp = 0;
}

static
printn(n, base)
	u_long n;
	int base;
{
	char buf[12];
	register char *cp = buf;

	do {
		*cp++ = "0123456789abcdef"[n % base];
		n /= base;
	} while (n);
	while (cp > buf)
		putchar(*--cp);
}

/*
 * %d %u %x, each with l for a long, %s and %c.
 */
printf(char *fmt, ...)
{
	register int *ap = (int *)(&fmt + 1);
	register char *s;
	int c, islong;
	long n;

	while (c = *fmt++) {
		if (c != '%') {
			putchar(c);
			continue;
		}
		if (islong = *fmt == 'l')
			fmt++;
		switch (c = *fmt++) {
		case 'd': case 'u': case 'x':
			if (islong) {
				n = *(long *)ap;
				ap += 2;
			} else if (c == 'd')
				n = *ap++;
			else
				n = (u_int)*ap++;
			if (c == 'd' && n < 0) {
				putchar('-');
				n = -n;
			}
			printn((u_long)n, c == 'x' ? 16 : 10);
			break;
		case 's':
			for (s = (char *)*ap++; *s; s++)
				putchar(*s);
			break;
		case 'c':
			putchar(*ap++);
			break;
		default:
			putchar(c);
		}
	}
}

/*
 * The disk.  Read count sectors that are in one track.  Returns 0, the
 * BIOS's error code, or -1 for a sector the BIOS cannot reach.
 */
rdtry(sn, count, buf)
	daddr_t sn;
	int count;
	char *buf;
{
	daddr_t track = sn / nsect;
	int sect = sn % nsect;
	int tries, error;

	if (track / nhead > 1023)
		return (-1);
	for (tries = 3; tries; tries--) {
		error = biosread(drive, (int)(track / nhead),
		    (int)(track % nhead), sect + 1, count, buf);
		if (error == 0)
			return (0);
		biosreset(drive);
	}
	return (error);
}

/*
 * The same, and say what went wrong.
 */
rdsect(sn, count, buf)
	daddr_t sn;
	int count;
	char *buf;
{
	int error;

	if ((error = rdtry(sn, count, buf)) == 0)
		return (0);
	if (error < 0)
		printf("sector %ld: beyond what the BIOS can read\n",
		    sn);
	else
		printf("sector %ld: BIOS error %x\n", sn, error);
	return (-1);
}

/*
 * Find a sector, reading it together with the sectors that follow it in
 * its track if it is not already in trk.  A diskette turns once for each
 * call of the BIOS, so a track is read in one call, not a block at a
 * time.  If the track cannot be read, the sector is read by itself.
 * Returns where the sector is, or 0.
 */
char *
sector(sn)
	daddr_t sn;
{
	int n;

	if (sn < trksn || sn >= trksn + trkn) {
		trkn = 0;
		n = nsect - (int)(sn % nsect);
		if (n > TRKSECT)
			n = TRKSECT;
		if (rdtry(sn, n, trk) != 0) {
			n = 1;
			if (rdsect(sn, n, trk) < 0)
				return (0);
		}
		trksn = sn;
		trkn = n;
	}
	return (trk + (int)(sn - trksn) * SECTOR);
}

/*
 * Find a diskette's geometry.  The BIOS knows the drive's capacity but
 * not this diskette's.  The number of sectors per track is taken as the
 * highest of 18, 15 and 9 that can be read on the first track.
 */
flgeom()
{
	static int sizes[] = { 18, 15, 9, 0 };
	register int *sp, tries;

	nhead = 2;
	for (sp = sizes; *sp; sp++)
		for (tries = 3; tries; tries--) {
			if (biosread(drive, 0, 0, *sp, 1, blk) == 0) {
				nsect = *sp;
				return (0);
			}
			biosreset(drive);
		}
	return (-1);
}

/*
 * Read a block of the file system.  The block's sectors may be in two
 * tracks.
 */
rdblk(bn, buf)
	daddr_t bn;
	char *buf;
{
	daddr_t sn = fsstart + bn * (DEV_BSIZE / SECTOR);
	register char *cp;
	register int i;

	for (i = 0; i < DEV_BSIZE / SECTOR; i++) {
		if ((cp = sector(sn + i)) == 0)
			return (-1);
		fcopy((char __far *)(buf + i * SECTOR), cp, SECTOR);
	}
	return (0);
}

/*
 * Find the system's part of the disk, the same way the kernel does
 * (../i286at/pcdisk.c).  The system's part is the first entry in the
 * partition table of the disk's first sector that has the system's type
 * number.  With no such entry, the whole disk is the system's.  Then read
 * the label, which is the second sector of the system's part.
 */
finddisk()
{
	register struct pcpart *pp;
	register struct disklabel *lp;

	syspart = 0;
	labelled = 0;
	if (rdsect((daddr_t)0, 1, blk) < 0)
		return (-1);
	if ((u_char)blk[510] == 0x55 && (u_char)blk[511] == 0xAA) {
		pp = (struct pcpart *)(blk + PCP_TABLE);
		for (; pp < (struct pcpart *)(blk + PCP_TABLE) + PCP_NPART;
		    pp++)
			if (pp->pp_type == PCP_2BSD) {
				syspart = pp->pp_start;
				break;
			}
	}
	if (rdsect(syspart + LABELSECTOR, 1, blk) < 0)
		return (-1);
	lp = (struct disklabel *)(blk + LABELOFFSET);
	if (lp->d_magic == DISKMAGIC && lp->d_magic2 == DISKMAGIC &&
	    lp->d_npartitions <= MAXPARTITIONS) {
		label = *lp;
		labelled = 1;
	}
	return (0);
}

/*
 * Files.  Make inode n the file being read.
 */
iopen(n)
	ino_t n;
{
	blklbn = -1;
	indbn[0] = indbn[1] = 0;
	fpos = 0;
	if (rdblk((daddr_t)itod(n), blk) < 0)
		return (-1);
	ino = ((struct dinode *)blk)[itoo(n)];
	return (0);
}

/*
 * Get one of the file's indirect blocks, kept in ind[which].
 */
daddr_t *
indirect(which, bn)
	int which;
	daddr_t bn;
{
	if (bn == 0)
		return (0);
	if (indbn[which] != bn) {
		indbn[which] = 0;
		if (rdblk(bn, (char *)ind[which]) < 0)
			return (0);
		indbn[which] = bn;
	}
	return (ind[which]);
}

/*
 * Map block lbn of the file to its block in the file system.  Returns 0
 * for a hole, or -1 if the block cannot be found.
 */
daddr_t
bmap(lbn)
	daddr_t lbn;
{
	register daddr_t *ip;
	daddr_t bn;

	if (lbn < NDADDR)
		return (ino.di_addr[lbn]);
	lbn -= NDADDR;
	bn = ino.di_addr[NDADDR];
	if (lbn >= NINDIR) {
		/* Through two indirect blocks.  No file here needs three. */
		lbn -= NINDIR;
		if (lbn >= (long)NINDIR * NINDIR) {
			printf("file too big\n");
			return (-1);
		}
		if (ino.di_addr[NDADDR + 1] == 0)
			return (0);
		if ((ip = indirect(0, ino.di_addr[NDADDR + 1])) == 0)
			return (-1);
		bn = ip[lbn / NINDIR];
		lbn %= NINDIR;
	}
	if (bn == 0)
		return (0);
	if ((ip = indirect(1, bn)) == 0)
		return (-1);
	return (ip[lbn]);
}

/*
 * Read block lbn of the file into blk, unless it is there already.
 */
getblk(lbn)
	daddr_t lbn;
{
	daddr_t bn;

	if (lbn == blklbn)
		return (0);
	blklbn = -1;
	if ((bn = bmap(lbn)) < 0)
		return (-1);
	if (bn == 0)
		fclear((char __far *)blk, DEV_BSIZE);
	else if (rdblk(bn, blk) < 0)
		return (-1);
	blklbn = lbn;
	return (0);
}

/*
 * Read the next count bytes of the file to anywhere in memory.
 */
fread(to, count)
	char __far *to;
	u_int count;
{
	register u_int off, n;

	while (count) {
		if (getblk(fpos / DEV_BSIZE) < 0)
			return (-1);
		off = fpos % DEV_BSIZE;
		n = DEV_BSIZE - off;
		if (n > count)
			n = count;
		fcopy(to, blk + off, n);
		to += n;
		count -= n;
		fpos += n;
	}
	return (0);
}

/*
 * Look up a name in the directory being read.  Returns its inode
 * number, or 0.  An entry never crosses from one block to the next.  In
 * a block that was never filled, the entries end with one of length 0.
 */
ino_t
dlook(name, len)
	char *name;
	int len;
{
	register struct direct *dp;
	register int i;
	daddr_t lbn;

	for (lbn = 0; lbn * DEV_BSIZE < ino.di_size; lbn++) {
		if (getblk(lbn) < 0)
			return (0);
		for (dp = (struct direct *)blk; (char *)dp < blk + DEV_BSIZE;
		    dp = (struct direct *)((char *)dp + dp->d_reclen)) {
			if (dp->d_reclen == 0)
				break;
			if (dp->d_ino == 0 || dp->d_namlen != len)
				continue;
			for (i = 0; i < len && dp->d_name[i] == name[i]; i++)
				;
			if (i == len)
				return (dp->d_ino);
		}
	}
	return (0);
}

/*
 * Make the file of that name the one being read.
 */
fopen(path)
	register char *path;
{
	register char *cp;
	ino_t n = ROOTINO;

	for (;;) {
		if (iopen(n) < 0)
			return (-1);
		while (*path == '/')
			path++;
		if (*path == 0)
			break;
		for (cp = path; *cp && *cp != '/'; cp++)
			;
		if ((ino.di_mode & IFMT) != IFDIR ||
		    (n = dlook(path, cp - path)) == 0) {
			if (!quiet)
				printf("no such file\n");
			return (-1);
		}
		path = cp;
	}
	if ((ino.di_mode & IFMT) != IFREG) {
		printf("not a file\n");
		return (-1);
	}
	return (0);
}

/*
 * A diskette may hold a root file system for the kernel to keep in
 * memory: the file miniroot (made by buildmini).  Copy it above 1M,
 * where the kernel has its RAM disk, a block at a time through the
 * BIOS.  The kernel is in memory by now, so blk and trk are the only
 * buffers used.
 */
miniroot()
{
	long size, lbn;

	quiet = 1;
	lbn = fopen("miniroot");
	quiet = 0;
	if (lbn < 0)
		return;
	size = (ino.di_size + DEV_BSIZE - 1) / DEV_BSIZE;
	printf(", miniroot %ldK", size);
	if (size > biosext()) {
		printf(": not enough memory above 1M");
		return;
	}
	for (lbn = 0; lbn < size; lbn++)
		if (getblk(lbn) < 0 || extmove(blk, (u_int)(lbn << 10),
		    0x10 + (u_int)(lbn >> 6)) < 0) {
			printf(": not loaded");
			return;
		}
	bi.bi_rdsize = size * (DEV_BSIZE / SECTOR);
}

/*
 * Load the file being read as the kernel, and start it.  The segments are
 * loaded in turn from KERNSEG up.  Each segment starts at a multiple of
 * 512 bytes, the unit the kernel counts memory in.  The size of each
 * segment is printed once it is loaded.  Returns only if the kernel
 * cannot be loaded.
 */
load(root)
	dev_t root;
{
	struct exec x;
	struct exseg xs[BOOTNSEG];
	register struct exseg *xp;
	register struct bootseg *bs;
	u_int para = KERNSEG, top = biosmem() * 64;
	long done;
	u_int n;

	if (fread((char __far *)&x, sizeof x) < 0)
		return;
	if (ino.di_size < sizeof x || x.a_magic != A_MAGIC || x.a_nseg == 0 ||
	    x.a_nseg > BOOTNSEG || x.a_eseg == 0 || x.a_eseg > x.a_nseg ||
	    x.a_dseg == 0 || x.a_dseg > x.a_nseg) {
		printf("not a kernel\n");
		return;
	}
	if (fread((char __far *)xs, x.a_nseg * sizeof xs[0]) < 0)
		return;
	bs = bi.bi_seg;
	for (xp = xs; xp < xs + x.a_nseg; xp++, bs++) {
		if (xp->xs_memsz == 0 || xp->xs_memsz > 0x10000 ||
		    xp->xs_filesz > xp->xs_memsz) {
			printf("not a kernel\n");
			return;
		}
		if (para + (xp->xs_memsz + 15) / 16 > top) {
			printf("\ntoo big for the %dK of memory below 640K\n",
			    top / 64);
			return;
		}
		for (done = 0; done < xp->xs_filesz; done += n) {
			n = 0x4000;
			if (xp->xs_filesz - done < n)
				n = xp->xs_filesz - done;
			if (fread(FAR(para, done), n) < 0)
				return;
		}
		fpos += xp->xs_filesz & 1;
		for (; done < xp->xs_memsz; done += n) {
			n = 0x4000;
			if (xp->xs_memsz - done < n)
				n = xp->xs_memsz - done;
			fclear(FAR(para, done), n);
		}
		bs->bs_para = para;
		bs->bs_nsect = (xp->xs_filesz + SECTOR - 1) / SECTOR;
		bs->bs_limit = xp->xs_memsz - 1;
		bs->bs_type = xp->xs_type;
		printf("%s%ld", xp == xs ? "" : "+", xp->xs_memsz);
		para += (xp->xs_memsz + SECTOR - 1) / SECTOR * (SECTOR / 16);
	}
	bi.bi_magic = BOOTMAGIC;
	bi.bi_nseg = x.a_nseg;
	bi.bi_eseg = x.a_eseg;
	bi.bi_eoff = x.a_entry;
	bi.bi_dseg = x.a_dseg;
	bi.bi_drive = drive;
	bi.bi_rdsect = bi.bi_rdsize = 0;
	bi.bi_root = root;
	bi.bi_howtochk = ~bi.bi_howto;
	if ((drive & 0x80) == 0 && x.a_model != A_SMALL)
		miniroot();
	printf("\n");
	startkernel(&bi, bi.bi_seg[x.a_eseg - 1].bs_para, x.a_entry,
	    bi.bi_seg[x.a_dseg - 1].bs_para);
}

/*
 * Start another disk as the BIOS would: put its first sector at 0:7C00
 * and enter it with DL 80h, the first hard disk.  PC systems expect to
 * be started from that disk.  So for any other disk, the BIOS numbers
 * of the two disks are swapped from then on, by swap13 (srt0.s).
 * swap13 is copied to the last 1K of memory below 640K, and that 1K is
 * taken off the memory size the BIOS reports.  The drive typed is the
 * BIOS's number less 80h, whatever the device name.  Only the disk's
 * first sector is read.
 */
chain(dn, unit)
	struct devname *dn;
	int unit;
{
	register int to = 0x80 + unit;
	u_int __far *mem = (u_int __far *)FAR(0x40, 0x13);
	u_int __far *vec = (u_int __far *)FAR(0, 0x13 * 4);
	u_int seg;
	int heads, sects, tries, error;

	if (unit > 0x7F || biosgeom(to, &heads, &sects) < 0) {
		printf("drive %d: not found by the BIOS\n", unit);
		return;
	}
	for (tries = 3; tries; tries--) {
		if ((error = biosread(to, 0, 0, 1, 1, blk)) == 0)
			break;
		biosreset(to);
	}
	if (error) {
		printf("drive %d: BIOS error %x\n", unit, error);
		return;
	}
	if ((blk[510] & 0xFF) != 0x55 || (blk[511] & 0xFF) != 0xAA) {
		printf("drive %d: not bootable\n", unit);
		return;
	}
	printf("%s(%d) is drive %x", dn->dn_name, unit, to);
	if (to != 0x80) {
		printf(", swapped with 80");
		swapold[0] = vec[0];
		swapold[1] = vec[1];
		swapdrv = to;
		swapxor = to ^ 0x80;
		*mem -= 1;
		seg = *mem * 64 - ((u_int)swap13 >> 4);
		fcopy(FAR(seg, swap13), swap13, swapend - swap13);
		vec[0] = (u_int)swap13;
		vec[1] = seg;
	}
	printf("\n");
	fcopy(FAR(0, 0x7C00), blk, SECTOR);
	startboot();
}

/*
 * Read a number in what was typed.  It must be followed by the
 * character end.  Returns the place after end, or 0.
 */
char *
number(cp, np, end)
	register char *cp;
	int *np, end;
{
	register int n = 0;

	if (*cp < '0' || *cp > '9')
		return (0);
	while (*cp >= '0' && *cp <= '9')
		n = n * 10 + *cp++ - '0';
	*np = n;
	return (*cp == end ? cp + 1 : 0);
}

/*
 * Read the options after the name of the file.  They are typed as for
 * upstream's /boot.  Returns the flags for the kernel, or -1 if cp has
 * anything that is not an option.
 */
options(cp)
	register char *cp;
{
	register int howto = 0;

	while (*cp) {
		if (*cp == ' ') {
			cp++;
			continue;
		}
		if (*cp != '-')
			return (-1);
		while (*++cp && *cp != ' ')
			switch (*cp) {
			case 'h':		/* the console on COM1 */
				howto |= RB_SERIAL;
				break;
			case 's':		/* single-user mode */
				howto |= RB_SINGLE;
				break;
			default:
				return (-1);
			}
	}
	return (howto);
}

main(bootdrive)
	int bootdrive;
{
	char line[64];
	register char *cp, *name;
	register struct devname *dn, *dflt;
	struct partition *pp;
	int unit, part, fspart, secs, howto;

	drive = bootdrive;
	cninit();
	printf("\n");
	if ((drive & 0x80 ? biosgeom(drive, &nhead, &nsect) : flgeom()) < 0 ||
	    finddisk() < 0) {
		printf("boot: cannot read drive %x\n", drive);
		for (;;)
			;
	}
	/*
	 * The name the kernel will give this disk.  The label says whether
	 * it is a SCSI disk.  The drive number is the BIOS's, counted
	 * from 0.
	 */
	dflt = &devname[0];
	if (labelled && label.d_type == DTYPE_SCSI)
		dflt = &devname[1];
	for (secs = WAIT;; secs = 0) {
		dn = dflt;
		unit = drive & 0x7F;
		part = 0;
		printf("Boot from %s(%d,%d)\n: ", dn->dn_name, unit, part);
		getline(line, sizeof line, secs);
		for (name = line; *name == ' '; name++)
			;
		for (cp = name; *cp && *cp != '('; cp++)
			;
		if (*cp) {
			*cp++ = 0;
			for (dn = devname; dn->dn_name; dn++)
				if (strcmp(dn->dn_name, name) == 0)
					break;
			if (dn->dn_name && (name = number(cp, &unit, ')')) &&
			    *name == 0) {
				chain(dn, unit);
				continue;
			}
			if (dn->dn_name == 0 ||
			    (cp = number(cp, &unit, ',')) == 0 ||
			    (cp = number(cp, &part, ')')) == 0 ||
			    unit > 31 || part >= MAXPARTITIONS) {
				printf("type a name such as wd(0,0)unix, or wd(1) to start the second disk\n");
				continue;
			}
			name = cp;
		}
		/* the name ends at a space, or is left out before options */
		cp = name;
		if (*cp != '-')
			while (*cp && *cp != ' ')
				cp++;
		if ((howto = options(cp)) < 0) {
			printf("usage: wd(0,0)unix [ -hs ]\n");
			continue;
		}
		bi.bi_howto = howto;
		if (cp == name)
			name = "unix";
		else
			*cp = 0;
		/*
		 * Booted from a hard disk, the named file is read from the
		 * partition typed.  Booted from a diskette, the root is on
		 * another disk: the partition typed is only passed to the
		 * kernel, and the named file is read from the diskette's
		 * own file system, partition 0.
		 */
		fspart = drive & 0x80 ? part : 0;
		fsstart = syspart;
		if (labelled) {
			pp = &label.d_partitions[fspart];
			if (fspart >= label.d_npartitions || pp->p_size == 0) {
				printf("no such partition\n");
				continue;
			}
			fsstart += pp->p_offset;
		} else if (fspart) {
			printf("no disk label: use partition 0\n");
			continue;
		}
		printf("%s(%d,%d)%s: ", dn->dn_name, unit, part, name);
		if (fopen(name) == 0)
			load(makedev(dn->dn_major, unit << 3 | part));
	}
}

strcmp(a, b)
	register char *a, *b;
{
	while (*a == *b++)
		if (*a++ == 0)
			return (0);
	return (1);
}

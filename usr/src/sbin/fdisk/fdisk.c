/*
 * fdisk: change the partition table in the first sector of a PC's hard
 * disk.
 *
 * The commands, the prompts and the table it prints are those of
 * Linux's fdisk, as in util-linux 2.10 (fdisk/fdisk.c).  The code is
 * not Linux's.  It differs from that fdisk in these ways:
 *
 * The table's first column is the entry's number.  Linux prints a
 * device name there, and here only the 2.11BSD partition has a device.
 *
 * `n' makes a 2.11BSD partition, type b9.  It makes no extended
 * partition, and fdisk does not look inside one: an extended partition
 * is one entry of the table, which can be flagged or deleted.
 *
 * A first sector with no partitions gets the program of /mdec/mbr when
 * a table that has partitions is written, as FreeBSD's fdisk gives such
 * a sector the program of /boot/mbr.  A sector with no 55 AA signature has no
 * partitions.  Nor has the first sector of a disk that is all
 * 2.11BSD's: its program is the system's boot block, which does not
 * start the partition flagged bootable.
 *
 * A disk that is all 2.11BSD's has the system's label in its second
 * sector and no partitions in its table.  fdisk says so below the empty
 * table, and install prints that too.  FreeBSD's fdisk shows such a
 * disk as FreeBSD's because FreeBSD's boot block has a table with an
 * entry for it (sys/boot/i386/boot2/boot1.s in 4.11).  The label is
 * read here instead, because the disks that are in use have no such
 * entry.  Before a table that has partitions replaces the boot block of
 * such a disk, fdisk asks, as FreeBSD's fdisk does before it writes any
 * table.
 *
 * The kernel reads the table when a partition of the disk is next
 * opened with none of them open, so no ioctl makes it read the table
 * again.  One asks whether the kernel still uses another table, as it
 * does while a partition is in use.  Linux's fdisk says to reboot when
 * its BLKRRPART fails for a disk in use, and so does this one, with -l
 * too.  It then exits with status 2, so that install and partition can
 * stop.
 *
 * The cylinders are the drive's size over the heads and sectors, also
 * after the heads or sectors are changed, as in util-linux 2.12.  No
 * partition is made past the end of the drive, whatever the number of
 * cylinders is set to (NetBSD's fdisk: "Partition exceeds size of
 * disk").  The kernel ignores a 2.11BSD partition that runs past the
 * end, and takes the whole disk.
 *
 * The disk is the device for the whole drive, /dev/rwd0 or /dev/rsd0
 * (sys/i286at/pcdisk.h).  Its label gives the drive's size and the
 * geometry the BIOS has for the drive.
 *
 * fdisk writes with write(2), not stdio, to be small enough for the
 * install diskette.
 */
#include <sys/param.h>
#include <sys/errno.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/disklabel.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>

extern	int errno;

#define	MBR		"/mdec/mbr"
#define	CODESIZE	446		/* bytes before the table */
#define	WHOLE		0100		/* minor: the whole drive */
#define	RRPART		_IO('d', 120)	/* PCDIOCRRPART in pcdisk.h */
#define	BSD211		0xb9		/* 2.11BSD's type */
#define	NONE		0x7fffffffL
#define	ALLOURS		"2.11BSD uses the entire disk.\n"

#define	PT(i)		(sec + CODESIZE + 16 * (i))
#define	P_BOOT		0
#define	P_BEG		1		/* head, sector, cylinder */
#define	P_TYPE		4
#define	P_END		5
#define	P_START		8
#define	P_SIZE		12

#define	isdig(c)	((c) >= '0' && (c) <= '9')
#define	isext(t)	((t) == 5 || (t) == 0xf || (t) == 0x85)
#define	cround(n)	(cylunits ? (n) / ups + 1 : (n))

static struct type {
	int	t_type;
	char	*t_name;
} types[] = {
	{ 0x00, "Empty" },
	{ 0x01, "FAT12" },
	{ 0x02, "XENIX root" },
	{ 0x03, "XENIX usr" },
	{ 0x04, "FAT16 <32M" },
	{ 0x05, "Extended" },
	{ 0x06, "FAT16" },
	{ 0x07, "HPFS/NTFS" },
	{ 0x0a, "OS/2 Boot Manager" },
	{ 0x0b, "Win95 FAT32" },
	{ 0x0c, "Win95 FAT32 (LBA)" },
	{ 0x0e, "Win95 FAT16 (LBA)" },
	{ 0x0f, "Win95 Ext'd (LBA)" },
	{ 0x12, "Compaq diagnostics" },
	{ 0x40, "Venix 80286" },
	{ 0x50, "OnTrack DM" },
	{ 0x51, "OnTrack DM6 Aux1" },
	{ 0x52, "CP/M" },
	{ 0x53, "OnTrack DM6 Aux3" },
	{ 0x54, "OnTrackDM6" },
	{ 0x55, "EZ-Drive" },
	{ 0x63, "GNU HURD or SysV" },
	{ 0x64, "Novell Netware 286" },
	{ 0x75, "PC/IX" },
	{ 0x80, "Old Minix" },
	{ 0x81, "Minix / old Linux" },
	{ 0x82, "Linux swap" },
	{ 0x83, "Linux" },
	{ 0xa5, "BSD/386" },
	{ 0xa6, "OpenBSD" },
	{ 0xa9, "NetBSD" },
	{ 0xb7, "BSDI fs" },
	{ 0xb8, "BSDI swap" },
	{ BSD211, "2.11BSD" },
	{ 0xdb, "CP/M / CTOS / ..." },
	{ 0xff, "BBT" },
};
#define	NTYPES	(sizeof types / sizeof types[0])

static char	*disk;			/* its name, as given */
static char	path[80];
static int	fd;
static unsigned char sec[512];		/* the first sector */
static int	newcode;		/* it gets MBR's program */
static int	entire;			/* the disk is all 2.11BSD's */
static int	changed;
static int	ofd = 1;		/* where say and num write */
static int	cylunits = 1;		/* count in cylinders, not sectors */
static long	heads, sectors, cylinders;
static long	total;			/* sectors on the drive, if known */
static long	ups = 1;		/* sectors in a unit */
static char	line[80], *lp;

static void
say(char *s)
{
	write(ofd, s, strlen(s));
}

/* Print a number in the base, at least w wide: to the left if w < 0 */
static void
num(long n, int w, int base)
{
	char b[12];
	register char *p = b + sizeof b;
	register int len;

	*--p = 0;
	do
		*--p = "0123456789abcdef"[(int)(n % base)];
	while ((n /= base) != 0);
	len = b + sizeof b - 1 - p;
	if (w < 0)
		say(p);
	for (; len < (w < 0 ? -w : w); len++)
		say(" ");
	if (w >= 0)
		say(p);
}

/* say, with each %d in s replaced by the next of the two numbers */
static void
sayn(char *s, long a, long b)
{
	register char *p;

	for (;;) {
		for (p = s; *p && (p[0] != '%' || p[1] != 'd'); p++)
			;
		write(ofd, s, p - s);
		if (!*p)
			break;
		num(a, 0, 10);
		a = b;
		s = p + 2;
	}
}

static void
fatal(char *what)
{
	ofd = 2;
	say(what);
	say(" ");
	say(path);
	say("\n");
	exit(1);
}

static long
get4(unsigned char *p)
{
	return ((long)p[3] << 24 | (long)p[2] << 16 | (long)p[1] << 8 | p[0]);
}

static void
put4(unsigned char *p, long v)
{
	register int i;

	for (i = 0; i < 4; i++, v >>= 8)
		p[i] = v;
}

static char *
typename(int t)
{
	register struct type *tp;

	for (tp = types; tp < &types[NTYPES]; tp++)
		if (tp->t_type == t)
			return (tp->t_name);
	return ("Unknown");
}

static void
list_types(void)
{
	register int r, c, i, len;
	int rows = (NTYPES + 3) / 4;

	for (r = 0; r < rows; r++) {
		say("\n");
		for (c = 0; c < 4 && (i = r + c * rows) < NTYPES; c++) {
			if (c)
				say(" ");
			num((long)types[i].t_type, 2, 16);
			say("  ");
			write(ofd, types[i].t_name,
			    (len = strlen(types[i].t_name)) > 15 ? 15 : len);
			for (; len < 15; len++)
				say(" ");
		}
	}
	say("\n");
}

static void
menu(void)
{
	say("Command action\n\
   a   toggle a bootable flag\n\
   d   delete a partition\n\
   l   list known partition types\n\
   m   print this menu\n\
   n   add a new partition\n\
   o   create a new empty DOS partition table\n\
   p   print the partition table\n\
   q   quit without saving changes\n\
   t   change a partition's system id\n\
   u   change display/entry units\n\
   v   verify the partition table\n\
   w   write table to disk and exit\n\
   x   extra functionality (experts only)\n");
}

static void
xmenu(void)
{
	say("Command action\n\
   c   change number of cylinders\n\
   h   change number of heads\n\
   m   print this menu\n\
   p   print the partition table\n\
   q   quit without saving changes\n\
   r   return to main menu\n\
   s   change number of sectors/track\n\
   v   verify the partition table\n\
   w   write table to disk and exit\n");
}

/*
 * Ask, and read a line.  Returns its first character that is not a
 * blank, which is a newline if there is no other.  The line is read a
 * character at a time, so that what follows it is left for the program
 * that reads the same input next, as install does.
 */
static int
ask(char *mesg)
{
	register char *p = line;
	char c;

	say(mesg);
	do {
		if (read(0, &c, 1) != 1)
			exit(1);
		if (p < &line[sizeof line - 1])
			*p++ = c;
	} while (c != '\n');
	*p = 0;
	for (lp = line; *lp == ' ' || *lp == '\t'; lp++)
		;
	return (*lp);
}

static int
read_char(char *mesg)
{
	register int c;

	while ((c = ask(mesg)) == '\n')
		;
	return (c >= 'A' && c <= 'Z' ? c + 'a' - 'A' : c);
}

/*
 * Ask for a number from low to high.  dflt is used if only Enter is
 * pressed, unless it is out of that range.  +N or -N is N more or less
 * than base, and with K or M after it N is that many kilobytes or
 * megabytes.
 */
static long
read_int(long low, long dflt, long high, long base, char *mesg)
{
	long i;
	int dfltok = dflt >= low && dflt <= high;
	int usedflt, c;

	for (;;) {
		usedflt = dfltok;
		do {
			say(mesg);
			sayn(" (%d-%d", low, high);
			if (dfltok)
				sayn(", default %d", dflt, 0L);
			c = ask("): ");
		} while (c != '\n' && !isdig(c) && c != '-' && c != '+');
		if (c == '+' || c == '-') {
			i = atol(lp + 1);
			if (c == '-')
				i = -i;
			for (lp++; isdig(*lp); lp++)
				usedflt = 0;
			switch (*lp) {
			case 'c':
			case 'C':
				if (!cylunits)
					i *= heads * sectors;
				break;
			case 'k':
			case 'K':
				i = i * 2 / ups;
				break;
			case 'm':
			case 'M':
				i = i * 2048 / ups;
				break;
			}
			i += base;
		} else {
			i = atol(lp);
			if (isdig(c))
				usedflt = 0;
		}
		if (usedflt)
			sayn("Using default value %d\n", i = dflt, 0L);
		if (i >= low && i <= high)
			return (i);
		say("Value out of range.\n");
	}
}

static int
get_partition(int warn)
{
	int i = (int)read_int(1L, 0L, 4L, 0L, "Partition number") - 1;

	if (warn && !PT(i)[P_TYPE]) {
		ofd = 2;
		sayn("Warning: partition %d has empty type\n", i + 1L, 0L);
		ofd = 1;
	}
	return (i);
}

static void
update_units(void)
{
	ups = cylunits && heads * sectors ? heads * sectors : 1;
}

/* Is the geometry unknown?  Say so if it is */
static int
warn_geometry(void)
{
	if (heads && sectors && cylinders)
		return (0);
	ofd = 2;
	say("You must set heads sectors and cylinders.\n\
You can do this from the extra functions menu.\n");
	ofd = 1;
	return (1);
}

/* Store sector n as a head, sector and cylinder at p */
static void
set_hsc(unsigned char *p, long n)
{
	if (n / (heads * sectors) > 1023)
		n = heads * sectors * 1024 - 1;
	p[1] = n % sectors + 1;
	n /= sectors;
	p[0] = n % heads;
	n /= heads;
	p[2] = n;
	p[1] |= n >> 2 & 0xc0;
}

static void
chs(char *what, long c, long h, long s)
{
	say(what);
	sayn("(%d, %d, ", c, h);
	sayn("%d)", s, 0L);
}

/*
 * Compare where the entry says its partition begins and ends, as a
 * head, sector and cylinder, with what its sector numbers say.  A
 * difference means that another geometry was used to make the table.
 * So does a partition that does not end with a cylinder.
 */
static void
check_consistency(int i)
{
	register unsigned char *p = PT(i);
	unsigned char l[3];
	long n = get4(p + P_START);
	int end;

	if (!heads || !sectors)
		return;
	for (end = 0; cylinders <= 1024 && end < 2; end++) {
		set_hsc(l, n);
		if (bcmp(l, p + (end ? P_END : P_BEG), 3)) {
			sayn(end ? "Partition %d has different physical/logical endings:\n" :
			    "Partition %d has different physical/logical beginnings (non-Linux?):\n",
			    i + 1L, 0L);
			p += end ? P_END : P_BEG;
			chs("     phys=", p[2] | (p[1] & 0xc0L) << 2, (long)p[0],
			    p[1] & 0x3fL);
			chs(" logical=", l[2] | (l[1] & 0xc0L) << 2, (long)l[0],
			    l[1] & 0x3fL);
			say("\n");
			p = PT(i);
		}
		n += get4(p + P_SIZE) - 1;
	}
	p += P_END;
	if (p[0] != heads - 1 || (p[1] & 0x3f) != sectors) {
		sayn("Partition %d does not end on cylinder boundary:\n",
		    i + 1L, 0L);
		n = p[2] | (p[1] & 0xc0L) << 2;
		chs("     phys=", n, (long)p[0], p[1] & 0x3fL);
		chs(" should be ", n, heads - 1L, (long)sectors);
		say("\n");
	}
}

static void
list_geometry(void)
{
	say("\nDisk ");
	say(disk);
	sayn(": %d heads, %d sectors, ", heads, sectors);
	sayn("%d cylinders\n", cylinders, 0L);
}

/* Whether the table has no partitions */
static int
empty(void)
{
	register int i;

	for (i = 0; i < 4; i++)
		if (PT(i)[P_TYPE])
			return (0);
	return (1);
}

/*
 * Whether the disk's second sector has a 2.11BSD label that the kernel
 * would use (readdisklabel in sys/sys/ufs_disksubr.c).
 */
static int
labelled(void)
{
	static u_short buf[256];
	register struct disklabel *lp = (struct disklabel *)buf;
	register u_short *p, sum = 0;

	if (read(fd, buf, sizeof buf) != sizeof buf ||
	    lp->d_magic != DISKMAGIC || lp->d_magic2 != DISKMAGIC ||
	    lp->d_npartitions > MAXPARTITIONS)
		return (0);
	for (p = buf; p < (u_short *)&lp->d_partitions[lp->d_npartitions]; p++)
		sum ^= *p;
	return (sum == 0);
}

static void
list_table(void)
{
	register unsigned char *p;
	register int i;
	long start, size;

	list_geometry();
	say("Units = ");
	say(cylunits ? "cylinders" : "sectors");
	sayn(" of %d * 512 bytes\n\n", ups, 0L);
	say(" Nr Boot    Start       End    Blocks   Id  System\n");
	for (i = 0; i < 4; i++) {
		p = PT(i);
		if (!p[P_TYPE])
			continue;
		start = get4(p + P_START);
		size = get4(p + P_SIZE);
		num(i + 1L, 3, 10);
		say(!p[P_BOOT] ? "     " : p[P_BOOT] == 0x80 ? "   * " :
		    "   ? ");
		num(cround(start), 9, 10);
		say(" ");
		num(cround(start + size - (size ? 1 : 0)), 9, 10);
		say(" ");
		num(size / 2, 9, 10);
		say(size & 1 ? "+  " : "   ");
		num((long)p[P_TYPE], 2, 16);
		say("  ");
		say(typename(p[P_TYPE]));
		say("\n");
		check_consistency(i);
	}
	if (entire && empty())
		say(ALLOURS);
}

/* The expert's table: each entry as it is stored */
static void
x_list_table(void)
{
	register unsigned char *p;
	register int i;

	list_geometry();
	say("\nNr AF  Hd Sec  Cyl  Hd Sec  Cyl    Start     Size ID\n");
	for (i = 0; i < 4; i++) {
		p = PT(i);
		num(i + 1L, 2, 10);
		say(p[P_BOOT] < 16 ? " 0" : " ");
		num((long)p[P_BOOT], 1, 16);
		num((long)p[P_BEG], 4, 10);
		num(p[P_BEG + 1] & 0x3fL, 4, 10);
		num(p[P_BEG + 2] | (p[P_BEG + 1] & 0xc0L) << 2, 5, 10);
		num((long)p[P_END], 4, 10);
		num(p[P_END + 1] & 0x3fL, 4, 10);
		num(p[P_END + 2] | (p[P_END + 1] & 0xc0L) << 2, 5, 10);
		num(get4(p + P_START), 9, 10);
		num(get4(p + P_SIZE), 9, 10);
		say(p[P_TYPE] < 16 ? " 0" : " ");
		num((long)p[P_TYPE], 1, 16);
		say("\n");
		if (p[P_TYPE])
			check_consistency(i);
	}
}

/* The first and last sector of each partition */
static void
fill_bounds(long *first, long *last)
{
	register int i;

	for (i = 0; i < 4; i++)
		if (!PT(i)[P_TYPE]) {
			first[i] = NONE;
			last[i] = 0;
		} else {
			first[i] = get4(PT(i) + P_START);
			last[i] = first[i] + get4(PT(i) + P_SIZE) - 1;
		}
}

static void
verify(void)
{
	long first[4], last[4], total = 1;
	register int i, j;

	if (warn_geometry())
		return;
	fill_bounds(first, last);
	for (i = 0; i < 4; i++) {
		if (!PT(i)[P_TYPE])
			continue;
		check_consistency(i);
		total += last[i] + 1 - first[i];
		for (j = 0; j < i; j++)
			if ((first[i] >= first[j] && first[i] <= last[j]) ||
			    (last[i] <= last[j] && last[i] >= first[j])) {
				sayn("Warning: partition %d overlaps partition %d.\n",
				    j + 1L, i + 1L);
				total += first[i] >= first[j] ? first[i] :
				    first[j];
				total -= last[i] <= last[j] ? last[i] :
				    last[j];
			}
	}
	if (total > heads * sectors * cylinders)
		sayn("Total allocated sectors %d greater than the maximum %d\n",
		    total, heads * sectors * cylinders);
	else if ((total = heads * sectors * cylinders - total) != 0)
		sayn("%d unallocated sectors\n", total, 0L);
}

static void
new_partition(void)
{
	long first[4], last[4], start, stop, limit, temp, was;
	register unsigned char *p;
	register int i;
	int n, rd = 0;

	if (warn_geometry())
		return;
	for (i = 0; i < 4 && PT(i)[P_TYPE]; i++)
		;
	if (i == 4) {
		say("The maximum number of partitions has been created\n");
		return;
	}
	n = get_partition(0);
	p = PT(n);
	if (p[P_TYPE]) {
		sayn("Partition %d is already defined.  Delete it before re-adding it.\n",
		    n + 1L, 0L);
		return;
	}
	fill_bounds(first, last);
	/* The first track is left for the first sector's program. */
	start = sectors;
	limit = heads * sectors * cylinders - 1;
	if (total && limit > total - 1)
		limit = total - 1;
	if (cylunits)
		for (i = 0; i < 4; i++)
			first[i] = (cround(first[i]) - 1) * ups;
	do {
		temp = start;
		for (i = 0; i < 4; i++)
			if (start >= first[i] && start <= last[i])
				start = last[i] + 1;
		if (start > limit)
			break;
		if (start >= temp + ups && rd) {
			sayn("Sector %d is already allocated\n", temp, 0L);
			temp = start;
			rd = 0;
		}
		if (!rd && start == temp) {
			was = start;
			start = read_int(cround(was), cround(was),
			    cround(limit), 0L,
			    cylunits ? "First cylinder" : "First sector");
			if (cylunits) {
				start = (start - 1) * ups;
				if (start < was)
					start = was;
			}
			rd = 1;
		}
	} while (start != temp || !rd);
	for (i = 0; i < 4; i++)
		if (start < first[i] && limit >= first[i])
			limit = first[i] - 1;
	if (start > limit) {
		say("No free sectors available\n");
		return;
	}
	if (cround(start) == cround(limit))
		stop = limit;
	else {
		stop = read_int(cround(start), cround(limit), cround(limit),
		    cround(start), cylunits ?
		    "Last cylinder or +size or +sizeM or +sizeK" :
		    "Last sector or +size or +sizeM or +sizeK");
		if (cylunits) {
			stop = stop * ups - 1;
			if (stop > limit)
				stop = limit;
		}
	}
	p[P_BOOT] = 0;
	p[P_TYPE] = BSD211;
	put4(p + P_START, start);
	put4(p + P_SIZE, stop - start + 1);
	set_hsc(p + P_BEG, start);
	set_hsc(p + P_END, stop);
	changed = 1;
}

static void
delete_partition(int i)
{
	bzero(PT(i), 16);
	changed = 1;
}

static void
toggle_active(int i)
{
	register unsigned char *p = PT(i);

	if (isext(p[P_TYPE]) && !p[P_BOOT]) {
		ofd = 2;
		sayn("WARNING: Partition %d is an extended partition\n",
		    i + 1L, 0L);
		ofd = 1;
	}
	p[P_BOOT] = p[P_BOOT] ? 0 : 0x80;
	changed = 1;
}

static void
change_sysid(void)
{
	int i = get_partition(0);
	register unsigned char *p = PT(i);
	register char *cp;
	register int c, sys;

	if (!p[P_TYPE]) {
		sayn("Partition %d does not exist yet!\n", i + 1L, 0L);
		return;
	}
	for (;;) {
		c = read_char("Hex code (type L to list codes): ");
		if (c == 'l') {
			list_types();
			continue;
		}
		sys = 0;
		for (cp = lp; ; cp++) {
			c = *cp | 040;		/* a letter in lower case */
			if (isdig(c))
				c -= '0';
			else if (c >= 'a' && c <= 'f')
				c -= 'a' - 10;
			else
				break;
			sys = sys << 4 | c;
		}
		if (cp != lp && sys < 256)
			break;
	}
	if (!sys)
		say("Type 0 means free space to many systems.  You can delete\n\
a partition using the `d' command.\n");
	else if (isext(sys) != isext(p[P_TYPE]))
		say("You cannot change a partition into an extended one or vice versa\n\
Delete it first.\n");
	else if (sys != p[P_TYPE]) {
		p[P_TYPE] = sys;
		sayn("Changed system type of partition %d to ", i + 1L, 0L);
		num((long)sys, 0, 16);
		say(" (");
		say(typename(sys));
		say(")\n");
		changed = 1;
	}
}

static void
create_doslabel(void)
{
	ofd = 2;
	say("Building a new DOS disklabel. Changes will remain in memory only,\n\
until you decide to write them. After that, of course, the previous\n\
content won't be recoverable.\n\n");
	ofd = 1;
	bzero(PT(0), 64);
	changed = 1;
}

/*
 * Has the kernel the table that is on the disk?  Not if a partition of
 * the disk is in use and the table now gives the system another part
 * of the disk.  Returns the exit status, 2 if it has not.
 */
static int
stale(void)
{
	if (ioctl(fd, RRPART, (char *)0) == 0 || errno != EBUSY)
		return (0);
	ofd = 2;
	say("Re-read table failed with error 16: Device busy.\n\
Reboot your system to ensure the partition table is updated.\n");
	ofd = 1;
	return (2);
}

static void
write_table(void)
{
	int m;

	if (changed) {
		if (entire && !empty()) {
			say("Write table to ");
			say(disk);
			if (ask("?  THE 2.11BSD SYSTEM ON IT WILL BE LOST. [n] ")
			    != 'y' && *lp != 'Y')
				return;
		}
		/* An empty table leaves the program alone. */
		if (newcode && !empty()) {
			if ((m = open(MBR, O_RDONLY)) < 0 ||
			    read(m, sec, CODESIZE) != CODESIZE) {
				ofd = 2;
				say("Unable to read /mdec/mbr\n");
				exit(1);
			}
			close(m);
		}
		sec[510] = 0x55;
		sec[511] = 0xaa;
		if (lseek(fd, 0L, L_SET) < 0 || write(fd, sec, 512) != 512)
			fatal("Unable to write");
	}
	say("The partition table has been altered!\n\n");
	m = stale();
	close(fd);
	say("Syncing disks.\n");
	sync();
	exit(m);
}

static void
xselect(void)
{
	for (;;) {
		say("\n");
		switch (read_char("Expert command (m for help): ")) {
		case 'c':
			cylinders = read_int(1L, cylinders, 131071L, 0L,
			    "Number of cylinders");
			break;
		case 'h':
			heads = read_int(1L, heads, 256L, 0L,
			    "Number of heads");
			if (total)
				cylinders = total / (heads * sectors);
			break;
		case 's':
			sectors = read_int(1L, sectors, 63L, 0L,
			    "Number of sectors");
			if (total)
				cylinders = total / (heads * sectors);
			break;
		case 'p':
			x_list_table();
			break;
		case 'q':
			exit(0);
		case 'r':
			return;
		case 'v':
			verify();
			break;
		case 'w':
			write_table();
			break;
		default:
			xmenu();
		}
		update_units();
	}
}

/*
 * Open the device for the whole drive.  A system installed before
 * there was one has no file for it in /dev.  Make the file then, from
 * the file of the drive's partition a.
 */
static void
opendisk(int mode)
{
	struct stat st;
	int len;

	if (*disk == '/')
		strncpy(path, disk, sizeof path - 1);
	else {
		strcpy(path, "/dev/r");
		strncat(path, disk, sizeof path - 8);
	}
	if ((fd = open(path, mode)) >= 0)
		return;
	if (errno == ENOENT && *disk != '/') {
		len = strlen(path);
		path[len] = 'a';
		if (stat(path, &st) == 0 &&
		    (st.st_mode & S_IFMT) == S_IFCHR) {
			path[len] = 0;
			if (mknod(path, S_IFCHR | 0640,
			    (int)(st.st_rdev | WHOLE)) == 0)
				chown(path, st.st_uid, st.st_gid);
		}
		path[len] = 0;
		fd = open(path, mode);
	}
	if (fd < 0 && mode == O_RDWR && (fd = open(path, O_RDONLY)) >= 0)
		say("You will not be able to write the partition table.\n");
	if (fd < 0)
		fatal("Unable to open");
}

int
main(int argc, char **argv)
{
	struct disklabel dl;
	int lflag = 0, valid;

	if (argc > 1 && strcmp(argv[1], "-l") == 0) {
		lflag = 1;
		argc--;
		argv++;
	}
	if (argc != 2 || argv[1][0] == '-') {
		ofd = 2;
		say("usage: fdisk [-l] disk\n");
		exit(1);
	}
	disk = argv[1];
	opendisk(lflag ? O_RDONLY : O_RDWR);
	if (read(fd, sec, 512) != 512)
		fatal("Unable to read");
	if (ioctl(fd, DIOCGDINFO, &dl) == 0) {
		heads = dl.d_ntracks;
		sectors = dl.d_nsectors;
		cylinders = dl.d_ncylinders;
		total = dl.d_secperunit;
		/* The label's count stops at 65535. */
		if (total && heads && sectors)
			cylinders = total / (heads * sectors);
	}
	update_units();
	valid = sec[510] == 0x55 && sec[511] == 0xaa;
	newcode = !valid || empty();
	entire = newcode && labelled();
	if (lflag) {
		if (valid)
			list_table();
		else {
			list_geometry();
			ofd = 2;
			say("Disk ");
			say(disk);
			say(" doesn't contain a valid partition table\n");
			ofd = 1;
			if (entire)
				say(ALLOURS);
		}
		exit(stale());
	}
	warn_geometry();
	if (!valid) {
		ofd = 2;
		say("Device contains no valid DOS partition table\n");
		create_doslabel();
	}
	for (;;) {
		say("\n");
		switch (read_char("Command (m for help): ")) {
		case 'a':
			toggle_active(get_partition(1));
			break;
		case 'd':
			delete_partition(get_partition(1));
			break;
		case 'l':
			list_types();
			break;
		case 'n':
			new_partition();
			break;
		case 'o':
			create_doslabel();
			break;
		case 'p':
			list_table();
			break;
		case 'q':
			exit(0);
		case 't':
			change_sysid();
			break;
		case 'u':
			cylunits = !cylunits;
			update_units();
			say("Changing display/entry units to ");
			say(cylunits ? "cylinders\n" : "sectors\n");
			break;
		case 'v':
			verify();
			break;
		case 'w':
			write_table();
			break;
		case 'x':
			xselect();
			break;
		default:
			menu();
		}
	}
}

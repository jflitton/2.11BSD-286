/*
 * Shared by the drivers for a PC's hard disks (pcdisk.c): the
 * partition table in a disk's first sector, and the label.
 */
#define	PCP_TABLE	446	/* the table's offset in the sector */
#define	PCP_NPART	4

/*
 * The type number that marks a PC partition as 2.11BSD's.  No one
 * assigns these numbers.  This one is not known to be used by any other
 * system.
 */
#define	PCP_2BSD	0xB9

/*
 * A drive's minor numbers: bits 0 to 2 are the partition, bits 3 to 5
 * the drive.  With bit 6 set, the device is the whole drive, from its
 * first sector, whatever its partition table says.  fdisk(8) reads and
 * writes the table through it.  FreeBSD 2.2 has the same device, under
 * the same names: /dev/rwd0, /dev/rsd0.  It is a character device only.
 */
#define	PCD_WHOLE	0100
#define	pcdunit(dev)	(minor(dev) >> 3 & 07)
#define	pcdwhole(dev)	(minor(dev) & PCD_WHOLE)

/*
 * An ioctl for the device of the whole drive: has the kernel the
 * partition table that is on the drive?  The kernel reads the table
 * when a partition of the drive is opened and no other is open.  While
 * one is open it goes on using the table it read.  So this fails with
 * EBUSY if a partition is open and the table on the drive now gives the
 * system another part of the drive: the system must be restarted to use
 * that table.  Linux's BLKRRPART fails the same way for a disk in use,
 * and its fdisk then says to reboot.
 */
#define	PCDIOCRRPART	_IO('d', 120)

struct pcpart {
	u_char	pp_active;	/* 0x80: the one to boot */
	u_char	pp_shead;	/* where it starts, as the BIOS counts: */
	u_char	pp_ssect;	/*   the sector, from 1, with the top two
				     bits of the cylinder in its top two */
	u_char	pp_scyl;
	u_char	pp_type;
	u_char	pp_ehead;	/* its last sector, the same way */
	u_char	pp_esect;
	u_char	pp_ecyl;
	u_long	pp_start;	/* its first sector, counting from 0 */
	u_long	pp_size;	/* how many sectors */
};

/*
 * What a driver knows of a drive before reading anything from it, for
 * pcdkopen.  It also holds the size of this system's PC partition,
 * which pcdkopen finds on the drive's first open.
 */
struct pcgeom {
	daddr_t	pg_size;	/* sectors on the whole drive */
	u_int	pg_cyls;
	u_int	pg_heads;
	u_int	pg_sects;	/* per track */
	int	pg_type;	/* DTYPE_... */
	daddr_t	pg_part;	/* sectors in this system's PC partition */
};

daddr_t	pcdkfirst();

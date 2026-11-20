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

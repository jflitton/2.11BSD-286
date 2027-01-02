/*
 * 80286: files on an NFS server.  The kernel does not speak NFS itself.
 * It gives each request for a file in a mounted NFS directory to a
 * program, mount_nfs, which asks the server and gives back the answer.
 * They talk through a character device, /dev/nfs0 to /dev/nfs3, one for
 * each mount (sys_nfs.c, nfs(4)).
 *
 * The program reads a request, a struct nfsmsg, and writes the same
 * structure back as the reply.  A request with data (WRITE, and CREATE of
 * a symbolic link) has nm_count bytes of it, which the program gets with
 * a second read.  A reply with data (READ and STATFS) has the data right
 * after the structure, in the same write.
 *
 * The program numbers the files it knows from ROOTINO, the directory that
 * is mounted, to NFS_MAXFILE.  The number is the file's i_number in the
 * kernel.  What stat(2) gives as the inode number is na_ino.
 */
#ifndef	_NFSIO_H_
#define	_NFSIO_H_

#define	NFSMAJOR	15		/* /dev/nfs0 and on, in cdevsw */
#define	NFS_BSIZE	8192		/* most data in one request */
#define	NFS_MAXFILE	255		/* the program's highest number */
#define	NFS_NAMELEN	64		/* MAXNAMLEN + 1 */

struct nfsattr {
	ino_t	na_file;		/* program's number, 0: no attributes */
	ino_t	na_ino;
	u_short	na_mode;
	u_short	na_nlink;
	uid_t	na_uid;
	gid_t	na_gid;
	dev_t	na_rdev;
	off_t	na_size;
	time_t	na_atime;
	time_t	na_mtime;
	time_t	na_ctime;
};

struct nfsmsg {
	short	nm_op;			/* the request */
	short	nm_error;		/* reply: 0 or an errno */
	time_t	nm_time;		/* the time */
	uid_t	nm_uid;			/* who asks, and the groups */
	gid_t	nm_groups[NGROUPS];
	ino_t	nm_file;		/* the file, or directory of nm_name */
	ino_t	nm_file2;		/* directory of nm_name2, or LINK's file */
	ino_t	nm_over;		/* the file REMOVE or RENAME ends */
	u_short	nm_flags;
	u_short	nm_mode;		/* CREATE, or ACCESS's IREAD and so on */
	u_short	nm_count;		/* bytes of data */
	off_t	nm_offset;		/* READ and WRITE */
	struct	nfsattr nm_attr;	/* SETATTR's new ones; or a reply's */
	char	nm_name[NFS_NAMELEN];
	char	nm_name2[NFS_NAMELEN];
};

/* nm_op */
#define	NFS_GETATTR	1
#define	NFS_SETATTR	2		/* nm_flags says which */
#define	NFS_ACCESS	3
#define	NFS_LOOKUP	4		/* the reply's attributes: the file's */
#define	NFS_READ	5		/* a file, directory or symbolic link */
#define	NFS_WRITE	6
#define	NFS_CREATE	7		/* any type; as LOOKUP */
#define	NFS_REMOVE	8		/* a file or an empty directory */
#define	NFS_RENAME	9
#define	NFS_LINK	10
#define	NFS_FLUSH	11		/* the file's data is to be on the server */
#define	NFS_STATFS	12
#define	NFS_FORGET	13		/* NMF_SILLY's file is not in use now */
#define	NFS_UNMOUNT	14		/* the last request */

/* nm_flags */
#define	NMF_MODE	0x0001		/* SETATTR: set na_mode, */
#define	NMF_UID		0x0002		/* na_uid, */
#define	NMF_GID		0x0004		/* na_gid, */
#define	NMF_SIZE	0x0008		/* na_size, */
#define	NMF_ATIME	0x0010		/* na_atime */
#define	NMF_MTIME	0x0020		/* and na_mtime, */
#define	NMF_NOW		0x0040		/* or both times to the server's time */
#define	NMF_INUSE	0x0100		/* nm_over is open in some process */
#define	NMF_SILLY	0x0200		/* reply: so it has another name now */

/* STATFS's data: blocks of ns_bsize bytes */
struct nfsstat {
	long	ns_bsize;
	long	ns_blocks;
	long	ns_bfree;
	long	ns_bavail;
	long	ns_files;
	long	ns_ffree;
};

/* NFSIOCHELD: a bit for each file the kernel has an inode for */
struct nfsheld {
	u_char	nh_bits[(NFS_MAXFILE + 1) / 8];
};

#define	NFSIOCHELD	_IOR('N', 1, struct nfsheld)

#ifdef KERNEL
/* the devices' major number is the high byte of a mount's m_dev */
#define	INNFS(ip)	(major((ip)->i_dev) == NFSMAJOR)

struct	inode *nfsget(), *nfscreate();
struct	fs *nfsmount();
#endif
#endif

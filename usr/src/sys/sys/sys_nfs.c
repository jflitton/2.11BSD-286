/*
 * 80286: files on an NFS server.
 *
 * The kernel knows only that a file is on a server.  It hands each
 * request for such a file to the program that mounted the directory,
 * mount_nfs, and waits for the answer.  The program does the rest: it
 * speaks NFS to the server, and remembers files' attributes and data
 * (nfsio.h says what the two tell each other).  Eighth Edition Unix
 * divided its network file system this way.  What becomes of the processes
 * that wait when the program dies, and which signals end a wait, follow
 * Coda's kernel module and 4.4BSD's NFS client.
 *
 * A mount has one channel, a struct nfschan, with room for one request
 * and its data.  A process takes the channel, puts its request there, and
 * sleeps.  The program, asleep in a read of the channel's device, wakes
 * up, reads the request and writes the reply over it.  Other processes
 * wait for their turn.
 *
 * An inode of a file on a server has the program's number for the file as
 * its i_number.  The high byte of its i_dev, NFSMAJOR, is what the rest
 * of the kernel knows it by (INNFS).  Where a file on a disk has its
 * block addresses, this one has i_nfs: what stat gives as its inode
 * number, and when its attributes came.  The inode is not kept when
 * nobody uses it: the program remembers more, and knows how old it is.
 */
#include "nfs.h"
#if NNFS > 0
#include "param.h"
#include "../machine/seg.h"

#include "systm.h"
#include "user.h"
#include "proc.h"
#include "signalvar.h"
#include "inode.h"
#include "fs.h"
#include "mount.h"
#include "namei.h"
#include "file.h"
#include "uio.h"
#include "ioctl.h"
#include "kernel.h"
#include "map.h"
#include "nfsio.h"

struct nfschan {
	struct	nfsmsg __far *n_msg;	/* the request or reply, its data after */
	memaddr	n_addr;			/* where the memory for that is */
	struct	inode *n_root;		/* the directory that is mounted */
	u_short	n_flags;
	u_short	n_state;		/* the request's */
	ino_t	n_file;			/* READ's data, still here: the file, */
	off_t	n_off;			/* where in it */
	u_short	n_count;		/* and how much */
} nfschan[NNFS];

/* n_flags */
#define	N_OPEN	0x01			/* the program has the device open */
#define	N_MOUNT	0x02			/* a directory is mounted */
#define	N_LOCK	0x04			/* some request has the channel */
#define	N_WANT	0x08			/* and another waits for it */
#define	N_GONE	0x10			/* the one who asked did not wait */

/* n_state */
#define	NS_IDLE	0
#define	NS_ASKED 1			/* the program has not seen it yet */
#define	NS_TAKEN 2			/* the program works on it */
#define	NS_DONE	3			/* the reply is there */

#define	NFSMEM	(sizeof (struct nfsmsg) + NFS_BSIZE)
#define	NFSDATA(m)	((char __far *)((m) + 1))

/* The signals that end a wait for the server, as in 4.4BSD (nfs_sigintr) */
#define	NFSINT	(sigmask(SIGINT) | sigmask(SIGTERM) | sigmask(SIGHUP) | \
	    sigmask(SIGKILL) | sigmask(SIGQUIT))

/*
 * Sleep until something happens on the channel.  The sleep itself is not
 * ended by signals: that would also stop the process for a ^Z, with an
 * inode locked.  Instead it wakes once a second to look.
 */
static
nfssleep(np, chan)
	register struct nfschan *np;
	caddr_t chan;
{
	register struct proc *p = u.u_procp;

	(void) tsleep(chan, PSOCK, hz);
	if ((np->n_flags & N_OPEN) == 0)
		return (u.u_error = EIO);
	if (p->p_sig & ~(p->p_sigmask | p->p_sigignore) & NFSINT)
		return (u.u_error = EINTR);
	return (0);
}

/* Take the channel of ip's mount.  NULL, with u_error set, if it cannot. */
static struct nfschan *
nfslock(ip)
	struct inode *ip;
{
	register struct nfschan *np = &nfschan[minor(ip->i_dev)];

	while (np->n_flags & N_LOCK) {
		np->n_flags |= N_WANT;
		if (nfssleep(np, (caddr_t)&np->n_flags))
			return (NULL);
	}
	if ((np->n_flags & N_OPEN) == 0) {
		u.u_error = EIO;
		return (NULL);
	}
	np->n_flags |= N_LOCK;
	return (np);
}

static
nfsunlock(np)
	register struct nfschan *np;
{
	if (np->n_flags & N_WANT)
		wakeup((caddr_t)&np->n_flags);
	np->n_flags &= ~(N_LOCK|N_WANT|N_GONE);
}

/* The channel is ours: begin a request about ip. */
static struct nfsmsg __far *
nfsfill(np, ip, op)
	register struct nfschan *np;
	struct inode *ip;
	int op;
{
	register struct nfsmsg __far *mp = np->n_msg;

	np->n_file = 0;
	bzero(mp, sizeof (*mp));
	mp->nm_op = op;
	mp->nm_time = time.tv_sec;
	mp->nm_uid = u.u_uid;
	bcopy(u.u_groups, mp->nm_groups, sizeof (mp->nm_groups));
	mp->nm_file = ip->i_number;
	return (mp);
}

static struct nfschan *
nfsbegin(ip, op)
	struct inode *ip;
	int op;
{
	register struct nfschan *np;

	/* namei leaves these to the server, which does not know of the -r */
	if (op >= NFS_CREATE && op <= NFS_LINK && ip->i_fs->fs_ronly) {
		u.u_error = EROFS;
		return (NULL);
	}
	if (np = nfslock(ip))
		(void) nfsfill(np, ip, op);
	return (np);
}

/*
 * Give the request to the program and wait for the reply.  The channel
 * stays ours until nfsend.  If a signal ends the wait while the program
 * works on the request, the channel is given up when the reply comes
 * (nfswrite), and not before.
 */
static
nfscall(np)
	register struct nfschan *np;
{
	register int error;

	np->n_state = NS_ASKED;
	wakeup((caddr_t)&np->n_state);
	while (np->n_state != NS_DONE)
		if (nfssleep(np, (caddr_t)np) && np->n_state != NS_DONE) {
			if (np->n_state == NS_TAKEN)
				np->n_flags |= N_GONE;
			return (u.u_error);
		}
	error = np->n_msg->nm_error;
	if (error < 0 || error > ELAST)		/* ERESTART, for one */
		error = EIO;
	return (u.u_error = error);
}

static
nfsend(np)
	register struct nfschan *np;
{
	if (np->n_flags & N_GONE)
		return;
	np->n_state = NS_IDLE;
	nfsunlock(np);
}

/*
 * Put attributes that came from the program in the inode.  A file that is
 * in use cannot become one of another type, or another device: the device
 * would be used without having been opened.  The server has given its
 * handle to a new file then.  It is stale until nobody uses the old one.
 */
static
nfsload(ip, na)
	register struct inode *ip;
	register struct nfsattr __far *na;
{
	register struct icommon2 __far *ic2;
	register int type = ip->i_mode & IFMT;

	if (na->na_file != ip->i_number)
		return;
	if (type && (type != (na->na_mode & IFMT) ||
	    (type == IFCHR || type == IFBLK) && ip->i_rdev != na->na_rdev)) {
		u.u_error = ESTALE;
		return;
	}
	ip->i_mode = na->na_mode;
	ip->i_nlink = na->na_nlink;
	ip->i_uid = na->na_uid;
	ip->i_gid = na->na_gid;
	ip->i_size = na->na_size;
	ip->i_rdev = na->na_rdev;
	ip->i_nfs.I_ino = na->na_ino;
	ip->i_nfs.I_time = time.tv_sec;
	ic2 = XITIMES(ip);
	ic2->ic_atime = na->na_atime;
	ic2->ic_mtime = na->na_mtime;
	ic2->ic_ctime = na->na_ctime;
}

/* A request with no more to it than op, and mode. */
static
nfsask(ip, op, mode)
	register struct inode *ip;
	int op, mode;
{
	register struct nfschan *np;

	if ((np = nfsbegin(ip, op)) == NULL)
		return (u.u_error);
	np->n_msg->nm_mode = mode;
	if (nfscall(np) == 0)
		nfsload(ip, &np->n_msg->nm_attr);
	nfsend(np);
	return (u.u_error);
}

/* Attributes that came in this second are new enough. */
nfsgetattr(ip)
	register struct inode *ip;
{
	if (ip->i_nfs.I_time == time.tv_sec)
		return (0);
	return (nfsask(ip, NFS_GETATTR, 0));
}

nfsaccess(ip, mode)
	struct inode *ip;
	int mode;
{
	return (nfsask(ip, NFS_ACCESS, mode) != 0);
}

/* What was written to the file must reach the server's disk. */
nfsflush(ip)
	struct inode *ip;
{
	return (nfsask(ip, NFS_FLUSH, 0));
}

nfssetattr(ip, vap)
	struct inode *ip;
	register struct vattr *vap;
{
	register struct nfschan *np;
	register struct nfsmsg __far *mp;
	int flags;

	if (vap->va_flags != VNOVAL)
		return (vap->va_flags ? EOPNOTSUPP : 0);
	if ((np = nfsbegin(ip, NFS_SETATTR)) == NULL)
		return (u.u_error);
	mp = np->n_msg;
	flags = 0;
	if (vap->va_mode != (mode_t)VNOVAL)
		flags |= NMF_MODE;
	if (vap->va_uid != (uid_t)VNOVAL)
		flags |= NMF_UID;
	if (vap->va_gid != (gid_t)VNOVAL)
		flags |= NMF_GID;
	if (vap->va_size != (off_t)VNOVAL)
		flags |= NMF_SIZE;
	if (vap->va_vaflags & VA_UTIMES_NULL)
		flags |= NMF_NOW;
	else {
		if (vap->va_atime != (time_t)VNOVAL)
			flags |= NMF_ATIME;
		if (vap->va_mtime != (time_t)VNOVAL)
			flags |= NMF_MTIME;
	}
	mp->nm_flags = flags;
	mp->nm_attr.na_mode = vap->va_mode;
	mp->nm_attr.na_uid = vap->va_uid;
	mp->nm_attr.na_gid = vap->va_gid;
	mp->nm_attr.na_size = vap->va_size;
	mp->nm_attr.na_atime = vap->va_atime;
	mp->nm_attr.na_mtime = vap->va_mtime;
	if (nfscall(np) == 0)
		nfsload(ip, &mp->nm_attr);
	nfsend(np);
	return (u.u_error);
}

nfstrunc(ip, length)
	struct inode *ip;
	off_t length;
{
	struct vattr va;

	VATTR_NULL(&va);
	va.va_size = length;
	return (nfssetattr(ip, &va));
}

/*
 * Read or write a file, and read a directory or a symbolic link.  A read
 * asks for a whole NFS_BSIZE block.  As long as no other request has come
 * after it, the next reads of that block find it still in the channel,
 * and do not wake the program, for up to NFSKEEP seconds.  A directory's
 * data is made by the program, in DIRBLKSIZ pieces, and it may give fewer
 * than it was asked for.
 */
#define	NFSKEEP	3

nfsrw(ip, uio)
	register struct inode *ip;
	register struct uio *uio;
{
	register struct nfschan *np;
	register struct nfsmsg __far *mp;
	off_t off;
	u_int on, n;

	do {
		if ((np = nfslock(ip)) == NULL)
			break;
		mp = np->n_msg;
		off = uio->uio_offset;
		on = (u_int)off & (NFS_BSIZE - 1);
		if (uio->uio_rw == UIO_WRITE) {
			n = MIN(uio->uio_resid, NFS_BSIZE - on);
			(void) nfsfill(np, ip, NFS_WRITE);
			mp->nm_offset = off;
			mp->nm_count = n;
			u.u_error = uiomove(NFSDATA(mp), n, uio);
			if (u.u_error == 0 && nfscall(np) == 0)
				nfsload(ip, &mp->nm_attr);
		} else {
			if (np->n_file != ip->i_number || off < np->n_off ||
			    off >= np->n_off + np->n_count ||
			    time.tv_sec - mp->nm_time > NFSKEEP) {
				if ((ip->i_mode & IFMT) == IFDIR)
					on &= DIRBLKSIZ - 1;
				(void) nfsfill(np, ip, NFS_READ);
				mp->nm_offset = off - on;
				mp->nm_count = NFS_BSIZE;
				if (nfscall(np) == 0)
					nfsload(ip, &mp->nm_attr);
				if (u.u_error) {
					nfsend(np);
					break;
				}
				np->n_file = ip->i_number;
				np->n_off = off - on;
				np->n_count = MIN(mp->nm_count, NFS_BSIZE);
			}
			on = off - np->n_off;
			n = 0;
			if (on < np->n_count) {
				n = MIN(uio->uio_resid, np->n_count - on);
				u.u_error = uiomove(NFSDATA(mp) + on, n, uio);
				/* a short block is a file's last */
				if (on + n == np->n_count && n &&
				    np->n_count < NFS_BSIZE &&
				    (ip->i_mode & IFMT) != IFDIR)
					n = 0;
			}
		}
		nfsend(np);
	} while (u.u_error == 0 && uio->uio_resid && n);
	return (u.u_error);
}

/*
 * namei's search of a directory.  The file's number goes in ni_dent, as
 * from a directory entry, and its attributes in ni_nfs, for nfsget.  The
 * server decides who may search the directory.  The mounted directory is
 * its own "..", and namei goes on from there.
 */
nfslookup(dp, ndp)
	register struct inode *dp;
	register struct nameidata *ndp;
{
	register struct nfschan *np;
	register char *cp = ndp->ni_dent.d_name;

	ndp->ni_nfs.na_file = 0;
	if (cp[0] == '.' && (cp[1] == '\0' ||
	    cp[1] == '.' && cp[2] == '\0' && dp->i_number == ROOTINO)) {
		ndp->ni_dent.d_ino = dp->i_number;
		return (0);
	}
	if (np = nfsbegin(dp, NFS_LOOKUP)) {
		bcopy(cp, np->n_msg->nm_name, ndp->ni_dent.d_namlen);
		if (nfscall(np) == 0) {
			ndp->ni_nfs = np->n_msg->nm_attr;
			ndp->ni_dent.d_ino = ndp->ni_nfs.na_file;
		}
		nfsend(np);
	}
	return (u.u_error);
}

/*
 * Is a server's directory mounted on the one that namei has found in dp?
 * A process that waits for the server can have the mounted directory
 * locked.  Whoever comes to it then must not wait with dp locked: the next
 * process would wait for dp, and soon all of them for the root.  The
 * directory cannot go away while dp is not locked, as it is mounted on.
 */
nfsmounted(dp, ino)
	register struct inode *dp;
	ino_t ino;
{
	register struct mount *mp;
	register struct inode *ip;

	for (mp = &mount[0]; mp < &mount[NMOUNT]; mp++)
		if ((ip = mp->m_inodp) && ip->i_number == ino &&
		    ip->i_dev == dp->i_dev && major(mp->m_dev) == NFSMAJOR)
			return (1);
	return (0);
}

/* The inode, locked, of the file that nfslookup found in dp. */
struct inode *
nfsget(dp, ndp)
	register struct inode *dp;
	register struct nameidata *ndp;
{
	register struct inode *ip;

	ip = iget(dp->i_dev, dp->i_fs, ndp->ni_dent.d_ino);
	if (ip && ip->i_dev == dp->i_dev) {
		nfsload(ip, (struct nfsattr __far *)&ndp->ni_nfs);
		if (u.u_error) {
			iput(ip);
			return (NULL);
		}
	}
	return (ip);
}

/*
 * Make a file, of any type, where namei found that there is none.  What a
 * symbolic link names is count bytes at data.  The directory is given up,
 * and the new file's inode is returned locked, as from maknode.
 */
struct inode *
nfscreate(mode, ndp, rdev, data, count)
	int mode;
	register struct nameidata *ndp;
	dev_t rdev;
	char __far *data;
	u_int count;
{
	register struct inode *dp = ndp->ni_pdir;
	register struct nfschan *np;
	register struct nfsmsg __far *mp;
	struct inode *ip = NULL;

	if ((mode & IFMT) == 0)
		mode |= IFREG;
	if (count > NFS_BSIZE)
		u.u_error = ENAMETOOLONG;
	else if (np = nfsbegin(dp, NFS_CREATE)) {
		mp = np->n_msg;
		bcopy(ndp->ni_dent.d_name, mp->nm_name, ndp->ni_dent.d_namlen);
		mp->nm_mode = mode & ~u.u_cmask;
		mp->nm_attr.na_rdev = rdev;
		mp->nm_count = count;
		if (count)
			u.u_error = copyin(data, NFSDATA(mp), count);
		if (u.u_error == 0 && nfscall(np) == 0) {
			ndp->ni_nfs = mp->nm_attr;
			ndp->ni_dent.d_ino = ndp->ni_nfs.na_file;
		}
		nfsend(np);
		if (u.u_error == 0)
			ip = nfsget(dp, ndp);
	}
	iput(dp);
	ndp->ni_ip = ip;
	return (ip);
}

/* direnter for a file on a server: ip gets one more name. */
nfslink(ip, ndp)
	struct inode *ip;
	register struct nameidata *ndp;
{
	register struct inode *dp = ndp->ni_pdir;
	register struct nfschan *np;

	if (np = nfsbegin(dp, NFS_LINK)) {
		bcopy(ndp->ni_dent.d_name, np->n_msg->nm_name,
		    ndp->ni_dent.d_namlen);
		np->n_msg->nm_file2 = ip->i_number;
		if (nfscall(np) == 0)
			nfsload(ip, &np->n_msg->nm_attr);
		nfsend(np);
	}
	iput(dp);
	return (u.u_error);
}

/*
 * A file that is removed while some process has it open must go on
 * working for that process, and a server would not know.  So the program
 * gives the file another name instead, and removes that when told that
 * the inode is not used any more (nfsinactive).  ip is the file, if any,
 * and says so.
 */
static
nfsover(mp, ip)
	register struct nfsmsg __far *mp;
	register struct inode *ip;
{
	if (ip == NULL)
		return;
	mp->nm_over = ip->i_number;
	if (ip->i_count > 1)
		mp->nm_flags = NMF_INUSE;
}

/* dirremove for a directory on a server.  0 if it failed. */
nfsremove(ndp)
	register struct nameidata *ndp;
{
	register struct nfschan *np;
	register struct nfsmsg __far *mp;

	if ((np = nfsbegin(ndp->ni_pdir, NFS_REMOVE)) == NULL)
		return (0);
	mp = np->n_msg;
	bcopy(ndp->ni_dent.d_name, mp->nm_name, ndp->ni_dent.d_namlen);
	mp->nm_mode = ndp->ni_ip->i_mode;
	nfsover(mp, ndp->ni_ip);
	if (nfscall(np) == 0 && (mp->nm_flags & NMF_SILLY))
		ndp->ni_ip->i_nfs.I_silly = 1;
	nfsend(np);
	return (u.u_error == 0);
}

/*
 * Rename, from where namei has found the old name and locked its
 * directory and the file itself.
 */
nfsrename(ndp, to)
	register struct nameidata *ndp;
	char __far *to;
{
	register struct inode *dp = ndp->ni_pdir, *ip = ndp->ni_ip;
	register struct nfschan *np;
	register struct nfsmsg __far *mp;
	ino_t ino = ip->i_number;
	char from[MAXNAMLEN + 1];

	bcopy(ndp->ni_dent.d_name, from, sizeof (from));
	IUNLOCK(dp);
	if (dp == ip || ip->i_dev != dp->i_dev ||
	    from[0] == '.' && from[1] == '.' && from[2] == '\0') {
		u.u_error = ip->i_dev != dp->i_dev ? EBUSY : EINVAL;
		if (dp == ip)
			irele(ip);
		else
			iput(ip);
		goto out;
	}
	iput(ip);
	ndp->ni_nameiop = CREATE | LOCKPARENT | NOCACHE;
	ndp->ni_dirp = to;
	ip = namei(ndp);
	if (u.u_error)
		goto out;
	if (ndp->ni_pdir->i_dev != dp->i_dev || ip && ip->i_dev != dp->i_dev)
		u.u_error = EXDEV;
	else if (np = nfsbegin(dp, NFS_RENAME)) {
		mp = np->n_msg;
		bcopy(from, mp->nm_name, sizeof (from));
		mp->nm_file2 = ndp->ni_pdir->i_number;
		bcopy(ndp->ni_dent.d_name, mp->nm_name2, ndp->ni_dent.d_namlen);
		if (ip && ip->i_number != ino)	/* not two names of one file */
			nfsover(mp, ip);
		if (nfscall(np) == 0 && (mp->nm_flags & NMF_SILLY))
			ip->i_nfs.I_silly = 1;
		nfsend(np);
	}
	if (ip)
		iput(ip);
	iput(ndp->ni_pdir);
out:
	irele(dp);
}

/*
 * irele, for the last user of a file's inode.  The inode leaves its hash
 * chain, so that the program is free to give the number to another file.
 */
nfsinactive(ip)
	register struct inode *ip;
{
	int error = u.u_error;

	if (ip->i_nfs.I_silly) {
		ip->i_nfs.I_silly = 0;
		(void) nfsask(ip, NFS_FORGET, 0);
		u.u_error = error;
	}
	cacheinval(ip);			/* the mounted directory's own name */
	/* irele goes on to write these to the disk that i_dev names */
	ip->i_flag &= ~(IUPD|IACC|ICHG|IMOD);
	remque(ip);
	ip->i_forw = ip;
	ip->i_back = ip;
	ip->i_number = 0;
	ip->i_dev = 0;
}

/*
 * Mount.  Before the program calls mount(2), with its device as the
 * special file, it writes what would be a reply, with the directory's
 * attributes, and the name that goes in the mount table as the data.  As
 * in mountfs, ip is the directory to mount on.
 */
struct fs *
nfsmount(dev, flags, ip, from, lenfrom)
	dev_t dev;
	int flags;
	register struct inode *ip;
	char *from;
	u_int *lenfrom;
{
	register struct nfschan *np = &nfschan[minor(dev)];
	register struct mount *mp, *freemp;
	register struct fs *fs;
	struct inode *rip;

	if (minor(dev) >= NNFS) {
		u.u_error = ENXIO;
		goto bad;
	}
	if ((np->n_flags & (N_OPEN|N_MOUNT)) != N_OPEN ||
	    np->n_msg->nm_attr.na_file != ROOTINO) {
		u.u_error = EBUSY;
		goto bad;
	}
	freemp = NULL;
	for (mp = &mount[0]; mp < &mount[NMOUNT]; mp++)
		if (mp->m_inodp == NULL)
			freemp = mp;
	if ((mp = freemp) == NULL) {
		u.u_error = EMFILE;
		goto bad;
	}
	copystr(NFSDATA(np->n_msg), from, MNAMELEN - 1, lenfrom);
	fs = &mp->m_filsys;
	bzero(fs, sizeof (*fs));
	fs->fs_ronly = (flags & MNT_RDONLY) != 0;
	fs->fs_flags = flags | MNT_NOATIME;
	if ((rip = iget(dev, fs, (ino_t)ROOTINO)) == NULL)
		goto bad;
	nfsload(rip, &np->n_msg->nm_attr);
	IUNLOCK(rip);
	np->n_root = rip;
	np->n_flags |= N_MOUNT;
	mp->m_inodp = ip;
	mp->m_dev = dev;
	ip->i_flag |= IMOUNT;
	cacheinval(ip);
	IUNLOCK(ip);
	return (fs);
bad:
	iput(ip);
	return (NULL);
}

/*
 * Unmount, if nobody uses a file.  The mounted directory stays locked
 * while the program does its last work, and that keeps others out.
 */
nfsunmount(mp)
	register struct mount *mp;
{
	register struct nfschan *np = &nfschan[minor(mp->m_dev)];
	register struct inode *ip, *rip = np->n_root;
	int error;

	ILOCK(rip);
	for (ip = inode; ip < inodeNINODE; ip++)
		if (ip->i_dev == mp->m_dev && ip->i_count > (ip == rip)) {
			IUNLOCK(rip);
			return (EBUSY);
		}
	error = nfsask(rip, NFS_UNMOUNT, 0);
	u.u_error = 0;
	if (error == EINTR) {
		IUNLOCK(rip);
		return (error);
	}
	iput(rip);
	np->n_flags &= ~N_MOUNT;
	np->n_root = NULL;
	wakeup((caddr_t)&np->n_state);		/* nfsread: end of file */
	ip = mp->m_inodp;
	ip->i_flag &= ~IMOUNT;
	irele(ip);
	mp->m_inodp = 0;
	mp->m_dev = 0;
	return (0);
}

nfsstatfs(mp, sfsp)
	struct mount *mp;
	register struct statfs *sfsp;
{
	register struct nfschan *np;
	register struct nfsstat __far *ns;

	if ((np = nfsbegin(nfschan[minor(mp->m_dev)].n_root, NFS_STATFS)) == NULL)
		return (u.u_error);
	if (nfscall(np) == 0) {
		ns = (struct nfsstat __far *)NFSDATA(np->n_msg);
		sfsp->f_bsize = ns->ns_bsize;
		sfsp->f_blocks = ns->ns_blocks;
		sfsp->f_bfree = ns->ns_bfree;
		sfsp->f_bavail = ns->ns_bavail;
		sfsp->f_files = ns->ns_files;
		sfsp->f_ffree = ns->ns_ffree;
	}
	nfsend(np);
	return (u.u_error);
}

/*
 * The device, for the program.  It cannot be opened again while a
 * directory is mounted that has lost its program: every request fails
 * then, until the directory is unmounted.
 */
/*ARGSUSED*/
nfsopen(dev, flag)
	dev_t dev;
	int flag;
{
	register struct nfschan *np = &nfschan[minor(dev)];
	register struct segdesc *dp;

	if (minor(dev) >= NNFS)
		return (ENXIO);
	if (np->n_flags & (N_OPEN|N_MOUNT))
		return (EBUSY);
	if ((np->n_addr = malloc(coremap, btoc(NFSMEM))) == 0)
		return (ENOMEM);
	if (np->n_msg == 0)
		np->n_msg = (struct nfsmsg __far *)
		    UADDR(gdtalloc(0L, NFSMEM - 1), 0);
	dp = &gdt[USEL((uaddr_t)np->n_msg) >> 3];
	dp->sd_base = ctob((long)np->n_addr);
	dp->sd_basehi = ctob((long)np->n_addr) >> 16;
	np->n_msg->nm_attr.na_file = 0;
	np->n_flags = N_OPEN;
	np->n_state = NS_IDLE;
	np->n_file = 0;
	return (0);
}

/*
 * The program is gone, most often because the directory was unmounted.  If
 * it was not, those who wait for the program find N_OPEN off.
 */
/*ARGSUSED*/
nfsclose(dev, flag)
	dev_t dev;
	int flag;
{
	register struct nfschan *np = &nfschan[minor(dev)];

	np->n_flags &= N_MOUNT;
	np->n_state = NS_IDLE;
	wakeup((caddr_t)np);
	wakeup((caddr_t)&np->n_flags);
	mfree(coremap, btoc(NFSMEM), np->n_addr);
	return (0);
}

/* The program gets the next request, or the data of the one it has. */
/*ARGSUSED*/
nfsread(dev, uio, flag)
	dev_t dev;
	register struct uio *uio;
	int flag;
{
	register struct nfschan *np = &nfschan[minor(dev)];
	int error;

	if (np->n_state == NS_TAKEN)
		return (uiomove(NFSDATA(np->n_msg), np->n_msg->nm_count, uio));
	while (np->n_state != NS_ASKED) {
		if ((np->n_flags & N_MOUNT) == 0)
			return (0);
		error = tsleep((caddr_t)&np->n_state, PSOCK|PCATCH, 0);
		if (error)
			return (error);
	}
	np->n_state = NS_TAKEN;
	return (uiomove(np->n_msg, sizeof (struct nfsmsg), uio));
}

/* A reply, or before the mount what nfsmount wants. */
/*ARGSUSED*/
nfswrite(dev, uio, flag)
	dev_t dev;
	register struct uio *uio;
	int flag;
{
	register struct nfschan *np = &nfschan[minor(dev)];
	int error;

	if (uio->uio_resid < sizeof (struct nfsmsg) || uio->uio_resid > NFSMEM)
		return (EINVAL);
	if (np->n_state != NS_TAKEN && (np->n_flags & N_MOUNT))
		return (EINVAL);
	if (error = uiomove(np->n_msg, uio->uio_resid, uio))
		return (error);
	if (np->n_flags & N_GONE) {
		np->n_state = NS_IDLE;
		nfsunlock(np);
	} else if (np->n_state == NS_TAKEN) {
		np->n_state = NS_DONE;
		wakeup((caddr_t)np);
	}
	return (0);
}

/*ARGSUSED*/
nfsioctl(dev, cmd, data, flag)
	dev_t dev;
	u_int cmd;
	caddr_t data;
	int flag;
{
	register struct inode *ip;
	register struct nfsheld *nh;

	if (cmd != NFSIOCHELD)
		return (ENOTTY);
	nh = (struct nfsheld *)data;
	bzero(nh, sizeof (*nh));
	for (ip = inode; ip < inodeNINODE; ip++)
		if (ip->i_dev == dev && ip->i_number <= NFS_MAXFILE)
			nh->nh_bits[ip->i_number >> 3] |=
			    1 << (ip->i_number & 7);
	return (0);
}
#endif

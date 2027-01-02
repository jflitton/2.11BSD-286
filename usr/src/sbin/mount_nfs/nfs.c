/*
 * mount_nfs: the kernel's requests (nfs(4)), and what they need of the
 * server (NFS version 3, RFC 1813).
 *
 * How long attributes are believed, the other name that a removed file
 * gets while it is in use, and that data is written first and committed
 * to the server's disk later, are as in 4.4BSD's NFS client.
 */
#include "mount_nfs.h"
#include <sys/dir.h>
#include <sys/fs.h>
#include <sys/ioctl.h>
#include <sys/time.h>
#include <syslog.h>

/*
 * The files the kernel has, and those it may ask for again.  A file's
 * number is ROOTINO for files[0], the mounted directory, and so on.  The
 * kernel has fewer inodes than this, so there is always one to reuse.
 */
#define	NFILES	100
#define	NAMEC	24			/* longer names are not remembered */

struct file {
	char	f_fh[FHSIZE];		/* the server's handle, */
	u_char	f_fhlen;		/* 0: this entry is free */
	u_char	f_flags;
	u_short	f_hash;			/* of the handle */
	struct	nfsattr f_attr;
	u_long	f_mnsec;		/* na_mtime's nanoseconds */
	time_t	f_time;			/* when f_attr came, 0: too long ago */
	u_long	f_used;			/* when used last, for reuse */
	u_char	f_who;			/* whose access is in f_access */
	u_char	f_access;		/* NFS's bits */
	u_char	f_dir;			/* in this directory, 0: not known */
	char	f_name[NAMEC];		/* the file has this name */
	off_t	f_next;			/* where a sequential read goes on */
	short	f_error;		/* data could not be written */
} files[NFILES];

/* f_flags */
#define	F_ATTR	0x01			/* f_attr has been filled in */
#define	F_ACCESS 0x02			/* f_access too */
#define	F_SILLY	0x04			/* removed, and still in use */
#define	F_BIG	0x08			/* longer than na_size can say */

#define	MAXSIZE	0x7fffffffL

#define	TAG(f)	((int)((f) - files) + ROOTINO)
#define	FILE(t)	(&files[(t) - ROOTINO])
#define	ISDIR(f) (((f)->f_attr.na_mode & S_IFMT) == S_IFDIR)
#define	ISREG(f) (((f)->f_attr.na_mode & S_IFMT) == S_IFREG)

/* Blocks of files' data, and of directories as 2.11BSD has them */
#define	NBLKS	3

struct blk {
	u_char	b_state;
	u_char	b_file;			/* of this file, */
	u_char	b_age;			/* ticks since it was written here */
	u_char	b_old;			/* the directory has changed since */
	u_char	b_eof;			/* and ends with this block */
	off_t	b_off;			/* at this offset */
	u_short	b_lo, b_hi;		/* this part is here */
	u_short	b_dlo, b_dhi;		/* and the server needs this part */
	u_long	b_used;
	u_long	b_verf[2];		/* changes when the server restarts */
	struct	cred b_cred;		/* who wrote it */
	char	*b_data;
} blks[NBLKS];

/* b_state */
#define	B_FREE	0
#define	B_CLEAN	1			/* the server has the same */
#define	B_DIRTY	2			/* written here, not sent */
#define	B_SENT	3			/* sent, maybe not on its disk yet */

/* A call whose reply nobody waits for yet: a read ahead, or a write */
static	struct blk *pend;
static	int pendproc;

/* Where in a directory to go on: the server's cookie for an offset */
#define	NCOOKIES 20
struct cookie {
	u_char	k_dir;			/* 0: free */
	off_t	k_off;
	u_long	k_cookie[2];
	u_long	k_verf[2];
	u_long	k_used;
} cookies[NCOOKIES];

/* Files that were removed while in use */
#define	NSILLY	12
struct silly {
	u_char	s_file;			/* 0: free */
	u_char	s_dir;
	char	s_name[16];
	struct	cred s_cred;
} sillies[NSILLY];

/* The users that f_who stands for */
#define	NWHO	10
struct	cred whos[NWHO];

struct	nfsmsg msg;
struct	cred rootcred;
static	struct cred cred;		/* who made this request */
int	dev;
static	u_long clock;			/* counts uses, for reuse */
static	u_short rsize = NFS_BSIZE, wsize = NFS_BSIZE;

/* Attributes are believed for this long, or a tenth of the file's age */
#define	MINTIMO	5
#define	MAXTIMO	60

#define	DIRTYAGE (30 / TICK)		/* ticks until data is sent anyway */

/* ACCESS's bits */
#define	A_READ	0x01
#define	A_LOOKUP 0x02
#define	A_MODIFY 0x04
#define	A_EXTEND 0x08
#define	A_DELETE 0x10
#define	A_EXECUTE 0x20

struct	blk *findblk();

char	*malloc();

/*
 * The server's errors are 4.3BSD's errno, those that RFC 1813 lists.  From
 * 10001 on they are its own.
 */
static
errof(l)
	long l;
{
	static char errs[] = { EPERM, ENOENT, EIO, ENXIO, EACCES, EEXIST,
	    EXDEV, ENODEV, ENOTDIR, EISDIR, EINVAL, EFBIG, ENOSPC, EROFS,
	    EMLINK, ENAMETOOLONG, ENOTEMPTY, EDQUOT, ESTALE, EREMOTE, 0 };

	if (l == 0 || l > 0 && l < 100 && index(errs, (int)l))
		return ((int)l);
	if (l == 10001)				/* bad handle */
		return (ESTALE);
	if (l == 10003)				/* bad cookie */
		return (EINVAL);
	if (l == 10004 || l == 10007)		/* not supported, bad type */
		return (EOPNOTSUPP);
	return (EIO);
}

static
call(proc, cr)
	int proc;
	struct cred *cr;
{
	finish();
	rpcbegin(NFS_PROG, NFS_VERS, proc, cr);
}

static
putfh(f)
	register struct file *f;
{
	putdata(f->f_fh, f->f_fhlen);
}

static
putname(p)
	char *p;
{
	putdata(p, strlen(p));
}

/*
 * Wait for the reply's results.  Returns the call's error.  A server that
 * has to fetch the file from a tape first wants to be asked again later.
 */
static
await(bulk, max, bulkskip)
	char *bulk;
	u_short max;
	int bulkskip;
{
	register int error;
	long status;

	for (;;) {
		if (error = rpcwait(bulk, max, bulkskip)) {
			ip = 0;
			return (error);
		}
		status = getl();
		if (bad)
			return (EIO);
		if (status != 10008)
			return (errof(status));
		nap(TICK);
		rpcagain();
	}
}

static
docall()
{
	rpcstart();
	return (await((char *)0, 0, 0));
}

/* A 64-bit file number in 16 bits, without those that mean something */
static ino_t
inum(hi, lo)
	u_long hi, lo;
{
	register u_short n;

	lo ^= hi;
	n = (u_short)lo ^ (u_short)(lo >> 16);
	return (n < 3 ? n + 3 : n);
}

/* And a 32-bit user or group.  No other one may become root. */
static u_short
id16(l)
	u_long l;
{
	u_short hi = l >> 16;

	return (hi == 0 || hi == 0xffff ? (u_short)l : 65534);
}

/* Forget a file's data, if the server has it too. */
static
dropclean(f)
	struct file *f;
{
	register struct blk *b;

	for (b = blks; b < &blks[NBLKS]; b++)
		if (b->b_file == TAG(f) && b->b_state == B_CLEAN && b != pend)
			b->b_state = B_FREE;
}

static
forgetnames(tag)
	int tag;
{
	register struct file *f;

	for (f = files; f < &files[NFILES]; f++)
		if (f->f_dir == tag)
			f->f_dir = 0;
}

/* The directory's listing is not what it was.  Who reads it goes on. */
static
oldlist(f)
	struct file *f;
{
	register struct blk *b;

	for (b = blks; b < &blks[NBLKS]; b++)
		if (b->b_file == TAG(f))
			b->b_old = 1;
}

/* A file's size includes what was written here and is not there yet. */
static
fixsize(f)
	register struct file *f;
{
	register struct blk *b;

	for (b = blks; b < &blks[NBLKS]; b++)
		if (b->b_file == TAG(f) && b->b_state == B_DIRTY &&
		    b->b_off + b->b_dhi > f->f_attr.na_size)
			f->f_attr.na_size = b->b_off + b->b_dhi;
}

/*
 * Attributes of f come next in the results.  If the file has changed since
 * the last ones, and not by us, what is remembered of it is wrong.
 */
static
getattrs(f, ours)
	register struct file *f;
	int ours;
{
	static u_short types[] = { S_IFREG, S_IFREG, S_IFDIR, S_IFBLK,
	    S_IFCHR, S_IFLNK, S_IFSOCK, S_IFIFO };
	register struct nfsattr *na = &f->f_attr;
	struct nfsattr old;
	u_long l, hi, nsec;
	int changed;

	old = *na;
	na->na_file = TAG(f);
	l = getl();
	na->na_mode = types[(int)l & 7];
	na->na_mode |= (u_short)getl() & 07777;
	l = getl();
	na->na_nlink = l > 32767 ? 32767 : l;
	na->na_uid = id16(getl());
	na->na_gid = id16(getl());
	hi = getl();
	na->na_size = getl();
	f->f_flags &= ~F_BIG;
	if (hi || na->na_size < 0) {
		na->na_size = MAXSIZE;
		f->f_flags |= F_BIG;
	}
	(void) getl();				/* space used */
	(void) getl();
	l = getl();
	na->na_rdev = makedev((int)l, (int)getl());
	(void) getl();				/* file system */
	(void) getl();
	hi = getl();
	na->na_ino = inum(hi, getl());
	na->na_atime = getl();
	(void) getl();
	na->na_mtime = getl();
	nsec = getl();
	na->na_ctime = getl();
	(void) getl();
	if (bad) {
		*na = old;
		f->f_time = 0;
		return;
	}
	if (f->f_flags & F_ATTR) {
		if (na->na_ctime != old.na_ctime || na->na_uid != old.na_uid ||
		    na->na_mode != old.na_mode)
			f->f_flags &= ~F_ACCESS;
		changed = na->na_mtime != old.na_mtime || nsec != f->f_mnsec ||
		    na->na_size != old.na_size;
		if (changed && ISDIR(f)) {
			oldlist(f);
			if (!ours)
				forgetnames(TAG(f));
		} else if (changed && !ours)
			dropclean(f);
	}
	f->f_mnsec = nsec;
	f->f_flags |= F_ATTR;
	f->f_time = msg.nm_time;
	fixsize(f);
}

/* The same, if the server gave them. */
static
postattrs(f, ours)
	register struct file *f;
	int ours;
{
	if (ip == 0)
		return;
	if (getl())
		getattrs(f, ours);
	else
		f->f_time = 0;
}

/*
 * What a call that changes f says about it.  When f was last changed
 * before the call tells whether somebody else has changed it too.
 */
static
wcc(f)
	register struct file *f;
{
	int ours = 0;
	u_long t;

	if (ip == 0)
		return;
	if (getl()) {
		(void) getl();			/* size */
		(void) getl();
		t = getl();
		ours = t == f->f_attr.na_mtime && getl() == f->f_mnsec;
		if (t != f->f_attr.na_mtime)
			(void) getl();
		(void) getl();			/* ctime */
		(void) getl();
	}
	postattrs(f, ours);
	if (ISDIR(f))			/* maybe within the same second */
		oldlist(f);
}

static
fresh(f)
	register struct file *f;
{
	long timo;

	if (f->f_time == 0)
		return (0);
	timo = (msg.nm_time - f->f_attr.na_mtime) / 10;
	if (timo < MINTIMO)
		timo = MINTIMO;
	if (timo > MAXTIMO)
		timo = MAXTIMO;
	return (msg.nm_time - f->f_time < timo);
}

/* The server says that the file is no more, or has another handle. */
static
stale(f)
	register struct file *f;
{
	f->f_time = 0;
	f->f_dir = 0;
	dropclean(f);
}

getattr(f)
	register struct file *f;
{
	register int error;

	if (fresh(f))
		return (0);
	call(P_GETATTR, &cred);
	putfh(f);
	if ((error = docall()) == 0) {
		getattrs(f, 0);
		if (bad)
			error = EIO;
	} else if (error == ESTALE)
		stale(f);
	return (error);
}

/*
 * Take a file entry for a new handle.  It must be one that the kernel has
 * no inode for, and the one that has not been used for the longest time:
 * the kernel may not have made an inode yet for the last that it was told.
 */
static struct file *
newfile()
{
	register struct file *f, *oldest = 0;
	register struct silly *s;
	register struct blk *b;
	struct cookie *k;
	struct nfsheld held;
	int tag;

	for (f = files; f < &files[NFILES]; f++)
		if (f->f_fhlen == 0) {
			oldest = f;
			goto found;
		}
	finish();
	(void) ioctl(dev, NFSIOCHELD, (char *)&held);
	for (b = blks; b < &blks[NBLKS]; b++)
		if (b->b_state >= B_DIRTY)
			held.nh_bits[b->b_file >> 3] |= 1 << (b->b_file & 7);
	for (s = sillies; s < &sillies[NSILLY]; s++)
		if (s->s_file) {
			held.nh_bits[s->s_dir >> 3] |= 1 << (s->s_dir & 7);
			held.nh_bits[s->s_file >> 3] |= 1 << (s->s_file & 7);
		}
	for (f = files + 1; f < &files[NFILES]; f++) {
		tag = TAG(f);
		if ((held.nh_bits[tag >> 3] & 1 << (tag & 7)) == 0 &&
		    (oldest == 0 || f->f_used < oldest->f_used))
			oldest = f;
	}
	if ((f = oldest) == 0)
		return (0);
	tag = TAG(f);
	dropclean(f);
	forgetnames(tag);
	for (k = cookies; k < &cookies[NCOOKIES]; k++)
		if (k->k_dir == tag)
			k->k_dir = 0;
found:
	bzero((char *)f, sizeof (*f));
	return (f);
}

/* The file whose handle comes next in the results */
static struct file *
getfh()
{
	register struct file *f;
	register u_short *wp;
	register u_short n;
	u_short hash = 0;
	char fh[FHSIZE + 4];

	n = getl();
	if (bad || n == 0 || n > FHSIZE) {
		bad = 1;
		return (0);
	}
	wp = (u_short *)ip;
	skip(n);
	if (bad)
		return (0);
	bcopy((char *)wp, fh, n);
	for (wp = (u_short *)fh; wp < (u_short *)(fh + (n & ~1)); )
		hash = (hash << 3 | hash >> 13) ^ *wp++;
	for (f = files; f < &files[NFILES]; f++)
		if (f->f_hash == hash && f->f_fhlen == n &&
		    bcmp(f->f_fh, fh, n) == 0)
			goto found;
	if ((f = newfile()) == 0)
		return (0);
	bcopy(fh, f->f_fh, n);
	f->f_fhlen = n;
	f->f_hash = hash;
found:
	f->f_used = ++clock;
	return (f);
}

static
setname(f, dir, name)
	register struct file *f, *dir;
	char *name;
{
	f->f_dir = 0;
	if (strlen(name) < NAMEC && strcmp(name, "..") != 0) {
		strcpy(f->f_name, name);
		f->f_dir = TAG(dir);
	}
}

static struct file *
findname(dir, name)
	struct file *dir;
	register char *name;
{
	register struct file *f;
	register int tag = TAG(dir);

	if (name[0] == '.' && name[1] == '.' && name[2] == '\0')
		return (dir->f_dir ? FILE(dir->f_dir) : 0);
	for (f = files; f < &files[NFILES]; f++)
		if (f->f_dir == tag && f->f_name[0] == name[0] &&
		    strcmp(f->f_name, name) == 0)
			return (f);
	return (0);
}

/* The name is gone, or another file's now. */
static
forgetname(dir, name)
	struct file *dir;
	char *name;
{
	register struct file *f;

	if (f = findname(dir, name))
		f->f_dir = 0;
}

/*
 * The number in whos of the user of this request, with all the groups.  A
 * new one takes the place of another, whose access is forgotten.
 */
static
getwho()
{
	static int next;
	register int i;
	register struct file *f;

	for (i = 0; i < NWHO; i++)
		if (bcmp((char *)&whos[i], (char *)&cred, sizeof (cred)) == 0)
			return (i);
	i = next;
	next = (next + 1) % NWHO;
	whos[i] = cred;
	for (f = files; f < &files[NFILES]; f++)
		if (f->f_who == i)
			f->f_flags &= ~F_ACCESS;
	return (i);
}

/*
 * May the user of this request do what bits says?  The server is asked
 * about everything at once, and the answer is good as long as the
 * attributes are.
 */
static
mayuse(f, bits)
	register struct file *f;
	int bits;
{
	register int error, who;

	who = getwho();
	if ((f->f_flags & F_ACCESS) == 0 || f->f_who != who || !fresh(f)) {
		call(P_ACCESS, &cred);
		putfh(f);
		putl(0x3fL);
		error = docall();
		postattrs(f, 0);
		if (error == 0) {
			f->f_access = getl();
			if (bad)
				error = EIO;
		}
		if (error) {
			if (error == ESTALE)
				stale(f);
			return (error);
		}
		f->f_who = who;
		f->f_flags |= F_ACCESS;
	}
	return ((f->f_access & bits) == bits ? 0 : EACCES);
}

/* Find a name in a directory. */
static
lookup(dir, name, fp)
	register struct file *dir;
	char *name;
	struct file **fp;
{
	register struct file *f;
	int error;

	if (findname(dir, name) && getattr(dir) == 0 &&
	    (f = findname(dir, name))) {
		/* the kernel leaves it to us who may search */
		if (error = mayuse(dir, A_LOOKUP))
			return (error);
		if (getattr(f) == 0) {
			f->f_used = ++clock;
			*fp = f;
			return (0);
		}
	}
	call(P_LOOKUP, &cred);
	putfh(dir);
	putname(name);
	if (error = docall()) {
		postattrs(dir, 0);
		if (error == ESTALE)
			stale(dir);
		else if (error == ENOENT)
			forgetname(dir, name);
		return (error);
	}
	f = getfh();
	if (bad)
		return (EIO);
	if (f == 0)
		return (ENFILE);
	*fp = f;
	postattrs(f, 0);
	postattrs(dir, 0);
	forgetname(dir, name);
	if (dir->f_time)
		setname(f, dir, name);
	return (getattr(f));
}

/*
 * Blocks.
 */

/* The reply to the call that nobody waited for */
finish()
{
	register struct blk *b = pend;
	register struct file *f;
	register int error;
	u_long how;
	u_short n;

	if (b == 0)
		return;
	f = FILE(b->b_file);
	if (pendproc == P_READ) {
		error = await(b->b_data, NFS_BSIZE, 12);
		pend = 0;
		b->b_state = B_CLEAN;
		postattrs(f, 0);	/* may drop it, if the file changed */
		n = error ? 0 : getl();
		b->b_lo = 0;
		b->b_hi = n < bulkcnt ? n : bulkcnt;
		if (error || bad || n < rsize &&
		    b->b_off + n < f->f_attr.na_size)
			b->b_state = B_FREE;
		return;
	}
	error = await((char *)0, 0, 0);
	n = odlen;
	wcc(f);
	pend = 0;
	if (error == 0) {
		how = getl();
		if (bad || how == 0)
			error = EIO;
	}
	if (error) {
		if (error == ESTALE)
			stale(f);
		f->f_error = error;
		b->b_state = B_FREE;
		return;
	}
	n -= how < n ? (u_short)how : n;	/* what it did not write */
	how = getl();
	b->b_verf[0] = getl();
	b->b_verf[1] = getl();
	if (how) {				/* it is on the disk */
		b->b_dlo += odlen - n;
		if (b->b_dlo >= b->b_dhi)
			b->b_state = B_CLEAN;
	} else if (n == 0)
		b->b_state = B_SENT;
	/* else all of it is written again, for the disk */
}

/*
 * Send what was written in a block, and do not wait.  If all is set the
 * server is to put it on its disk before it replies.
 */
static
sendblk(b, disk)
	register struct blk *b;
	int disk;
{
	register u_short n = b->b_dhi - b->b_dlo;

	call(P_WRITE, &b->b_cred);
	if (n > wsize) {
		n = wsize;
		disk = 1;
	}
	putfh(FILE(b->b_file));
	putl(0L);
	putl((u_long)(b->b_off + b->b_dlo));
	putl((u_long)n);
	putl(disk ? 2L : 0L);
	putl((u_long)n);
	odata = b->b_data + b->b_dlo;
	odlen = n;
	pend = b;
	pendproc = P_WRITE;
	rpcstart();
}

/* The same, and wait.  Again until everything is there. */
static
writeblk(b, disk)
	register struct blk *b;
	int disk;
{
	if (b == pend)
		finish();
	while (b->b_state == B_DIRTY) {
		sendblk(b, disk);
		finish();
		disk = 1;
	}
}

/*
 * Have the server put on its disk what was sent of a file.  If it has
 * restarted, it may have lost that, and it is sent again.
 */
static
commit(f)
	register struct file *f;
{
	register struct blk *b;
	register int error;
	u_long verf[2];

	finish();
	for (b = blks; b < &blks[NBLKS]; b++)
		if (b->b_file == TAG(f) && b->b_state == B_SENT)
			break;
	if (b == &blks[NBLKS])
		return;
	call(P_COMMIT, &b->b_cred);
	putfh(f);
	putl(0L);			/* all of it */
	putl(0L);
	putl(0L);
	error = docall();
	wcc(f);
	if (error == 0) {
		verf[0] = getl();
		verf[1] = getl();
		if (bad)
			error = EIO;
	}
	if (error)
		f->f_error = error;
	for (b = blks; b < &blks[NBLKS]; b++) {
		if (b->b_file != TAG(f) || b->b_state != B_SENT)
			continue;
		if (error)
			b->b_state = B_FREE;
		else if (b->b_verf[0] == verf[0] && b->b_verf[1] == verf[1])
			b->b_state = B_CLEAN;
		else {
			b->b_state = B_DIRTY;
			writeblk(b, 1);
		}
	}
}

/* Everything written to a file must be on the server's disk. */
static
flush(f)
	register struct file *f;
{
	register struct blk *b;
	register int n = 0;
	int error;

	finish();
	for (b = blks; b < &blks[NBLKS]; b++)
		if (b->b_file == TAG(f) && b->b_state >= B_DIRTY)
			n++;
	if (n) {
		for (b = blks; b < &blks[NBLKS]; b++)
			if (b->b_file == TAG(f) && b->b_state == B_DIRTY)
				writeblk(b, n == 1);
		commit(f);
	}
	error = f->f_error;
	f->f_error = 0;
	return (error);
}

/* The block that has the byte at off, if it is here */
struct blk *
findblk(f, off)
	struct file *f;
	off_t off;
{
	register struct blk *b;
	register int tag = TAG(f);

	for (b = blks; b < &blks[NBLKS]; b++)
		if (b->b_file == tag && b->b_state != B_FREE &&
		    off >= b->b_off && off < b->b_off + NFS_BSIZE) {
			if (b == pend) {
				finish();
				return (findblk(f, off));
			}
			b->b_used = ++clock;
			return (b);
		}
	return (0);
}

/*
 * A block to use for something else.  With idle set, only one that the
 * server need not be asked for.
 */
static struct blk *
newblk(f, off, idle)
	struct file *f;
	off_t off;
	int idle;
{
	register struct blk *b, *best;
	register struct file *bf;

	finish();
	for (;;) {
		best = 0;
		for (b = blks; b < &blks[NBLKS]; b++) {
			if (b->b_state == B_FREE) {
				best = b;
				break;
			}
			if (b->b_state == B_CLEAN &&
			    (best == 0 || b->b_used < best->b_used))
				best = b;
		}
		if (best || idle)
			break;
		for (b = blks; b < &blks[NBLKS]; b++)
			if (b->b_state == B_SENT)
				best = b;
		if (best)
			commit(FILE(best->b_file));
		else {
			for (best = b = blks; b < &blks[NBLKS]; b++)
				if (b->b_used < best->b_used)
					best = b;
			writeblk(best, 1);
		}
	}
	if (b = best) {
		b->b_state = B_FREE;
		b->b_file = TAG(f);
		b->b_off = off;
		b->b_lo = b->b_hi = 0;
		b->b_old = 0;
		b->b_used = ++clock;
	}
	return (b);
}

static
sendread(b, done)
	register struct blk *b;
	u_short done;
{
	u_short n = NFS_BSIZE - done;

	rpcbegin(NFS_PROG, NFS_VERS, P_READ, &cred);
	putfh(FILE(b->b_file));
	putl(0L);
	putl((u_long)(b->b_off + done));
	putl((u_long)(n < rsize ? n : rsize));
	rpcstart();
}

/*
 * Read a block of a file, or what a symbolic link names.
 */
static
readblk(f, off, bp)
	register struct file *f;
	off_t off;
	struct blk **bp;
{
	register struct blk *b;
	register u_short n;
	int error, eof;
	long rest;

	off &= ~(off_t)(NFS_BSIZE - 1);
	if ((b = findblk(f, off)) && b->b_state == B_CLEAN && !fresh(f)) {
		if (error = getattr(f))
			return (error);
		b = findblk(f, off);
	}
	if (b) {
		rest = f->f_attr.na_size - off;
		if (b->b_lo == 0 && (b->b_hi >= rest || b->b_hi == NFS_BSIZE)) {
			*bp = b;
			return (0);
		}
		/* only part of it was written here */
		if (b->b_state != B_CLEAN && (error = flush(f)))
			return (error);
		b->b_state = B_FREE;
	}
	b = newblk(f, off, 0);
	if (ISREG(f)) {
		for (eof = 0; !eof && b->b_hi < NFS_BSIZE; b->b_hi += n) {
			sendread(b, b->b_hi);
			error = await(b->b_data + b->b_hi,
			    NFS_BSIZE - b->b_hi, 12);
			postattrs(f, 0);
			if (error)
				break;
			n = getl();
			eof = getl() != 0;
			if (n > bulkcnt)
				n = bulkcnt;
			if (n == 0)
				break;
		}
		/* data that was written here beyond the server's end */
		rest = f->f_attr.na_size - off;
		if (rest > NFS_BSIZE)
			rest = NFS_BSIZE;
		if (error == 0 && rest > b->b_hi) {
			bzero(b->b_data + b->b_hi, (int)rest - b->b_hi);
			b->b_hi = rest;
		}
	} else {
		call(P_READLINK, &cred);
		putfh(f);
		rpcstart();
		error = await(b->b_data, NFS_BSIZE, 4);
		postattrs(f, 0);
		if (error == 0) {
			rest = getl();
			if (bad || rest < 0)
				error = EIO;
			b->b_hi = rest < bulkcnt ? rest : bulkcnt;
		}
	}
	if (error) {
		if (error == ESTALE)
			stale(f);
		return (error);
	}
	b->b_state = B_CLEAN;
	*bp = b;
	return (0);
}

/* After a sequential read, ask for the block that is likely next. */
static
readahead(f, off)
	register struct file *f;
	off_t off;
{
	register struct blk *b;

	if (pend || !ISREG(f) || rsize < NFS_BSIZE || off < 0 ||
	    off >= f->f_attr.na_size || findblk(f, off) ||
	    (b = newblk(f, off, 1)) == 0)
		return;
	sendread(b, 0);
	b->b_state = B_CLEAN;
	pend = b;
	pendproc = P_READ;
}

/* Data for a file, which is still in the kernel */
static
dowrite(f)
	register struct file *f;
{
	register struct blk *b;
	register u_short on, end;
	off_t off;
	int error;

	on = (u_short)msg.nm_offset & NFS_BSIZE - 1;
	off = msg.nm_offset - on;
	end = on + msg.nm_count;
	if (end > NFS_BSIZE || off < 0)
		return (EFBIG);
	b = findblk(f, off);
	if (b && b->b_state == B_CLEAN && !fresh(f)) {
		(void) getattr(f);
		b = findblk(f, off);
	}
	if (b && (on > b->b_hi || end < b->b_lo)) {
		/* not next to what is there */
		if (b->b_state == B_DIRTY)
			writeblk(b, 1);
		if (b->b_state == B_SENT)
			commit(f);
		b->b_state = B_FREE;
		b = 0;
	}
	if (b == 0) {
		b = newblk(f, off, 0);
		b->b_lo = on;
		b->b_hi = end;
	}
	if (error = f->f_error) {	/* of a block before this one */
		f->f_error = 0;
		return (error);
	}
	if (read(dev, b->b_data + on, msg.nm_count) != msg.nm_count) {
		if (b->b_state <= B_CLEAN)
			b->b_state = B_FREE;
		return (EIO);
	}
	if (b->b_state <= B_CLEAN) {
		b->b_dlo = on;
		b->b_dhi = end;
	} else {
		if (on < b->b_dlo)
			b->b_dlo = on;
		if (end > b->b_dhi)
			b->b_dhi = end;
	}
	if (on < b->b_lo)
		b->b_lo = on;
	if (end > b->b_hi)
		b->b_hi = end;
	if (b->b_state != B_DIRTY)
		b->b_age = 0;
	b->b_state = B_DIRTY;
	b->b_cred = cred;
	fixsize(f);
	if (b->b_dhi == NFS_BSIZE)
		sendblk(b, 0);
	else
		timer(1);
	return (0);
}

/*
 * Every TICK seconds while there is something to write or a reply to wait
 * for, when the kernel has no request.
 */
tick()
{
	register struct blk *b;
	register struct file *f;
	register int error;
	static int idle;

	msg.nm_time = time((long *)0);
	finish();
	for (b = blks; b < &blks[NBLKS]; b++)
		if (b->b_state >= B_DIRTY) {
			idle = 0;
			if (++b->b_age >= DIRTYAGE) {
				f = FILE(b->b_file);
				error = flush(f);
				f->f_error = error;
			}
		}
	if (++idle > 2) {
		idle = 0;
		timer(0);
	}
}

/*
 * Directories.
 */

static struct cookie *
setcookie(dir, off, p, verf)
	int dir;
	off_t off;
	u_long *p, *verf;
{
	register struct cookie *k, *best = 0;

	for (k = cookies; k < &cookies[NCOOKIES]; k++) {
		if (k->k_dir == dir && k->k_off == off) {
			best = k;
			break;
		}
		if (best == 0 || best->k_dir &&
		    (k->k_dir == 0 || k->k_used < best->k_used))
			best = k;
	}
	k = best;
	k->k_dir = dir;
	k->k_off = off;
	k->k_cookie[0] = p[0];
	k->k_cookie[1] = p[1];
	k->k_verf[0] = verf[0];
	k->k_verf[1] = verf[1];
	k->k_used = ++clock;
	return (k);
}

/*
 * Turn n bytes of the server's list into 2.11BSD's directory entries, in
 * the same place, where they need less room.  In each DIRBLKSIZ bytes the
 * entries fill all of it, and the last one has the rest.  The list may
 * end in the middle of that.  Then those entries are left for the next
 * time, so that an offset in the directory always stands for the same
 * entry.  The next time begins after the cookie in last.  Returns whether
 * this is the end of the directory.
 */
static
convert(b, n, last)
	register struct blk *b;
	u_short n;
	u_long last[2];
{
	register struct direct *dp = 0;
	register u_long *p = (u_long *)b->b_data;
	char *end = b->b_data + n, *q;
	u_short start = 0, pos = 0, len, size;
	u_long first[2], ck[2];
	ino_t ino;
	int eof = 0;
	char name[MAXNAMLEN + 1];

	for (;;) {
		if ((char *)(p + 2) > end)
			break;
		if (*p++ == 0) {
			eof = *p != 0;
			break;
		}
		if ((char *)(p + 3) > end || ntohl(p[2]) > 1024)
			break;
		ino = inum(ntohl(p[0]), ntohl(p[1]));
		len = ntohl(p[2]);
		q = (char *)(p + 3);
		p = (u_long *)(q + (len + 3 & ~3));
		if ((char *)(p + 2) > end)
			break;
		ck[0] = ntohl(p[0]);
		ck[1] = ntohl(p[1]);
		p += 2;
		/* no program could open such a file */
		if (len == 0 || len > MAXNAMLEN)
			goto next;
		bcopy(q, name, len);
		name[len] = '\0';
		if (strlen(name) != len || index(name, '/'))
			goto next;
		size = sizeof (struct direct) - (MAXNAMLEN + 1) + len + 1 + 3
		    & ~3;
		if (pos + size > start + DIRBLKSIZ) {
			dp->d_reclen += start + DIRBLKSIZ - pos;
			start += DIRBLKSIZ;
			pos = start;
		}
		dp = (struct direct *)(b->b_data + pos);
		if ((char *)dp + size > (char *)p)
			break;
		if (pos == start) {
			first[0] = last[0];
			first[1] = last[1];
		}
		dp->d_ino = ino;
		dp->d_reclen = size;
		dp->d_namlen = len;
		bcopy(name, dp->d_name, len + 1);
		pos += size;
next:
		last[0] = ck[0];
		last[1] = ck[1];
	}
	if (pos > start) {
		if (eof || start == 0) {
			dp->d_reclen += start + DIRBLKSIZ - pos;
			start += DIRBLKSIZ;
		} else {
			last[0] = first[0];
			last[1] = first[1];
		}
	}
	b->b_lo = 0;
	b->b_hi = start;
	return (eof);
}

/* The cookies for a directory's offsets are of no use any more. */
static
forgetcookies(dir)
	register int dir;
{
	register struct cookie *k;

	for (k = cookies; k < &cookies[NCOOKIES]; k++)
		if (k->k_dir == dir)
			k->k_dir = 0;
}

/*
 * Get the block with a directory's entries at off, which is a multiple of
 * DIRBLKSIZ.  No block is the directory's end.  A process that reads a
 * directory and removes its files is given what was there when it began,
 * as long as that is here.
 */
static
readdirblk(f, off, bp)
	struct file *f;
	off_t off;
	struct blk **bp;
{
	register struct blk *b;
	register struct cookie *k, *from;
	u_long ck[2], verf[2], old0, old1;
	off_t start;
	int tag = TAG(f);
	int error, eof, tries = 0;

	*bp = 0;
	if (off == 0 && !fresh(f) && (error = getattr(f)))
		return (error);
	for (b = blks; b < &blks[NBLKS]; b++) {
		if (b->b_file != tag || b->b_state != B_CLEAN)
			continue;
		if (off == 0 && b->b_old) {
			b->b_state = B_FREE;
			forgetcookies(tag);
			continue;
		}
		if (off >= b->b_off && off < b->b_off + b->b_hi) {
			b->b_used = ++clock;
			*bp = b;
			return (0);
		}
		if (b->b_eof && off >= b->b_off + b->b_hi)
			return (0);
	}
again:
	from = 0;
	for (k = cookies; k < &cookies[NCOOKIES]; k++)
		if (k->k_dir == tag && k->k_off <= off &&
		    (from == 0 || k->k_off > from->k_off))
			from = k;
	start = 0;
	ck[0] = ck[1] = verf[0] = verf[1] = 0;
	if (from) {
		from->k_used = ++clock;
		start = from->k_off;
		ck[0] = from->k_cookie[0];
		ck[1] = from->k_cookie[1];
		verf[0] = from->k_verf[0];
		verf[1] = from->k_verf[1];
	}
	for (;;) {
		b = newblk(f, start, 0);
		call(P_READDIR, &cred);
		putfh(f);
		putl(ck[0]);
		putl(ck[1]);
		putl(verf[0]);
		putl(verf[1]);
		putl((u_long)NFS_BSIZE);
		rpcstart();
		error = await(b->b_data, NFS_BSIZE, 8);
		postattrs(f, 0);
		if (error == EINVAL && from && tries++ == 0) {
			forgetcookies(tag);
			goto again;
		}
		if (error) {
			if (error == ESTALE)
				stale(f);
			return (error);
		}
		verf[0] = getl();
		verf[1] = getl();
		if (bad)
			return (EIO);
		old0 = ck[0];
		old1 = ck[1];
		eof = convert(b, bulkcnt, ck);
		if (b->b_hi) {
			b->b_state = B_CLEAN;
			b->b_old = 0;
			b->b_eof = eof;
			if (!eof)
				setcookie(tag, start + b->b_hi, ck, verf);
			if (off < start + b->b_hi) {
				*bp = b;
				return (0);
			}
		}
		if (eof)
			return (0);
		if (ck[0] == old0 && ck[1] == old1)
			return (EIO);
		start += b->b_hi;
	}
}

/*
 * Requests that change files and directories.
 */

/* Attributes to set.  Those the flags do not name are left alone. */
static
putsattr(flags)
	register int flags;
{
	register struct nfsattr *na = &msg.nm_attr;

	putl(flags & NMF_MODE ? 1L : 0L);
	if (flags & NMF_MODE)
		putl((u_long)(na->na_mode & 07777));
	putl(flags & NMF_UID ? 1L : 0L);
	if (flags & NMF_UID)
		putl((u_long)(u_short)na->na_uid);
	putl(flags & NMF_GID ? 1L : 0L);
	if (flags & NMF_GID)
		putl((u_long)(u_short)na->na_gid);
	putl(flags & NMF_SIZE ? 1L : 0L);
	if (flags & NMF_SIZE) {
		putl(0L);
		putl((u_long)na->na_size);
	}
	putl(flags & NMF_NOW ? 1L : flags & NMF_ATIME ? 2L : 0L);
	if (flags & NMF_ATIME) {
		putl((u_long)na->na_atime);
		putl(0L);
	}
	putl(flags & NMF_NOW ? 1L : flags & NMF_MTIME ? 2L : 0L);
	if (flags & NMF_MTIME) {
		putl((u_long)na->na_mtime);
		putl(0L);
	}
}

static
dosetattr(f)
	register struct file *f;
{
	int error;

	if (error = flush(f))
		return (error);
	call(P_SETATTR, &cred);
	putfh(f);
	putsattr((int)msg.nm_flags);
	putl(0L);			/* whatever its ctime is */
	error = docall();
	if (msg.nm_flags & NMF_SIZE)
		dropclean(f);
	wcc(f);
	if (error == ESTALE)
		stale(f);
	return (error ? error : getattr(f));
}

static
docreate(dir, fp)
	register struct file *dir;
	struct file **fp;
{
	register struct file *f;
	int error, proc, type;
	char path[MAXPATHLEN];

	type = 0;
	switch (msg.nm_mode & S_IFMT) {
	case S_IFREG:
		proc = P_CREATE;
		break;
	case S_IFDIR:
		proc = P_MKDIR;
		break;
	case S_IFLNK:
		proc = P_SYMLINK;
		if (msg.nm_count > sizeof (path))
			return (ENAMETOOLONG);
		if (read(dev, path, (int)msg.nm_count) != msg.nm_count)
			return (EIO);
		break;
	case S_IFBLK:
		proc = P_MKNOD;
		type = 3;
		break;
	case S_IFCHR:
		proc = P_MKNOD;
		type = 4;
		break;
	case S_IFSOCK:
		proc = P_MKNOD;
		type = 6;
		break;
	default:
		return (EINVAL);
	}
	call(proc, &cred);
	putfh(dir);
	putname(msg.nm_name);
	if (proc == P_CREATE)
		putl(1L);			/* it must not exist */
	if (proc == P_MKNOD)
		putl((u_long)type);
	msg.nm_attr.na_mode = msg.nm_mode;
	putsattr(NMF_MODE);
	if (proc == P_SYMLINK)
		putdata(path, msg.nm_count);
	if (type == 3 || type == 4) {
		putl((u_long)major(msg.nm_attr.na_rdev));
		putl((u_long)minor(msg.nm_attr.na_rdev));
	}
	if (error = docall()) {
		wcc(dir);
		if (error == EEXIST && resent)
			return (lookup(dir, msg.nm_name, fp));
		if (error == ESTALE)
			stale(dir);
		return (error);
	}
	f = getl() ? getfh() : 0;
	if (f)
		postattrs(f, 0);
	else if (getl())
		skip(84);
	wcc(dir);
	forgetname(dir, msg.nm_name);
	if (f == 0)
		return (lookup(dir, msg.nm_name, fp));
	setname(f, dir, msg.nm_name);
	*fp = f;
	return (getattr(f));
}

/* Nobody will read what was written to it. */
static
discard(f)
	register struct file *f;
{
	register struct blk *b;

	finish();
	for (b = blks; b < &blks[NBLKS]; b++)
		if (b->b_file == TAG(f))
			b->b_state = B_FREE;
	f->f_error = 0;
}

static
renamefile(dir, name, dir2, name2)
	register struct file *dir, *dir2;
	char *name, *name2;
{
	register struct file *f;
	int error;

	call(P_RENAME, &cred);
	putfh(dir);
	putname(name);
	putfh(dir2);
	putname(name2);
	error = docall();
	wcc(dir);
	if (dir2 != dir)
		wcc(dir2);
	if (error == ENOENT && resent)
		error = 0;
	if (error == 0) {
		f = findname(dir, name);
		forgetname(dir2, name2);
		if (f)
			setname(f, dir2, name2);
	}
	return (error);
}

/*
 * A file that is to be removed while in use gets another name instead, and
 * is removed when the kernel says that it is not used any more.
 */
static
hide(f, dir, name)
	register struct file *f;
	struct file *dir;
	char *name;
{
	register struct silly *s;
	static u_short n;
	int error;
	char new[16];

	for (s = sillies; s->s_file; )
		if (++s == &sillies[NSILLY])
			return (EBUSY);
	do {
		(void) sprintf(new, ".nfs%x%x%x", getpid(), TAG(f), n++ & 0xfff);
		call(P_LOOKUP, &cred);
		putfh(dir);
		putname(new);
	} while ((error = docall()) == 0);
	if (error != ENOENT || (error = renamefile(dir, name, dir, new)))
		return (error);
	s->s_file = TAG(f);
	s->s_dir = TAG(dir);
	strcpy(s->s_name, new);
	s->s_cred = cred;
	f->f_flags |= F_SILLY;
	f->f_dir = 0;
	return (0);
}

static
unhide(s)
	register struct silly *s;
{
	register struct file *f = FILE(s->s_file);
	int error;

	discard(f);
	call(P_REMOVE, &s->s_cred);
	putfh(FILE(s->s_dir));
	putname(s->s_name);
	error = docall();
	wcc(FILE(s->s_dir));
	s->s_file = 0;
	f->f_flags &= ~F_SILLY;
	f->f_time = 0;
	f->f_used = 0;
	return (error == ENOENT ? 0 : error);
}

static
forget(f)
	struct file *f;
{
	register struct silly *s;

	for (s = sillies; s < &sillies[NSILLY]; s++)
		if (s->s_file == TAG(f))
			return (unhide(s));
	return (0);
}

static
doremove(dir)
	register struct file *dir;
{
	register struct file *f = msg.nm_over ? FILE(msg.nm_over) : 0;
	int error, isdir, inuse;

	isdir = (msg.nm_mode & S_IFMT) == S_IFDIR;
	inuse = msg.nm_flags & NMF_INUSE;
	msg.nm_flags = 0;
	if (f && inuse && !isdir) {
		if (f->f_flags & F_SILLY)
			return (EBUSY);
		if ((error = hide(f, dir, msg.nm_name)) == 0)
			msg.nm_flags = NMF_SILLY;
		return (error);
	}
	if (f && f->f_attr.na_nlink <= 1)
		discard(f);
	call(isdir ? P_RMDIR : P_REMOVE, &cred);
	putfh(dir);
	putname(msg.nm_name);
	error = docall();
	wcc(dir);
	if (error == 0 || error == ENOENT)
		forgetname(dir, msg.nm_name);
	if (error == ENOENT && resent)
		error = 0;
	if (error == 0 && f) {
		f->f_time = 0;
		if (isdir)
			forgetnames(TAG(f));
		if (isdir || f->f_attr.na_nlink <= 1)
			f->f_used = 0;
	}
	return (error);
}

/* The rename that needed the name did not work. */
static
giveback(f, dir, name)
	register struct file *f;
	struct file *dir;
	char *name;
{
	register struct silly *s;

	for (s = sillies; s < &sillies[NSILLY]; s++)
		if (s->s_file == TAG(f)) {
			if (renamefile(dir, s->s_name, dir, name) == 0) {
				s->s_file = 0;
				f->f_flags &= ~F_SILLY;
			}
			return;
		}
}

static
dorename(dir)
	struct file *dir;
{
	register struct file *f = msg.nm_over ? FILE(msg.nm_over) : 0;
	register struct file *dir2 = FILE(msg.nm_file2);
	int error, hidden = 0;

	if (f && (msg.nm_flags & NMF_INUSE) && !ISDIR(f)) {
		if (error = hide(f, dir2, msg.nm_name2))
			return (error);
		hidden = NMF_SILLY;
	}
	msg.nm_flags = hidden;
	error = renamefile(dir, msg.nm_name, dir2, msg.nm_name2);
	if (error && hidden) {
		giveback(f, dir2, msg.nm_name2);
		msg.nm_flags = 0;
	}
	if (f)
		f->f_time = 0;
	return (error);
}

static
dolink(dir, f)
	register struct file *dir, *f;
{
	register int error;

	call(P_LINK, &cred);
	putfh(f);
	putfh(dir);
	putname(msg.nm_name);
	error = docall();
	postattrs(f, 0);
	wcc(dir);
	if (error == EEXIST && resent)
		error = 0;
	if (error == ESTALE)
		stale(f);
	return (error ? error : getattr(f));
}

/* A number of bytes, in units of 1K, as far as df can count */
static long
kbytes()
{
	u_long hi = getl(), lo = getl();

	return (hi >= 512 ? 0x7fffffffL : hi << 22 | lo >> 10);
}

/* A number of files.  The kernel has 16 bits for it. */
static long
count()
{
	u_long hi = getl(), lo = getl();

	return (hi || lo > 65535 ? 65535 : lo);
}

static
dostatfs(f, ns)
	struct file *f;
	register struct nfsstat *ns;
{
	register int error;

	call(P_FSSTAT, &cred);
	putfh(f);
	error = docall();
	postattrs(f, 0);
	if (error)
		return (error);
	ns->ns_bsize = 1024;
	ns->ns_blocks = kbytes();
	ns->ns_bfree = kbytes();
	ns->ns_bavail = kbytes();
	ns->ns_files = count();
	ns->ns_ffree = count();
	return (bad ? EIO : 0);
}

/* The last request.  Leave nothing behind. */
static
dounmount()
{
	register struct silly *s;
	register struct file *f;

	for (s = sillies; s < &sillies[NSILLY]; s++)
		if (s->s_file)
			(void) unhide(s);
	for (f = files; f < &files[NFILES]; f++)
		if (f->f_fhlen && flush(f))
			syslog(LOG_ERR, "%s: data could not be written", hostp);
}

/*
 * Answer the kernel's request.
 */
serve()
{
	struct file *f;
	register int error;
	struct blk *b = 0;
	struct iovec iov[2];
	struct nfsstat ns;
	off_t off, ahead = 0;
	u_short on;

	bcopy((char *)&msg.nm_uid, (char *)&cred, sizeof (cred));
	iov[1].iov_len = 0;
	f = FILE(msg.nm_file);
	f->f_used = ++clock;
	off = msg.nm_offset;
	switch (msg.nm_op) {
	case NFS_GETATTR:
		error = getattr(f);
		break;
	case NFS_SETATTR:
		error = dosetattr(f);
		break;
	case NFS_ACCESS:
		/*
		 * A program opens the file, and is to see what is on the
		 * server now.
		 */
		f->f_time = 0;
		error = 0;
		if (msg.nm_mode & S_IREAD)
			error |= A_READ;
		if (msg.nm_mode & S_IWRITE)
			error |= ISDIR(f) ? A_MODIFY|A_EXTEND|A_DELETE :
			    A_MODIFY|A_EXTEND;
		if (msg.nm_mode & S_IEXEC)
			error |= ISDIR(f) ? A_LOOKUP : A_EXECUTE;
		error = mayuse(f, error);
		break;
	case NFS_LOOKUP:
		error = lookup(f, msg.nm_name, &f);
		break;
	case NFS_READ:
		error = ISDIR(f) ? readdirblk(f, off, &b) :
		    readblk(f, off, &b);
		/*
		 * A file that is too long ends with an error, before the
		 * block that the kernel can have only part of.
		 */
		if (error == 0 && (f->f_flags & F_BIG) &&
		    off > MAXSIZE - NFS_BSIZE)
			error = EFBIG;
		msg.nm_count = 0;
		if (error || b == 0)
			break;
		on = off - b->b_off;
		if (on >= b->b_hi)
			break;
		msg.nm_count = b->b_hi - on;
		iov[1].iov_base = b->b_data + on;
		iov[1].iov_len = msg.nm_count;
		if (off && off == f->f_next)
			ahead = off + NFS_BSIZE;
		f->f_next = off + NFS_BSIZE;
		break;
	case NFS_WRITE:
		error = dowrite(f);
		break;
	case NFS_CREATE:
		error = docreate(f, &f);
		break;
	case NFS_REMOVE:
		error = doremove(f);
		break;
	case NFS_RENAME:
		error = dorename(f);
		break;
	case NFS_LINK:
		error = dolink(f, FILE(msg.nm_file2));
		f = FILE(msg.nm_file2);
		break;
	case NFS_FLUSH:
		error = flush(f);
		break;
	case NFS_STATFS:
		error = dostatfs(f, &ns);
		iov[1].iov_base = (char *)&ns;
		iov[1].iov_len = sizeof (ns);
		break;
	case NFS_FORGET:
		error = forget(f);
		break;
	case NFS_UNMOUNT:
		error = 0;
		dounmount();
		break;
	default:
		error = EINVAL;
	}
	msg.nm_error = error;
	if (error)
		iov[1].iov_len = 0;
	else
		msg.nm_attr = f->f_attr;
	iov[0].iov_base = (char *)&msg;
	iov[0].iov_len = sizeof (msg);
	(void) writev(dev, iov, 2);
	if (ahead)
		readahead(f, ahead);
}

/*
 * Begin with the handle of the directory to mount.  Its attributes go in
 * msg, for the kernel.
 */
setroot(fh, len)
	char *fh;
	int len;
{
	register struct blk *b;
	register struct file *f = files;
	register int error;
	long rtmax, wtmax;

	for (b = blks; b < &blks[NBLKS]; b++)
		if (b->b_data == 0 &&
		    (b->b_data = malloc(NFS_BSIZE)) == 0)
			return (ENOMEM);
	bcopy(fh, f->f_fh, len);
	f->f_fhlen = len;
	msg.nm_time = time((long *)0);
	cred = rootcred;
	call(P_FSINFO, &cred);
	putfh(f);
	if (error = docall())
		return (error);
	postattrs(f, 0);
	rtmax = getl();
	(void) getl();
	(void) getl();
	wtmax = getl();
	if (bad)
		return (EIO);
	if (rtmax > 0 && rtmax < NFS_BSIZE)
		rsize = rtmax;
	if (wtmax > 0 && wtmax < NFS_BSIZE)
		wsize = wtmax;
	if (error = getattr(f))
		return (error);
	if (!ISDIR(f))
		return (ENOTDIR);
	msg.nm_attr = f->f_attr;
	return (0);
}

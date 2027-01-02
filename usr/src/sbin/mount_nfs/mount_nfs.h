/*
 * mount_nfs: what its files share.
 */
#include <sys/param.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <netinet/in.h>
#include <sys/nfsio.h>
#include <errno.h>

/* The programs called (RFC 1813, RFC 1833), and the procedures of each */
#define	PMAP_PROG	100000L
#define	PMAP_VERS	2
#define	PMAP_GETPORT	3
#define	PMAP_PORT	111

#define	MNT_PROG	100005L
#define	MNT_VERS	3
#define	MNT_MNT		1
#define	MNT_UMNT	3

#define	NFS_PROG	100003L
#define	NFS_VERS	3
#define	NFS_PORT	2049
#define	P_GETATTR	1
#define	P_SETATTR	2
#define	P_LOOKUP	3
#define	P_ACCESS	4
#define	P_READLINK	5
#define	P_READ		6
#define	P_WRITE		7
#define	P_CREATE	8
#define	P_MKDIR		9
#define	P_SYMLINK	10
#define	P_MKNOD		11
#define	P_REMOVE	12
#define	P_RMDIR		13
#define	P_RENAME	14
#define	P_LINK		15
#define	P_READDIR	16
#define	P_FSSTAT	18
#define	P_FSINFO	19
#define	P_COMMIT	21

#define	FHSIZE		64		/* longest file handle */

/* Who asks: the server checks it */
struct cred {
	uid_t	c_uid;
	gid_t	c_groups[NGROUPS];	/* the first is the group */
};

/* rpc.c */
extern char	*op;			/* the next argument goes here */
extern char	*odata;			/* data after the arguments */
extern u_short	odlen;
extern char	*ip;			/* the next result is here */
extern int	bad;			/* the results were too short */
extern int	resent;			/* the server may have done it before */
extern int	soft;			/* give up after retrans times */
extern int	retrans;
extern int	waitticks;		/* how long to wait for a reply */
extern int	ticks;			/* counted by the timer */
extern int	daemonized;
extern char	*hostp;			/* the server's name */
extern struct	sockaddr_in server;	/* and address */
extern u_short	bulkcnt;		/* bytes of data received */
long	getl();

#define	TICK	5			/* seconds between two ticks */

/* nfs.c */
extern struct	nfsmsg msg;		/* the kernel's request */
extern struct	cred rootcred;
extern int	dev;			/* /dev/nfsN */

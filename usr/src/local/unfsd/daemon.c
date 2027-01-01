/*
 * UNFS3 server framework
 * Originally generated using rpcgen
 * Portions (C) 2004, Pascal Schmidt
 * see file LICENSE for license details
 */

#include "config.h"

#include <ctype.h>
#include <signal.h>
#include <stdarg.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <arpa/inet.h>

#include "nfs.h"
#include "mount.h"
#include "xdr.h"
#include "fh.h"
#include "fh_cache.h"
#include "fd_cache.h"
#include "user.h"
#include "daemon.h"
#include "exports.h"

#define PID_FILE "/var/run/unfsd.pid"

/*
 * 80286: the longest request, which is a WRITE, and the longest reply, which
 * is a READ.  The rest of each is less than 1024 and 512 bytes.
 */
#define REQUEST_SIZE (NFS_MAXDATA + SVCTCP_ARGSIZE)
#define REPLY_SIZE (NFS_MAXDATA + 512)

/* write verifier */
writeverf3 wverf;

/* options and default values */
int opt_detach = TRUE;
char *opt_exports = "/etc/exports";
static u_int opt_nfs_port = NFS_PORT;
static u_int opt_mount_port = 0;	/* 0 means the same */
int opt_readable_executables = FALSE;

/* Register with portmapper? */
static int opt_portmapper = TRUE;

/* 80286: messages go to syslog, not to the terminal */
static int detached = FALSE;

/* 80286: the signals that came */
static volatile int got_hup = FALSE;
static volatile int got_term = FALSE;
static volatile int got_usr1 = FALSE;

/* 80286: how long to wait for a request, see catch_signal */
static struct timeval timeout;

/*
 * output message to syslog or stdout
 *
 * 80286: there is no vsyslog, so %m is filled in here.  A client can put any
 * byte in a path: only text goes out.
 */
void logmsg(int prio, const char *fmt, ...)
{
    va_list ap;
    char format[80];
    char mesg[400];
    const char *m;
    char *p;

    if ((m = strstr(fmt, "%m")) != NULL) {
        snprintf(format, sizeof(format), "%.*s%s%s", (int) (m - fmt), fmt,
                 strerror(errno), m + 2);
        fmt = format;
    }
    va_start(ap, fmt);
    vsnprintf(mesg, sizeof(mesg), fmt, ap);
    va_end(ap);
    for (p = mesg; *p; p++)
        if (!isascii(*p) || !isprint(*p))
            *p = '?';

    if (detached)
        syslog(prio, "%s", mesg);
    else
        fprintf(stderr, "unfsd: %s\n", mesg);
}

/*
 * return remote address from svc_req structure
 */
uint32 get_remote(struct svc_req *rqstp)
{
    return ntohl(rqstp->rq_xprt->xp_raddr.sin_addr.s_addr);
}

/*
 * return remote port from svc_req structure
 */
u_short get_port(struct svc_req *rqstp)
{
    return ntohs(rqstp->rq_xprt->xp_raddr.sin_port);
}

/*
 * 80286: return remote address as text
 */
char *remote_name(struct svc_req *rqstp)
{
    return inet_ntoa(rqstp->rq_xprt->xp_raddr.sin_addr);
}

/*
 * write current pid to a file
 */
static void create_pid_file(void)
{
    FILE *fp;

    umask(022);
    fp = fopen(PID_FILE, "w");
    if (fp == NULL) {
        logmsg(LOG_WARNING, "%s: %m", PID_FILE);
        return;
    }
    fprintf(fp, "%d\n", getpid());
    fclose(fp);
}

/*
 * parse command line options
 */
static u_int get_opt_port(const char *arg)
{
    long port = atol(arg);

    if (port < 1 || port > 65535L) {
        fprintf(stderr, "unfsd: bad port: %s\n", arg);
        exit(1);
    }
    return (u_int) port;
}

static void usage(void)
{
    fprintf(stderr,
            "usage: unfsd [-dprT] [-e exports] [-n nfsport] [-m mountport]\n");
    exit(1);
}

static int parse_options(int argc, char **argv)
{
    int opt;
    int testconfig = FALSE;

    while ((opt = getopt(argc, argv, "de:m:n:prT")) != -1)
        switch (opt) {
            case 'd':
                opt_detach = FALSE;
                break;
            case 'e':
                if (optarg[0] != '/') {
                    /* A relative path won't work for re-reading the exports
                       file on SIGHUP, since we are changing directory */
                    fprintf(stderr, "unfsd: %s: not an absolute path\n",
                            optarg);
                    exit(1);
                }
                opt_exports = optarg;
                break;
            case 'm':
                opt_mount_port = get_opt_port(optarg);
                break;
            case 'n':
                opt_nfs_port = get_opt_port(optarg);
                break;
            case 'p':
                opt_portmapper = FALSE;
                break;
            case 'r':
                opt_readable_executables = TRUE;
                break;
            case 'T':
                testconfig = TRUE;
                break;
            default:
                usage();
        }
    if (optind < argc)
        usage();
    return testconfig;
}

/*
 * 80286: take the services off portmap's list
 */
static void unregister(void)
{
    if (opt_portmapper) {
        svc_unregister(MOUNTPROG, MOUNTVERS1);
        svc_unregister(MOUNTPROG, MOUNTVERS3);
        svc_unregister(NFS3_PROGRAM, NFS_V3);
    }
}

/*
 * error exit function
 */
void daemon_exit(int error)
{
    if (!detached)
        exit(1);

    /* not by switch_to_root, which comes here if it fails */
    seteuid(0);
    fd_cache_purge();
    unregister();
    unlink(PID_FILE);
    exit(error);
}

/*
 * signal handler
 *
 * 80286: the work is done between two requests.  unfs3 does it here, which
 * can be in the middle of anything, such as a malloc.  A signal that comes
 * just before the select would have to wait for the next request, so this
 * also takes away the time that the select is about to wait.
 */
static void catch_signal(int sig)
{
    if (sig == SIGHUP)
        got_hup = TRUE;
    else if (sig == SIGUSR1)
        got_usr1 = TRUE;
    else
        got_term = TRUE;
    timeout.tv_sec = 0;
}

/*
 * 80286: a table of the procedures, where rpcgen makes a switch
 */
typedef char *(*local_proc)(char *, struct svc_req *);

struct procedure {
    xdrproc_t xdr_argument;
    xdrproc_t xdr_result;
    local_proc local;
};

#define PROC(arg, res, func) \
    { (xdrproc_t) arg, (xdrproc_t) res, (local_proc) func }

static struct procedure nfs3_procedures[] = {
    PROC(xdr_void, xdr_void, nfsproc3_null_3_svc),
    PROC(xdr_nfs_fh3, xdr_GETATTR3res, nfsproc3_getattr_3_svc),
    PROC(xdr_SETATTR3args, xdr_SETATTR3res, nfsproc3_setattr_3_svc),
    PROC(xdr_LOOKUP3args, xdr_LOOKUP3res, nfsproc3_lookup_3_svc),
    PROC(xdr_ACCESS3args, xdr_ACCESS3res, nfsproc3_access_3_svc),
    PROC(xdr_nfs_fh3, xdr_READLINK3res, nfsproc3_readlink_3_svc),
    PROC(xdr_READ3args, xdr_READ3res, nfsproc3_read_3_svc),
    PROC(xdr_WRITE3args, xdr_WRITE3res, nfsproc3_write_3_svc),
    PROC(xdr_CREATE3args, xdr_CREATE3res, nfsproc3_create_3_svc),
    PROC(xdr_MKDIR3args, xdr_CREATE3res, nfsproc3_mkdir_3_svc),
    PROC(xdr_SYMLINK3args, xdr_CREATE3res, nfsproc3_symlink_3_svc),
    PROC(xdr_MKNOD3args, xdr_CREATE3res, nfsproc3_mknod_3_svc),
    PROC(xdr_LOOKUP3args, xdr_SETATTR3res, nfsproc3_remove_3_svc),
    PROC(xdr_LOOKUP3args, xdr_SETATTR3res, nfsproc3_rmdir_3_svc),
    PROC(xdr_RENAME3args, xdr_RENAME3res, nfsproc3_rename_3_svc),
    PROC(xdr_LINK3args, xdr_LINK3res, nfsproc3_link_3_svc),
    PROC(xdr_READDIR3args, xdr_READDIR3res, nfsproc3_readdir_3_svc),
    PROC(xdr_void, xdr_READDIRPLUS3res, nfsproc3_readdirplus_3_svc),
    PROC(xdr_nfs_fh3, xdr_FSSTAT3res, nfsproc3_fsstat_3_svc),
    PROC(xdr_nfs_fh3, xdr_FSINFO3res, nfsproc3_fsinfo_3_svc),
    PROC(xdr_nfs_fh3, xdr_PATHCONF3res, nfsproc3_pathconf_3_svc),
    PROC(xdr_READ3args, xdr_COMMIT3res, nfsproc3_commit_3_svc),
};

static struct procedure mount_procedures[] = {
    PROC(xdr_void, xdr_void, mountproc_null_3_svc),
    PROC(xdr_dirpath, xdr_mountres3, mountproc_mnt_3_svc),
    PROC(xdr_void, xdr_mountlist, mountproc_dump_3_svc),
    PROC(xdr_dirpath, xdr_void, mountproc_umnt_3_svc),
    PROC(xdr_void, xdr_void, mountproc_umntall_3_svc),
    PROC(xdr_void, xdr_exports, mountproc_export_3_svc),
};

/*
 * 80286: what both dispatch functions do.  The arguments point into the
 * request, so there is nothing to free.
 */
static void dispatch(struct svc_req *rqstp, SVCXPRT * transp,
                     struct procedure *table, u_int size)
{
    union {
        GETATTR3args nfsproc3_getattr_3_arg;
        SETATTR3args nfsproc3_setattr_3_arg;
        LOOKUP3args nfsproc3_lookup_3_arg;
        ACCESS3args nfsproc3_access_3_arg;
        READLINK3args nfsproc3_readlink_3_arg;
        READ3args nfsproc3_read_3_arg;
        WRITE3args nfsproc3_write_3_arg;
        CREATE3args nfsproc3_create_3_arg;
        MKDIR3args nfsproc3_mkdir_3_arg;
        SYMLINK3args nfsproc3_symlink_3_arg;
        MKNOD3args nfsproc3_mknod_3_arg;
        REMOVE3args nfsproc3_remove_3_arg;
        RMDIR3args nfsproc3_rmdir_3_arg;
        RENAME3args nfsproc3_rename_3_arg;
        LINK3args nfsproc3_link_3_arg;
        READDIR3args nfsproc3_readdir_3_arg;
        FSSTAT3args nfsproc3_fsstat_3_arg;
        FSINFO3args nfsproc3_fsinfo_3_arg;
        PATHCONF3args nfsproc3_pathconf_3_arg;
        COMMIT3args nfsproc3_commit_3_arg;
        dirpath mountproc_mnt_3_arg;
        dirpath mountproc_umnt_3_arg;
    } argument;
    struct procedure *proc;
    char *result;

    if (rqstp->rq_proc >= size) {
        svcerr_noproc(transp);
        return;
    }
    proc = &table[(u_int) rqstp->rq_proc];
    memset((char *) &argument, 0, sizeof(argument));
    if (!svc_getargs(transp, proc->xdr_argument, (caddr_t) &argument)) {
        svcerr_decode(transp);
        return;
    }
    result = (*proc->local) ((char *) &argument, rqstp);
    if (!svc_sendreply(transp, proc->xdr_result, result))
        svcerr_systemerr(transp);
}

/*
 * NFS service dispatch function
 */
static void nfs3_program_3(struct svc_req *rqstp, SVCXPRT * transp)
{
    dispatch(rqstp, transp, nfs3_procedures,
             sizeof(nfs3_procedures) / sizeof(nfs3_procedures[0]));
}

/*
 * mount protocol dispatcher
 */
static void mountprog_3(struct svc_req *rqstp, SVCXPRT * transp)
{
    dispatch(rqstp, transp, mount_procedures,
             sizeof(mount_procedures) / sizeof(mount_procedures[0]));
}

static void register_service(SVCXPRT *transp, u_long prog, u_long vers,
                             void (*func)(struct svc_req *, SVCXPRT *))
{
    if (!svc_register(transp, prog, vers, func,
                      opt_portmapper ? IPPROTO_TCP : 0)) {
        logmsg(LOG_ERR, "cannot register with portmap");
        unregister();
        exit(1);
    }
}

static SVCXPRT *create_tcp_transport(u_int port)
{
    SVCXPRT *transp;
    int sock;
    int on = 1;
    struct sockaddr_in sin;

    sock = socket(PF_INET, SOCK_STREAM, 0);
    if (sock == -1) {
        logmsg(LOG_ERR, "socket: %m");
        exit(1);
    }

    /* Make sure we null the entire sockaddr_in structure */
    memset(&sin, 0, sizeof(struct sockaddr_in));
    sin.sin_family = AF_INET;
    sin.sin_port = htons(port);

    setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, (char *) &on, sizeof(on));
    if (bind(sock, (struct sockaddr *) &sin, sizeof(sin)) == -1) {
        logmsg(LOG_ERR, "port %u: %m", port);
        exit(1);
    }

    transp = svctcp_create(sock, REPLY_SIZE, REQUEST_SIZE);
    if (transp == NULL) {
        logmsg(LOG_ERR, "out of memory");
        exit(1);
    }

    return transp;
}

/* Run RPC service. This is our own implementation of svc_run(), which
   allows us to handle other events as well. */
static void unfs3_svc_run(void)
{
    fd_set readfds;

    for (;;) {
        /* before the flags are looked at */
        timeout.tv_sec = fd_cache_close_inactive() ? 1 : 3600;

        if (got_term)
            daemon_exit(0);
        if (got_hup) {
            got_hup = FALSE;
            switch_to_root();
            get_squash_ids();
            exports_parse();
        }
        if (got_usr1) {
            got_usr1 = FALSE;
            logmsg(LOG_INFO, "fh entries %d access %lu hit %lu miss %lu",
                   fh_cache_max, fh_cache_use, fh_cache_hit,
                   fh_cache_use - fh_cache_hit);
            logmsg(LOG_INFO, "open file descriptors: read %d, write %d",
                   fd_cache_readers, fd_cache_writers);
        }

        readfds = svc_fdset;
        switch (select(FD_SETSIZE, &readfds, NULL, NULL, &timeout)) {
            case -1:
                if (errno == EINTR)
                    continue;
                logmsg(LOG_ERR, "select: %m");
                daemon_exit(CRISIS);
            case 0:
                /* timeout */
                continue;
            default:
                svc_getreqset(&readfds);
        }
    }
}

/*
 * Generate write verifier based on PID and current time
 */
void regenerate_write_verifier(void)
{
    static u_int count = 0;
    uint32 now = time(NULL);
    u_int ids[2];

    ids[0] = getpid();
    ids[1] = count++;
    memcpy(wverf, &now, 4);
    memcpy(wverf + 4, ids, 4);
}

/*
 * NFSD main function
 * originally generated by rpcgen
 * forking, logging, options, and signal handler stuff added
 */
int main(int argc, char **argv)
{
    SVCXPRT *transp;
    struct sigaction act;

    /* config test mode */
    if (parse_options(argc, argv))
        exit(exports_parse() ? 0 : 1);

    if (getuid() != 0) {
        fprintf(stderr, "unfsd: must be root\n");
        exit(1);
    }

    /* init write verifier */
    regenerate_write_verifier();

    /* initialize internal stuff */
    fd_cache_init();
    get_squash_ids();
    /* says what is wrong, if anything; the lines without an error count */
    exports_parse();

    if (opt_portmapper)
        unregister();

    /* MOUNT transports. If ports are equal, then the MOUNT service can reuse
       the NFS transports. */
    transp = create_tcp_transport(opt_nfs_port);
    register_service(transp, NFS3_PROGRAM, NFS_V3, nfs3_program_3);
    if (opt_mount_port != 0 && opt_mount_port != opt_nfs_port)
        transp = create_tcp_transport(opt_mount_port);
    register_service(transp, MOUNTPROG, MOUNTVERS1, mountprog_3);
    register_service(transp, MOUNTPROG, MOUNTVERS3, mountprog_3);

    if (opt_detach) {
        if (daemon(0, 0) == -1) {
            logmsg(LOG_ERR, "fork: %m");
            unregister();
            exit(1);
        }
        openlog("unfsd", LOG_NDELAY | LOG_PID, LOG_DAEMON);
        detached = TRUE;
    } else
        /* don't make directory we started in busy */
        chdir("/");

    create_pid_file();

    /* no umask to not screw up create modes */
    umask(0);

    /* 80286: what a signal interrupts goes on, except for select */
    act.sa_handler = catch_signal;
    sigemptyset(&act.sa_mask);
    act.sa_flags = SA_RESTART;
    sigaction(SIGHUP, &act, NULL);
    sigaction(SIGTERM, &act, NULL);
    sigaction(SIGINT, &act, NULL);
    sigaction(SIGUSR1, &act, NULL);

    act.sa_handler = SIG_IGN;
    sigaction(SIGPIPE, &act, NULL);

    unfs3_svc_run();
    /* NOTREACHED */
    return 0;
}

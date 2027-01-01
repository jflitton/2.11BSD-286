/*
 * UNFS3 mount protocol procedures
 * (C) 2004, Pascal Schmidt
 * see file LICENSE for license details
 */

#include "config.h"

#include "nfs.h"
#include "mount.h"
#include "daemon.h"
#include "error.h"
#include "fh.h"
#include "fh_cache.h"
#include "fd_cache.h"
#include "user.h"
#include "exports.h"

/*
 * number of active mounts
 *
 * only a guess since clients can crash and/or not sent UMNT calls
 */
static int mount_cnt = 0;

/* 80286: the list is only for showmount, and must not fill the memory */
#define MAX_MOUNTS 32

/* list of currently mounted directories */
static mountlist mount_list = NULL;

/*
 * remove entry from mount list
 */
static void free_mount(mountlist *prev)
{
    mountlist old = *prev;

    *prev = old->ml_next;
    free(old->ml_hostname);
    free(old->ml_directory);
    free(old);
    mount_cnt--;
}

/*
 * remove entries from mount list
 */
static void remove_mount(const char *path, struct svc_req *rqstp)
{
    mountlist *prev = &mount_list;
    char *host = remote_name(rqstp);

    while (*prev) {
        if (strcmp((*prev)->ml_hostname, host) == 0 &&
            (!path || strcmp((*prev)->ml_directory, path) == 0))
            free_mount(prev);
        else
            prev = &(*prev)->ml_next;
    }
}

/*
 * add entry to mount list
 */
static void add_mount(const char *path, struct svc_req *rqstp)
{
    mountlist new;
    mountlist *last;

    /* 80286: a client that mounts again has not said that it unmounted */
    remove_mount(path, rqstp);
    if (mount_cnt >= MAX_MOUNTS)
        free_mount(&mount_list);

    new = (mountlist) malloc(sizeof(struct mountbody));
    if (!new)
        return;
    new->ml_hostname = strdup(remote_name(rqstp));
    new->ml_directory = strdup(path);
    if (!new->ml_hostname || !new->ml_directory) {
        free(new->ml_hostname);
        free(new->ml_directory);
        free(new);
        return;
    }

    for (last = &mount_list; *last; last = &(*last)->ml_next)
        ;
    new->ml_next = NULL;
    *last = new;
    mount_cnt++;
}

void *mountproc_null_3_svc(U(void *argp), U(struct svc_req *rqstp))
{
    static void *result = NULL;

    return &result;
}

mountres3 *mountproc_mnt_3_svc(dirpath * argp, struct svc_req * rqstp)
{
    char buf[MAXPATHLEN];
    unfs3_fh_t *fh;
    nfs_fh3 nfh;
    static mountres3 result;
    static int auth = AUTH_UNIX;

    /* error out if not version 3 */
    if (rqstp->rq_vers != 3) {
        logmsg(LOG_INFO, "%s: wants mount version %lu, not 3",
               remote_name(rqstp), rqstp->rq_vers);
        result.fhs_status = MNT3ERR_INVAL;
        return &result;
    }

    fh_cache_start();
    switch_to_root();
    if (**argp != '/' || strlen(*argp) >= MAXPATHLEN ||
        real_path(*argp, buf) == -1) {
        /* the given path does not exist */
        if (**argp != '/')
            errno = ENOENT;
        else if (strlen(*argp) >= MAXPATHLEN)
            errno = ENAMETOOLONG;
        result.fhs_status = name_err();
        /*
         * 80286: say no more than this to a host that may mount nothing
         * there
         */
        if (exports_options(*argp, rqstp) == -1)
            result.fhs_status = MNT3ERR_ACCES;
    } else if (exports_options(buf, rqstp) == -1) {
        /* not exported to this host or at all */
        result.fhs_status = MNT3ERR_ACCES;
    } else if ((fh = fh_comp(buf, FH_DIR)) == NULL)
        result.fhs_status = MNT3ERR_NOTDIR;
    else {
        add_mount(*argp, rqstp);

        nfh = fh_encode(fh);

        result.fhs_status = MNT3_OK;
        result.mountres3_u.mountinfo.fhandle.fhandle3_len = nfh.data.data_len;
        result.mountres3_u.mountinfo.fhandle.fhandle3_val = nfh.data.data_val;
        result.mountres3_u.mountinfo.auth_flavors.auth_flavors_len = 1;
        result.mountres3_u.mountinfo.auth_flavors.auth_flavors_val = &auth;
        return &result;
    }

    logmsg(LOG_INFO, export_bad_port ?
           "%s: %s refused, port not below 1024" : "%s: %s refused",
           remote_name(rqstp), *argp);
    return &result;
}

mountlist *mountproc_dump_3_svc(U(void *argp), U(struct svc_req *rqstp))
{
    return &mount_list;
}

void *mountproc_umnt_3_svc(dirpath * argp, struct svc_req *rqstp)
{
    /* RPC times out if we use a NULL pointer */
    static void *result = NULL;

    remove_mount(*argp, rqstp);

    /* if no more mounts are active, flush all open file descriptors */
    if (mount_cnt == 0)
        fd_cache_purge();

    return &result;
}

void *mountproc_umntall_3_svc(U(void *argp), struct svc_req *rqstp)
{
    /* RPC times out if we use a NULL pointer */
    static void *result = NULL;

    remove_mount(NULL, rqstp);

    /* if no more mounts are active, flush all open file descriptors */
    if (mount_cnt == 0)
        fd_cache_purge();

    return &result;
}

exports *mountproc_export_3_svc(U(void *argp), U(struct svc_req *rqstp))
{
    return &exports_nfslist;
}

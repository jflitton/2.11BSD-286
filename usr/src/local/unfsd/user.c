/*
 * UNFS3 user and group id handling
 * (C) 2003, Pascal Schmidt
 * see file LICENSE for license details
 */

#include "config.h"

#include <pwd.h>

#include "nfs.h"
#include "mount.h"
#include "daemon.h"
#include "user.h"
#include "exports.h"

/*
 * 80286: an id is 32 bits in a request and 16 bits here.  One that does not
 * fit must not turn into another user's, or into root, so it is squashed.
 * 65535 is one of them: to chown and setgroups it means no id.
 */
#define ID_MAX 65534L

/* user and group id we squash to */
static uid_t squash_uid = 65534;
static gid_t squash_gid = 65534;

/*
 * 80286: the ids the process has now, to spare the system calls when the
 * next request comes from the same user
 */
static uid_t cur_uid = 0;
static gid_t cur_gids[NGROUPS];
static int cur_ngids = -1;

/*
 * initialize group and user id used for squashing
 */
void get_squash_ids(void)
{
    struct passwd *passwd;

    passwd = getpwnam("nobody");
    if (passwd) {
        squash_uid = passwd->pw_uid;
        squash_gid = passwd->pw_gid;
    } else {
        squash_uid = 65534;
        squash_gid = 65534;
    }
    endpwent();
}

/*
 * mangle an id
 */
static u_short mangle(uint32 id, u_short squash)
{
    if (id > ID_MAX || (exports_opts & OPT_ALL_SQUASH))
        return squash;
    else if (exports_opts & OPT_NO_ROOT_SQUASH)
        return (u_short) id;
    else if (id == 0)
        return squash;
    else
        return (u_short) id;
}

/*
 * Mangle a given user id according to current settings
 */
uid_t mangle_uid(uint32 id)
{
    uid_t squash = squash_uid;

    if (exports_anonuid() != ANON_NOTSPECIAL)
        squash = (uid_t) exports_anonuid();

    return mangle(id, squash);
}

/*
 * Mangle a given group id according to current settings
 */
gid_t mangle_gid(uint32 id)
{
    gid_t squash = squash_gid;

    if (exports_anongid() != ANON_NOTSPECIAL)
        squash = (gid_t) exports_anongid();

    return mangle(id, squash);
}

/*
 * return user id of a request
 */
uid_t get_uid(struct svc_req *req)
{
    struct authunix_parms *auth = (struct authunix_parms *) req->rq_clntcred;

    if (req->rq_cred.oa_flavor == AUTH_UNIX)
        return mangle_uid(auth->aup_uid);
    else
        return mangle_uid(0xffffffffL);	/* fallback if no uid given */
}

/*
 * return group id of a request
 */
static gid_t get_gid(struct svc_req *req)
{
    struct authunix_parms *auth = (struct authunix_parms *) req->rq_clntcred;

    if (req->rq_cred.oa_flavor == AUTH_UNIX)
        return mangle_gid(auth->aup_gid);
    else
        return mangle_gid(0xffffffffL);	/* fallback if no gid given */
}

/*
 * check whether a request comes from a given user id
 */
int is_owner(uid_t owner, struct svc_req *req)
{
    return owner == get_uid(req);
}

/*
 * check if a request comes from somebody who has a given group id
 *
 * 80286: switch_user must be called before
 */
int has_group(gid_t group, struct svc_req *req)
{
    int i;

    for (i = 0; i < cur_ngids; i++)
        if (cur_gids[i] == group)
            return TRUE;

    return FALSE;
}

/*
 * 80286: what the user of a request may do with an object, by its mode, as
 * the kernel's access() does it.  The access system call goes by the real
 * user id, which is root's in this process, and so allows everything.
 */
int file_access(struct stat *buf, struct svc_req *req)
{
    int mode = buf->st_mode;

    if (get_uid(req) == 0) {
        if (S_ISDIR(mode) || (mode & 0111))
            return MAY_READ | MAY_WRITE | MAY_EXEC;
        return MAY_READ | MAY_WRITE;
    }
    if (is_owner(buf->st_uid, req))
        mode >>= 6;
    else if (has_group(buf->st_gid, req))
        mode >>= 3;
    return mode & 7;
}

/*
 * switch to root
 */
void switch_to_root(void)
{
    if (cur_uid == 0)
        return;
    if (seteuid(0) == -1) {
        logmsg(LOG_EMERG, "cannot become root: %m");
        daemon_exit(CRISIS);
    }
    cur_uid = 0;
}

/*
 * switch user and group id to values listed in request
 *
 * 80286: the first of the groups is the effective group id.  As root, the
 * process has all rights whatever its groups are, so switch_to_root leaves
 * them alone.
 */
void switch_user(struct svc_req *req)
{
    struct authunix_parms *auth = (struct authunix_parms *) req->rq_clntcred;
    gid_t gids[NGROUPS], gid;
    uid_t uid;
    u_int i;
    int j, n;

    gids[0] = get_gid(req);
    n = 1;
    if (req->rq_cred.oa_flavor == AUTH_UNIX)
        for (i = 0; i < auth->aup_len && n < NGROUPS; i++) {
            gid = mangle_gid(auth->aup_gids[i]);
            for (j = 0; j < n && gids[j] != gid; j++)
                ;
            if (j == n)
                gids[n++] = gid;
        }
    uid = get_uid(req);

    if (n != cur_ngids || memcmp(gids, cur_gids, n * sizeof(gid_t)) != 0) {
        switch_to_root();
        if (setgroups(n, gids) == -1) {
            logmsg(LOG_EMERG, "cannot set groups: %m");
            daemon_exit(CRISIS);
        }
        memcpy(cur_gids, gids, n * sizeof(gid_t));
        cur_ngids = n;
    }
    if (uid != cur_uid) {
        switch_to_root();
        if (seteuid(uid) == -1) {
            logmsg(LOG_EMERG, "cannot become user %u: %m", uid);
            daemon_exit(CRISIS);
        }
        cur_uid = uid;
    }
}

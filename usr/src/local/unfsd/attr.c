/*
 * UNFS3 attribute handling
 * (C) 2004, Pascal Schmidt
 * see file LICENSE for license details
 */

#include "config.h"

#include <sys/time.h>

#include "nfs.h"
#include "mount.h"
#include "attr.h"
#include "error.h"
#include "fh.h"
#include "daemon.h"
#include "user.h"
#include "exports.h"

/*
 * check whether stat_cache is for a regular file
 *
 * fh_decomp must be called before to fill the stat cache
 */
nfsstat3 is_reg(void)
{
    if (!st_cache_valid)
        return NFS3ERR_STALE;
    else if (S_ISREG(st_cache.st_mode))
        return NFS3_OK;
    else if (S_ISDIR(st_cache.st_mode))
        return NFS3ERR_ISDIR;
    else
        return NFS3ERR_INVAL;
}

/*
 * post_op_attr for error returns
 */
static post_op_attr error_attr = { FALSE };

/*
 * return pre-operation attributes
 *
 * fh_decomp must be called before to fill the stat cache
 */
pre_op_attr get_pre_cached(void)
{
    pre_op_attr result;

    if (!st_cache_valid) {
        result.attributes_follow = FALSE;
        return result;
    }

    result.attributes_follow = TRUE;

    result.pre_op_attr_u.attributes.size = st_cache.st_size;
    result.pre_op_attr_u.attributes.mtime.seconds = st_cache.st_mtime;
    result.pre_op_attr_u.attributes.mtime.nseconds = 0;
    result.pre_op_attr_u.attributes.ctime.seconds = st_cache.st_ctime;
    result.pre_op_attr_u.attributes.ctime.nseconds = 0;

    return result;
}

/*
 * compute post-operation attributes given a stat buffer
 */
post_op_attr get_post_buf(const struct stat *buf)
{
    post_op_attr result;
    fattr3 *attr = &result.post_op_attr_u.attributes;
    u_short mode = buf->st_mode;

    result.attributes_follow = TRUE;

    switch (mode & S_IFMT) {
        case S_IFDIR:
            attr->type = NF3DIR;
            break;
        case S_IFBLK:
            attr->type = NF3BLK;
            break;
        case S_IFCHR:
            attr->type = NF3CHR;
            break;
        case S_IFLNK:
            attr->type = NF3LNK;
            break;
        case S_IFSOCK:
            attr->type = NF3SOCK;
            break;
        default:
            attr->type = NF3REG;
            break;
    }

    /* adapt permissions for executable files */
    if (opt_readable_executables && S_ISREG(mode))
        mode |= (mode & 0111) << 2;

    attr->mode = mode & 07777;
    attr->nlink = buf->st_nlink;
    attr->uid = buf->st_uid;
    attr->gid = buf->st_gid;
    attr->size = buf->st_size;
    attr->used = (uint32) buf->st_blocks * DEV_BSIZE;
    attr->rdev.specdata1 = major(buf->st_rdev);
    attr->rdev.specdata2 = minor(buf->st_rdev);
    attr->fsid = (u_short) buf->st_dev;
    attr->fileid = buf->st_ino;
    attr->atime.seconds = buf->st_atime;
    attr->atime.nseconds = 0;
    attr->mtime.seconds = buf->st_mtime;
    attr->mtime.nseconds = 0;
    attr->ctime.seconds = buf->st_ctime;
    attr->ctime.nseconds = 0;

    return result;
}

/*
 * lowlevel routine for getting post-operation attributes
 */
static post_op_attr get_post_ll(const char *path, dev_t dev, ino_t ino)
{
    struct stat buf;

    if (!path || lstat(path, &buf) == -1)
        return error_attr;

    /* protect against local fs race */
    if (dev != buf.st_dev || ino != buf.st_ino)
        return error_attr;

    return get_post_buf(&buf);
}

/*
 * return post-operation attributes, using fh for old dev/ino
 */
post_op_attr get_post_attr(const char *path, nfs_fh3 nfh)
{
    unfs3_fh_t *fh = fh_decode(nfh);

    if (fh == NULL)
        return error_attr;
    return get_post_ll(path, fh->dev, fh->ino);
}

/*
 * return post-operation attributes, using stat cache for old dev/ino
 */
post_op_attr get_post_stat(const char *path)
{
    if (!st_cache_valid)
        return error_attr;
    return get_post_ll(path, st_cache.st_dev, st_cache.st_ino);
}

/*
 * 80286: return post-operation attributes of an open file, which takes no
 * search for its path
 */
post_op_attr get_post_fd(int fd)
{
    struct stat buf;

    if (fstat(fd, &buf) == -1)
        return error_attr;
    return get_post_buf(&buf);
}

/*
 * return post-operation attributes using stat cache
 *
 * fd_decomp must be called before to fill the stat cache
 */
post_op_attr get_post_cached(void)
{
    if (!st_cache_valid)
        return error_attr;

    return get_post_buf(&st_cache);
}

/*
 * setting of time, races with local filesystem
 *
 * there is no futimes() function in POSIX or Linux
 */
static nfsstat3 set_time(const char *path, struct stat *buf, sattr3 *new)
{
    struct timeval stamps[2];

    /* set atime and mtime */
    if (new->atime.set_it != DONT_CHANGE || new->mtime.set_it != DONT_CHANGE) {

        /* compute atime to set */
        if (new->atime.set_it == SET_TO_SERVER_TIME)
            stamps[0].tv_sec = time(NULL);
        else if (new->atime.set_it == SET_TO_CLIENT_TIME)
            stamps[0].tv_sec = new->atime.set_atime_u.atime.seconds;
        else			       /* DONT_CHANGE */
            stamps[0].tv_sec = buf->st_atime;

        /* compute mtime to set */
        if (new->mtime.set_it == SET_TO_SERVER_TIME)
            stamps[1].tv_sec = time(NULL);
        else if (new->mtime.set_it == SET_TO_CLIENT_TIME)
            stamps[1].tv_sec = new->mtime.set_mtime_u.mtime.seconds;
        else			       /* DONT_CHANGE */
            stamps[1].tv_sec = buf->st_mtime;

        stamps[0].tv_usec = 0;
        stamps[1].tv_usec = 0;

        /* 80286: whoever may write a file may set the present time */
        if (utimes(path, new->atime.set_it == SET_TO_SERVER_TIME &&
                   new->mtime.set_it == SET_TO_SERVER_TIME ?
                   NULL : stamps) == -1)
            return object_err();
    }

    return NFS3_OK;
}

/*
 * set attributes of an object
 *
 * 80286: old is what lstat said of it.  The object is opened, so that what
 * is changed is the one the client means even if a program on this machine
 * has just put another in its place.
 */
nfsstat3 set_attr(const char *path, struct stat *old, sattr3 *new,
                  struct svc_req *req)
{
    struct stat buf;
    nfsstat3 status = NFS3_OK;
    uid_t new_uid = -1;
    gid_t new_gid = -1;
    u_short new_mode = old->st_mode & 07777;
    int new_ids, fd = -1;
    int res = 0;

    /* an id that does not fit cannot be given to a file */
    if ((new->uid.set_it && new->uid.set_uid3_u.uid > 65534L) ||
        (new->gid.set_it && new->gid.set_gid3_u.gid > 65534L))
        return NFS3ERR_INVAL;
    if (new->uid.set_it && new->uid.set_uid3_u.uid != old->st_uid)
        new_uid = new->uid.set_uid3_u.uid;
    if (new->gid.set_it && new->gid.set_gid3_u.gid != old->st_gid)
        new_gid = new->gid.set_gid3_u.gid;
    new_ids = new_uid != (uid_t) -1 || new_gid != (gid_t) -1;
    if (new->mode.set_it)
        new_mode = new->mode.set_mode3_u.mode & 07777;

    /*
     * 80286: chown, chmod and utimes change what a symbolic link points to.
     * A link's own mode and times cannot be set and do not matter.  Its
     * owner does: say that it cannot be set.
     */
    if (S_ISLNK(old->st_mode))
        return new_ids ? NFS3ERR_INVAL : NFS3_OK;

    if (new->size.set_it) {
        if (S_ISDIR(old->st_mode))
            return NFS3ERR_ISDIR;
        if (!S_ISREG(old->st_mode))
            return NFS3ERR_INVAL;
        if (new->size.set_size3_u.size > MAXFILESIZE)
            return NFS3ERR_FBIG;
    }

    /*
     * 80286: open only if there is something to do with the file.  Opening
     * a device can do something by itself, such as rewind a tape.
     */
    if ((new->size.set_it || new_ids ||
         new_mode != (old->st_mode & 07777)) &&
        (S_ISREG(old->st_mode) || S_ISDIR(old->st_mode))) {
        if (new->size.set_it) {
            /* as in WRITE, the owner may always write */
            if (is_owner(old->st_uid, req))
                switch_to_root();
            fd = open((char *) path, O_WRONLY, 0);
        } else
            fd = open((char *) path, O_RDONLY, 0);
        if (fd != -1) {
            if (fstat(fd, &buf) == -1 || buf.st_dev != old->st_dev ||
                buf.st_ino != old->st_ino || buf.st_gen != old->st_gen) {
                close(fd);
                switch_user(req);
                return NFS3ERR_STALE;
            }
        } else if (new->size.set_it) {
            status = object_err();
            switch_user(req);
            return status;
        }
    }

    /* set file size */
    if (new->size.set_it) {
        if (ftruncate(fd, (off_t) new->size.set_size3_u.size) == -1)
            status = object_err();
        switch_user(req);
    }

    /* set uid and gid */
    if (status == NFS3_OK && new_ids) {
        if (fd != -1)
            res = fchown(fd, new_uid, new_gid);
        else
            res = chown(path, new_uid, new_gid);
        if (res == -1)
            status = object_err();
    }

    /* set mode, also if it is to stay: chown may have changed it */
    if (status == NFS3_OK && new->mode.set_it &&
        (new_ids || new_mode != (old->st_mode & 07777))) {
        if (fd != -1)
            res = fchmod(fd, new_mode);
        else
            res = chmod(path, new_mode);
        if (res == -1)
            status = object_err();
    }

    /* error on close probably means attributes didn't make it */
    if (fd != -1 && close(fd) == -1 && status == NFS3_OK)
        status = NFS3ERR_IO;

    /* finally, set times */
    if (status == NFS3_OK)
        status = set_time(path, old, new);

    return status;
}

/*
 * 80286: set the attributes that a request to create an object gives.  The
 * object has just been made, with the mode of create_mode, and old is what
 * lstat says of it, before and after.  Only root can give it an owner:
 * others get their own, whatever they ask for.
 */
nfsstat3 set_new_attr(const char *path, struct stat *old, sattr3 *new,
                      struct svc_req *req)
{
    nfsstat3 status;

    if (get_uid(req) != 0) {
        new->uid.set_it = FALSE;
        new->gid.set_it = FALSE;
    }
    if (new->size.set_it && new->size.set_size3_u.size == 0)
        new->size.set_it = FALSE;
    /* it has the server's time already */
    if (new->atime.set_it != SET_TO_CLIENT_TIME)
        new->atime.set_it = DONT_CHANGE;
    if (new->mtime.set_it != SET_TO_CLIENT_TIME)
        new->mtime.set_it = DONT_CHANGE;

    /* most often nothing is left to do */
    if (!new->uid.set_it && !new->gid.set_it && !new->size.set_it &&
        new->atime.set_it == DONT_CHANGE && new->mtime.set_it == DONT_CHANGE &&
        create_mode(new) == (old->st_mode & 07777))
        return NFS3_OK;

    status = set_attr(path, old, new, req);
    if (status == NFS3_OK && lstat(path, old) == -1)
        status = object_err();
    return status;
}

/*
 * deduce mode from given settable attributes
 * default to rwxrwxr-x if no mode given
 */
mode_t create_mode(const sattr3 *new)
{
    if (new->mode.set_it)
        return new->mode.set_mode3_u.mode & 07777;
    else
        return 0775;
}

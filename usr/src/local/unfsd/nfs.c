/*
 * UNFS3 NFS protocol procedures
 * (C) 2004, Pascal Schmidt
 * see file LICENSE for license details
 */

#include "config.h"

#include <sys/mount.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>

#include "nfs.h"
#include "mount.h"
#include "fh.h"
#include "fh_cache.h"
#include "attr.h"
#include "readdir.h"
#include "user.h"
#include "error.h"
#include "fd_cache.h"
#include "daemon.h"
#include "exports.h"

/* 80286: where the data of a reply is made, see rpc/svc.h */
#define DATA_BUF (svctcp_inbuf + SVCTCP_ARGSIZE)

/*
 * decompose filehandle and switch user if permitted access
 * otherwise return NULL and the error status
 */
static char *prepare(nfs_fh3 *nfh, struct svc_req *rqstp, nfsstat3 *status)
{
    char *path;

    fh_cache_start();
    switch_to_root();
    path = fh_decomp(*nfh);
    if (path == NULL)
        *status = fh_decode(*nfh) ? NFS3ERR_STALE : NFS3ERR_BADHANDLE;
    else if (exports_options(path, rqstp) == -1) {
        *status = NFS3ERR_ACCES;
        path = NULL;
    } else
        switch_user(rqstp);
    return path;
}

/*
 * decompose filehandle and switch user if permitted access
 * otherwise zero result structure and return with error status
 */
#define PREP(p,f) do {						\
                      nfsstat3 prep_status;			\
                      p = prepare(&f, rqstp, &prep_status);	\
                      if (p == NULL) {				\
                          memset(&result, 0, sizeof(result));	\
                          result.status = prep_status;		\
                          return &result;			\
                      }						\
                  } while (0)

/*
 * 80286: the same for the second filehandle of RENAME and LINK.  It must be
 * exported with the same options as the first.
 */
static char *prepare_second(nfs_fh3 *nfh, struct svc_req *rqstp,
                            nfsstat3 *status)
{
    char *path;

    switch_to_root();
    path = fh_decomp(*nfh);
    if (path == NULL)
        *status = fh_decode(*nfh) ? NFS3ERR_STALE : NFS3ERR_BADHANDLE;
    else if ((*status = exports_compat(path, rqstp)) != NFS3_OK)
        path = NULL;
    else
        switch_user(rqstp);
    return path;
}

/*
 * cat an object name onto a path, checking for illegal input
 */
static nfsstat3 cat_name(const char *path, const char *name, char *result)
{
    char *last;
    u_int len;

    if (name[0] == 0 || strchr(name, '/') != NULL)
        return NFS3ERR_ACCES;

    len = strlen(name);
    if (len > NFS_MAXNAMLEN || strlen(path) + len + 2 > NFS_MAXPATHLEN)
        return NFS3ERR_NAMETOOLONG;

    strcpy(result, path);
    if (strcmp(name, ".") == 0)
        return NFS3_OK;

    /*
     * Irix clients do lookups for .. and then use the
     * resulting filehandle for more lookups, causing them
     * to get filehandles that fh_decomp_raw will refuse to
     * resolve. Export list handling will also get very
     * confused if we allow such filehandles.
     *
     * 80286: there is nothing above the exported directory.
     */
    if (strcmp(name, "..") == 0) {
        if (strcmp(path, export_path) != 0) {
            last = strrchr(result, '/');
            if (last == result)
                last++;
            *last = 0;
        }
        return NFS3_OK;
    }

    if (strcmp(path, "/") != 0)
        strcat(result, "/");
    strcat(result, name);
    return NFS3_OK;
}

/*
 * 80286: the same for a name to be created, removed or changed in the
 * directory whose handle was decoded last.  It needs an export with rw and
 * cannot be . or ..
 */
static nfsstat3 cat_entry(const char *path, const char *name, char *result)
{
    if (exports_rw() != NFS3_OK)
        return exports_rw();
    if (!S_ISDIR(st_cache.st_mode))
        return NFS3ERR_NOTDIR;
    if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0)
        return NFS3ERR_INVAL;
    return cat_name(path, name, result);
}

void *nfsproc3_null_3_svc(U(void *argp), U(struct svc_req *rqstp))
{
    static void *result = NULL;

    return &result;
}

GETATTR3res *nfsproc3_getattr_3_svc(GETATTR3args * argp,
                                    struct svc_req * rqstp)
{
    static GETATTR3res result;
    char *path;
    post_op_attr post;

    PREP(path, argp->object);
    post = get_post_cached();

    result.status = NFS3_OK;
    result.GETATTR3res_u.resok.obj_attributes =
        post.post_op_attr_u.attributes;

    return &result;
}

/*
 * check ctime guard for SETATTR procedure
 */
static nfsstat3 in_sync(const sattrguard3 *guard)
{
    if (!guard->check)
        return NFS3_OK;

    if (guard->sattrguard3_u.obj_ctime.seconds != (uint32) st_cache.st_ctime)
        return NFS3ERR_NOT_SYNC;

    return NFS3_OK;
}

SETATTR3res *nfsproc3_setattr_3_svc(SETATTR3args * argp,
                                    struct svc_req * rqstp)
{
    static SETATTR3res result;
    char *path;

    PREP(path, argp->object);
    result.SETATTR3res_u.resok.obj_wcc.before = get_pre_cached();
    result.status = join(in_sync(&argp->guard), exports_rw());

    if (result.status == NFS3_OK)
        result.status = set_attr(path, &st_cache, &argp->new_attributes,
                                 rqstp);

    /* overlaps with resfail */
    result.SETATTR3res_u.resok.obj_wcc.after = get_post_stat(path);

    return &result;
}

LOOKUP3res *nfsproc3_lookup_3_svc(LOOKUP3args * argp, struct svc_req * rqstp)
{
    static LOOKUP3res result;
    unfs3_fh_t *fh;
    char *path;
    char obj[NFS_MAXPATHLEN];
    struct stat buf;

    PREP(path, argp->what.dir);
    if (S_ISDIR(st_cache.st_mode))
        result.status = cat_name(path, argp->what.name, obj);
    else
        result.status = NFS3ERR_NOTDIR;

    if (result.status == NFS3_OK) {
        if (lstat(obj, &buf) == -1) {
            /* 80286: EINVAL is for a name with a byte above 0177, which no
               file can have */
            if (errno == EINVAL)
                errno = ENOENT;
            result.status = name_err();
        } else {
            if (strcmp(argp->what.name, ".") == 0 ||
                strcmp(argp->what.name, "..") == 0) {
                switch_to_root();
                fh = fh_comp(obj, FH_ANY);
            } else {
                fh = fh_extend(argp->what.dir, &buf);
                fh_cache_add(buf.st_dev, buf.st_ino, obj);
            }

            if (fh) {
                result.LOOKUP3res_u.resok.object = fh_encode(fh);
                result.LOOKUP3res_u.resok.obj_attributes = get_post_buf(&buf);
            } else {
                /* path was too long */
                result.status = NFS3ERR_NAMETOOLONG;
            }
        }
    }

    /* overlaps with resfail */
    result.LOOKUP3res_u.resok.dir_attributes = get_post_cached();

    return &result;
}

ACCESS3res *nfsproc3_access_3_svc(ACCESS3args * argp, struct svc_req * rqstp)
{
    static ACCESS3res result;
    char *path;
    int may;
    int newaccess = 0;

    PREP(path, argp->object);
    may = file_access(&st_cache, rqstp);

    if (may & MAY_READ)
        newaccess |= ACCESS3_READ;

    if ((may & MAY_WRITE) && exports_rw() == NFS3_OK)
        newaccess |= ACCESS3_MODIFY | ACCESS3_EXTEND;

    /* adjust if directory */
    if (S_ISDIR(st_cache.st_mode)) {
        if (may & MAY_EXEC)
            newaccess |= ACCESS3_LOOKUP;
        if (newaccess & ACCESS3_MODIFY)
            newaccess |= ACCESS3_DELETE;
    } else if (may & MAY_EXEC) {
        newaccess |= ACCESS3_EXECUTE;
        if (opt_readable_executables)
            newaccess |= ACCESS3_READ;
    }

    result.status = NFS3_OK;
    result.ACCESS3res_u.resok.access = newaccess & argp->access;
    result.ACCESS3res_u.resok.obj_attributes = get_post_cached();

    return &result;
}

READLINK3res *nfsproc3_readlink_3_svc(READLINK3args * argp,
                                      struct svc_req * rqstp)
{
    static READLINK3res result;
    char *path;
    int res;

    PREP(path, argp->symlink);

    res = readlink(path, DATA_BUF, NFS_MAXPATHLEN - 1);
    if (res == -1)
        result.status = object_err();
    else {
        /* readlink does not NULL-terminate */
        DATA_BUF[res] = 0;

        result.status = NFS3_OK;
        result.READLINK3res_u.resok.data = DATA_BUF;
    }

    /* overlaps with resfail */
    result.READLINK3res_u.resok.symlink_attributes = get_post_cached();

    return &result;
}

READ3res *nfsproc3_read_3_svc(READ3args * argp, struct svc_req * rqstp)
{
    static READ3res result;
    char *path;
    int fd, res, may;
    u_int count;
    uint32 size;

    PREP(path, argp->file);
    result.status = is_reg();

    /*
     * handle reading of executables, and read of owned files: the client has
     * checked the mode when the file was opened
     */
    may = file_access(&st_cache, rqstp);
    if (result.status == NFS3_OK && !(may & MAY_READ)) {
        if ((may & MAY_EXEC) || is_owner(st_cache.st_uid, rqstp))
            switch_to_root();
        else
            result.status = NFS3ERR_ACCES;
    }

    /* if bigger than rtmax, truncate length */
    count = argp->count > NFS_MAXDATA ? NFS_MAXDATA : (u_int) argp->count;

    /* 80286: nor read past the end, which also is how eof is known */
    size = st_cache.st_size;
    if (argp->offset >= size)
        count = 0;
    else if (count > size - argp->offset)
        count = size - argp->offset;

    result.READ3res_u.resok.file_attributes = get_post_cached();
    if (result.status == NFS3_OK) {
        res = 0;
        if (count != 0) {
            fd = fd_open(path, &st_cache, UNFS3_FD_READ, TRUE);
            if (fd == -1)
                /* opening for read failed */
                res = -1;
            else {
                lseek(fd, (off_t) argp->offset, L_SET);
                res = read(fd, DATA_BUF, count);
                if (res == -1) {
                    result.status = object_err();
                    fd_close(fd, UNFS3_FD_READ, FD_CLOSE_REAL);
                    return &result;
                }
            }
        } else
            fd = -1;

        if (res == -1)
            result.status = object_err();
        else {
            result.READ3res_u.resok.count = res;
            result.READ3res_u.resok.eof = argp->offset + res >= size;
            result.READ3res_u.resok.data.data_len = res;
            result.READ3res_u.resok.data.data_val = DATA_BUF;

            /* close for real when hitting eof */
            if (fd != -1)
                fd_close(fd, UNFS3_FD_READ, result.READ3res_u.resok.eof ?
                         FD_CLOSE_REAL : FD_CLOSE_VIRT);
        }
    }

    return &result;
}

WRITE3res *nfsproc3_write_3_svc(WRITE3args * argp, struct svc_req * rqstp)
{
    static WRITE3res result;
    char *path;
    int fd, res, res_close;
    u_int len = argp->data.data_len;

    PREP(path, argp->file);
    result.WRITE3res_u.resok.file_wcc.before = get_pre_cached();
    result.status = join(is_reg(), exports_rw());

    /* handle write of owned files */
    if (result.status == NFS3_OK &&
        !(file_access(&st_cache, rqstp) & MAY_WRITE)) {
        if (is_owner(st_cache.st_uid, rqstp))
            switch_to_root();
        else
            result.status = NFS3ERR_ACCES;
    }

    /* 80286: the data must be what count says, and end within a file */
    if (result.status == NFS3_OK) {
        if (argp->count != len)
            result.status = NFS3ERR_INVAL;
        else if (argp->offset > MAXFILESIZE ||
                 argp->offset + len > MAXFILESIZE)
            result.status = NFS3ERR_FBIG;
    }

    if (result.status == NFS3_OK) {
        /* We allow caching of the fd only for unstable writes. This is to
           prevent generating a new write verifier for failed stable writes,
           when the fd was not in the cache. Besides, for stable writes, the
           fd will be removed from the cache by fd_close() below, so adding
           it to and removing it from the cache is just a waste of CPU cycles
         */
        fd = fd_open(path, &st_cache, UNFS3_FD_WRITE,
                     (argp->stable == UNSTABLE));
        if (fd != -1) {
            res = 0;
            if (len != 0) {
                lseek(fd, (off_t) argp->offset, L_SET);
                res = write(fd, argp->data.data_val, len);
            }
            if (res == -1)
                result.status = object_err();
            result.WRITE3res_u.resok.file_wcc.after = get_post_fd(fd);

            /* close for real if not UNSTABLE write */
            if (argp->stable == UNSTABLE)
                res_close = fd_close(fd, UNFS3_FD_WRITE, FD_CLOSE_VIRT);
            else
                res_close = fd_close(fd, UNFS3_FD_WRITE, FD_CLOSE_REAL);

            /* we always do fsync(), never fdatasync() */
            if (argp->stable == DATA_SYNC)
                argp->stable = FILE_SYNC;

            if (res != -1 && res_close != -1) {
                result.WRITE3res_u.resok.count = res;
                result.WRITE3res_u.resok.committed = argp->stable;
                memcpy(result.WRITE3res_u.resok.verf, wverf,
                       NFS3_WRITEVERFSIZE);
            } else if (result.status == NFS3_OK)
                /* error during close */
                result.status = object_err();
            return &result;
        } else
            /* could not open for writing */
            result.status = object_err();
    }

    /* overlaps with resfail */
    result.WRITE3res_u.resok.file_wcc.after = get_post_stat(path);

    return &result;
}

/*
 * store verifier in atime and mtime
 *
 * 80286: a file here keeps all bits of both.  The sign bits are left out, as
 * a time before 1970 confuses programs that see the file before the client
 * has set its real times.
 */
static void create_verifier(createverf3 verf, struct timeval *stamps)
{
    memcpy(&stamps[0].tv_sec, verf, 4);
    memcpy(&stamps[1].tv_sec, verf + 4, 4);
    stamps[0].tv_sec &= 0x7fffffffL;
    stamps[1].tv_sec &= 0x7fffffffL;
    stamps[0].tv_usec = 0;
    stamps[1].tv_usec = 0;
}

/*
 * 80286: the replies of CREATE, MKDIR, SYMLINK and MKNOD are the same, and
 * so is what has to be done when the object is there: set the attributes
 * that it could not be created with, and make its handle.
 */
static CREATE3res result_create;

static void created(nfs_fh3 dir, const char *obj, sattr3 *attr,
                    struct svc_req *rqstp)
{
    CREATE3resok *ok = &result_create.CREATE3res_u.resok;
    struct stat buf;

    if (lstat(obj, &buf) == -1) {
        result_create.status = object_err();
        return;
    }
    if (attr != NULL) {
        result_create.status = set_new_attr(obj, &buf, attr, rqstp);
        if (result_create.status != NFS3_OK)
            return;
    }
    fh_cache_add(buf.st_dev, buf.st_ino, obj);
    ok->obj = fh_extend_post(dir, &buf);
    ok->obj_attributes = get_post_buf(&buf);
}

#define result result_create

CREATE3res *nfsproc3_create_3_svc(CREATE3args * argp, struct svc_req * rqstp)
{
    char *path;
    char obj[NFS_MAXPATHLEN];
    sattr3 *attr = &argp->how.createhow3_u.obj_attributes;
    sattr3 size_only;
    struct timeval stamps[2];
    struct stat buf;
    int fd;
    mode_t mode = 0600;

    PREP(path, argp->where.dir);
    result.CREATE3res_u.resok.dir_wcc.before = get_pre_cached();
    result.status = cat_entry(path, argp->where.name, obj);

    if (argp->how.mode == EXCLUSIVE)
        attr = NULL;
    else
        mode = create_mode(attr);

    if (result.status == NFS3_OK) {
        /*
         * 80286: always an exclusive create.  Without O_EXCL, an open of a
         * name that is a symbolic link would create or truncate what it
         * points to, which may not be exported at all.
         */
        fd = open(obj, O_WRONLY | O_CREAT | O_EXCL, mode);
        if (fd != -1) {
            close(fd);
            if (argp->how.mode == EXCLUSIVE) {
                /* Save verifier in atime and mtime */
                create_verifier(argp->how.createhow3_u.verf, stamps);
                if (utimes(obj, stamps) == -1)
                    result.status = object_err();
            }
        } else if (errno != EEXIST || lstat(obj, &buf) == -1)
            result.status = object_err();
        else if (argp->how.mode == GUARDED || !S_ISREG(buf.st_mode))
            result.status = NFS3ERR_EXIST;
        else if (argp->how.mode == EXCLUSIVE) {
            /* Check if verifier matches */
            create_verifier(argp->how.createhow3_u.verf, stamps);
            if (buf.st_atime != stamps[0].tv_sec ||
                buf.st_mtime != stamps[1].tv_sec)
                result.status = NFS3ERR_EXIST;
        } else {
            /* of a file that exists, only the size may be set */
            memset(&size_only, 0, sizeof(size_only));
            size_only.size = attr->size;
            attr = NULL;
            result.status = set_attr(obj, &buf, &size_only, rqstp);
        }
    }
    if (result.status == NFS3_OK)
        created(argp->where.dir, obj, attr, rqstp);

    /* overlaps with resfail */
    result.CREATE3res_u.resok.dir_wcc.after = get_post_stat(path);

    return &result;
}

MKDIR3res *nfsproc3_mkdir_3_svc(MKDIR3args * argp, struct svc_req * rqstp)
{
    char *path;
    char obj[NFS_MAXPATHLEN];

    PREP(path, argp->where.dir);
    result.CREATE3res_u.resok.dir_wcc.before = get_pre_cached();
    result.status = cat_entry(path, argp->where.name, obj);

    if (result.status == NFS3_OK) {
        if (mkdir(obj, create_mode(&argp->attributes)) == -1)
            result.status = object_err();
        else
            created(argp->where.dir, obj, &argp->attributes, rqstp);
    }

    /* overlaps with resfail */
    result.CREATE3res_u.resok.dir_wcc.after = get_post_stat(path);

    return &result;
}

SYMLINK3res *nfsproc3_symlink_3_svc(SYMLINK3args * argp,
                                    struct svc_req * rqstp)
{
    char *path;
    char obj[NFS_MAXPATHLEN];

    PREP(path, argp->where.dir);
    result.CREATE3res_u.resok.dir_wcc.before = get_pre_cached();
    result.status = cat_entry(path, argp->where.name, obj);

    if (result.status == NFS3_OK) {
        if (argp->symlink.symlink_data[0] == 0)
            result.status = NFS3ERR_INVAL;
        else if (strlen(argp->symlink.symlink_data) >= NFS_MAXPATHLEN)
            result.status = NFS3ERR_NAMETOOLONG;
        else if (symlink(argp->symlink.symlink_data, obj) == -1)
            result.status = object_err();
        else
            /* 80286: a symbolic link has no attributes that can be set */
            created(argp->where.dir, obj, NULL, rqstp);
    }

    /* overlaps with resfail */
    result.CREATE3res_u.resok.dir_wcc.after = get_post_stat(path);

    return &result;
}

/*
 * create Unix socket
 */
static int mksocket(const char *path)
{
    int res, sock;
    struct sockaddr_un addr;

    sock = socket(PF_UNIX, SOCK_STREAM, 0);
    if (sock == -1)
        return -1;
    addr.sun_family = AF_UNIX;
    strcpy(addr.sun_path, path);
    res = bind(sock, (struct sockaddr *) &addr,
               sizeof(addr.sun_family) + strlen(addr.sun_path));
    close(sock);
    return res;
}

MKNOD3res *nfsproc3_mknod_3_svc(MKNOD3args * argp, struct svc_req * rqstp)
{
    char *path;
    char obj[NFS_MAXPATHLEN];
    devicedata3 *device = &argp->what.mknoddata3_u.device;
    sattr3 *attr = &argp->what.mknoddata3_u.pipe_attributes;
    int res = -1;

    PREP(path, argp->where.dir);
    result.CREATE3res_u.resok.dir_wcc.before = get_pre_cached();
    result.status = cat_entry(path, argp->where.name, obj);

    if (result.status == NFS3_OK) {
        switch (argp->what.type) {
            case NF3CHR:
            case NF3BLK:
                attr = &device->dev_attributes;
                if (device->spec.specdata1 > 255 ||
                    device->spec.specdata2 > 255) {
                    result.status = NFS3ERR_INVAL;
                    break;
                }
                res = mknod(obj, create_mode(attr) |
                            (argp->what.type == NF3CHR ? S_IFCHR : S_IFBLK),
                            makedev((int) device->spec.specdata1,
                                    (int) device->spec.specdata2));
                if (res == -1)
                    result.status = object_err();
                break;
            case NF3SOCK:
                if (strlen(obj) >= sizeof(((struct sockaddr_un *) 0)->sun_path)) {
                    result.status = NFS3ERR_NAMETOOLONG;
                    break;
                }
                res = mksocket(obj);
                if (res == -1)
                    result.status = errno == EADDRINUSE ? NFS3ERR_EXIST :
                                    object_err();
                break;
            case NF3REG:
            case NF3DIR:
            case NF3LNK:
                result.status = NFS3ERR_INVAL;
                break;
            /* 80286: there are no FIFOs */
            default:
                result.status = NFS3ERR_BADTYPE;
                break;
        }
        if (res != -1)
            created(argp->where.dir, obj, attr, rqstp);
    }

    /* overlaps with resfail */
    result.CREATE3res_u.resok.dir_wcc.after = get_post_stat(path);

    return &result;
}

#undef result

REMOVE3res *nfsproc3_remove_3_svc(REMOVE3args * argp, struct svc_req * rqstp)
{
    static REMOVE3res result;
    char *path;
    char obj[NFS_MAXPATHLEN];
    struct stat buf;

    PREP(path, argp->object.dir);
    result.REMOVE3res_u.resok.dir_wcc.before = get_pre_cached();
    result.status = cat_entry(path, argp->object.name, obj);

    if (result.status == NFS3_OK) {
        if (lstat(obj, &buf) == -1)
            result.status = name_err();
        /* 80286: unlink by root would remove a directory and all that is in
           it would be lost until the next fsck */
        else if (S_ISDIR(buf.st_mode))
            result.status = NFS3ERR_ISDIR;
        else {
            fd_cache_forget(&buf);
            if (unlink(obj) == -1)
                result.status = name_err();
        }
    }

    /* overlaps with resfail */
    result.REMOVE3res_u.resok.dir_wcc.after = get_post_stat(path);

    return &result;
}

RMDIR3res *nfsproc3_rmdir_3_svc(RMDIR3args * argp, struct svc_req * rqstp)
{
    static RMDIR3res result;
    char *path;
    char obj[NFS_MAXPATHLEN];

    PREP(path, argp->object.dir);
    result.RMDIR3res_u.resok.dir_wcc.before = get_pre_cached();
    result.status = cat_entry(path, argp->object.name, obj);

    if (result.status == NFS3_OK && rmdir(obj) == -1)
        result.status = name_err();

    /* overlaps with resfail */
    result.RMDIR3res_u.resok.dir_wcc.after = get_post_stat(path);

    return &result;
}

RENAME3res *nfsproc3_rename_3_svc(RENAME3args * argp, struct svc_req * rqstp)
{
    static RENAME3res result;
    char *from;
    char *to;
    char from_obj[NFS_MAXPATHLEN];
    char to_obj[NFS_MAXPATHLEN];

    memset(&result, 0, sizeof(result));
    PREP(from, argp->from.dir);
    result.RENAME3res_u.resok.fromdir_wcc.before = get_pre_cached();
    result.status = cat_entry(from, argp->from.name, from_obj);

    if (result.status == NFS3_OK) {
        to = prepare_second(&argp->to.dir, rqstp, &result.status);

        if (to != NULL) {
            result.RENAME3res_u.resok.todir_wcc.before = get_pre_cached();
            result.status = cat_entry(to, argp->to.name, to_obj);

            if (result.status == NFS3_OK) {
                u_int len = strlen(from_obj);

                /* 80286: for a directory into itself, rename says EEXIST */
                if (strncmp(from_obj, to_obj, len) == 0 && to_obj[len] == '/')
                    result.status = NFS3ERR_INVAL;
                else if (rename(from_obj, to_obj) == -1)
                    result.status = name_err();
                else
                    /* Update the fh_cache with the new paths */
                    fh_cache_rename(from_obj, to_obj);
            }
            result.RENAME3res_u.resok.todir_wcc.after =
                get_post_attr(to, argp->to.dir);
        }
    }

    /* overlaps with resfail */
    result.RENAME3res_u.resok.fromdir_wcc.after =
        get_post_attr(from, argp->from.dir);

    return &result;
}

LINK3res *nfsproc3_link_3_svc(LINK3args * argp, struct svc_req * rqstp)
{
    static LINK3res result;
    char *path, *old;
    char obj[NFS_MAXPATHLEN];

    memset(&result, 0, sizeof(result));
    PREP(path, argp->link.dir);
    result.LINK3res_u.resok.linkdir_wcc.before = get_pre_cached();
    result.status = cat_entry(path, argp->link.name, obj);

    if (result.status == NFS3_OK) {
        old = prepare_second(&argp->file, rqstp, &result.status);

        if (old != NULL) {
            /* 80286: link by root would link a directory, and of a symbolic
               link it would take what the link points to */
            if (S_ISDIR(st_cache.st_mode))
                result.status = NFS3ERR_ISDIR;
            else if (S_ISLNK(st_cache.st_mode))
                result.status = NFS3ERR_INVAL;
            else if (link(old, obj) == -1)
                result.status = name_err();
            result.LINK3res_u.resok.file_attributes =
                get_post_attr(old, argp->file);
        }
    }

    /* overlaps with resfail */
    result.LINK3res_u.resok.linkdir_wcc.after =
        get_post_attr(path, argp->link.dir);

    return &result;
}

READDIR3res *nfsproc3_readdir_3_svc(READDIR3args * argp,
                                    struct svc_req * rqstp)
{
    static READDIR3res result;
    char *path;

    PREP(path, argp->dir);

    /* We are always returning zero as a cookie verifier. Btw, here's what
       Peter Staubach has to say about cookie verifiers:

       "From my viewpoint, the cookieverifier was a failed experiment in NFS
       Version 3.  The semantics were never well understood nor supported by
       many local file systems.  The Solaris NFS server always returns zeros
       in the cookieverifier field." */
    if (S_ISDIR(st_cache.st_mode))
        result.status = read_dir(path, argp->cookie, argp->count,
                                 &result.READDIR3res_u.resok.reply);
    else
        result.status = NFS3ERR_NOTDIR;
    result.READDIR3res_u.resok.dir_attributes = get_post_cached();

    return &result;
}

READDIRPLUS3res *nfsproc3_readdirplus_3_svc(U(void * argp),
        U(struct svc_req * rqstp))
{
    static READDIRPLUS3res result;

    /*
     * we don't do READDIRPLUS since it involves filehandle and
     * attribute getting which is impossible to do atomically
     * from user-space
     */
    result.status = NFS3ERR_NOTSUPP;
    result.READDIRPLUS3res_u.resfail.dir_attributes.attributes_follow = FALSE;

    return &result;
}

/*
 * 80286: the bytes in this many blocks of MAXBSIZE, which is 1024, as 64
 * bits
 */
static fssize3 block_bytes(daddr_t blocks)
{
    fssize3 size;

    size.high = (u_long) blocks >> 22;
    size.low = (u_long) blocks << 10;
    return size;
}

FSSTAT3res *nfsproc3_fsstat_3_svc(FSSTAT3args * argp, struct svc_req * rqstp)
{
    static FSSTAT3res result;
    char *path;
    struct statfs buf;

    PREP(path, argp->fsroot);

    /* overlaps with resfail */
    result.FSSTAT3res_u.resok.obj_attributes = get_post_cached();

    if (statfs(path, &buf) == -1)
        result.status = object_err();
    else {
        result.status = NFS3_OK;
        result.FSSTAT3res_u.resok.tbytes = block_bytes(buf.f_blocks);
        result.FSSTAT3res_u.resok.fbytes = block_bytes(buf.f_bfree);
        result.FSSTAT3res_u.resok.abytes = block_bytes(buf.f_bavail);
        result.FSSTAT3res_u.resok.tfiles = buf.f_files;
        result.FSSTAT3res_u.resok.ffiles = buf.f_ffree;
        result.FSSTAT3res_u.resok.afiles = buf.f_ffree;
        result.FSSTAT3res_u.resok.invarsec = 0;
    }

    return &result;
}

FSINFO3res *nfsproc3_fsinfo_3_svc(FSINFO3args * argp, struct svc_req * rqstp)
{
    static FSINFO3res result;
    char *path;

    PREP(path, argp->fsroot);

    result.FSINFO3res_u.resok.obj_attributes = get_post_cached();

    result.status = NFS3_OK;
    result.FSINFO3res_u.resok.rtmax = NFS_MAXDATA;
    result.FSINFO3res_u.resok.rtpref = NFS_MAXDATA;
    result.FSINFO3res_u.resok.rtmult = MAXBSIZE;
    result.FSINFO3res_u.resok.wtmax = NFS_MAXDATA;
    result.FSINFO3res_u.resok.wtpref = NFS_MAXDATA;
    result.FSINFO3res_u.resok.wtmult = MAXBSIZE;
    result.FSINFO3res_u.resok.dtpref = 4096;
    result.FSINFO3res_u.resok.maxfilesize = MAXFILESIZE;
    result.FSINFO3res_u.resok.time_delta.seconds = 1;
    result.FSINFO3res_u.resok.time_delta.nseconds = 0;
    result.FSINFO3res_u.resok.properties =
        FSF3_LINK | FSF3_SYMLINK | FSF3_HOMOGENEOUS | FSF3_CANSETTIME;

    return &result;
}

PATHCONF3res *nfsproc3_pathconf_3_svc(PATHCONF3args * argp,
                                      struct svc_req * rqstp)
{
    static PATHCONF3res result;
    char *path;

    PREP(path, argp->object);

    result.PATHCONF3res_u.resok.obj_attributes = get_post_cached();

    result.status = NFS3_OK;
    result.PATHCONF3res_u.resok.linkmax = 32767;
    result.PATHCONF3res_u.resok.name_max = NFS_MAXNAMLEN;
    result.PATHCONF3res_u.resok.no_trunc = TRUE;
    result.PATHCONF3res_u.resok.chown_restricted = TRUE;
    result.PATHCONF3res_u.resok.case_insensitive = FALSE;
    result.PATHCONF3res_u.resok.case_preserving = TRUE;

    return &result;
}

COMMIT3res *nfsproc3_commit_3_svc(COMMIT3args * argp, struct svc_req * rqstp)
{
    static COMMIT3res result;
    char *path;
    int res;

    PREP(path, argp->file);
    result.COMMIT3res_u.resfail.file_wcc.before = get_pre_cached();
    result.status = join(is_reg(), exports_rw());

    if (result.status == NFS3_OK) {
        res = fd_sync(&st_cache);
        if (res != -1)
            memcpy(result.COMMIT3res_u.resok.verf, wverf, NFS3_WRITEVERFSIZE);
        else
            /* error during fsync() or close() */
            result.status = NFS3ERR_IO;
    }

    /* overlaps with resfail */
    result.COMMIT3res_u.resfail.file_wcc.after = get_post_stat(path);

    return &result;
}

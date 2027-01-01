/*
 * UNFS3 error translation
 * (C) 2004, Pascal Schmidt
 * see file LICENSE for license details
 *
 * 80286: unfs3 has a routine for each operation.  Their differences came to
 * two: whether a name that the request gave is missing, or the object that
 * its handle stands for.
 */

#include "config.h"

#include "nfs.h"
#include "error.h"

/*
 * combination of errors
 */
nfsstat3 join(nfsstat3 x, nfsstat3 y)
{
    return (x != NFS3_OK) ? x : y;
}

/*
 * combination of errors
 */
nfsstat3 join3(nfsstat3 x, nfsstat3 y, nfsstat3 z)
{
    return (x != NFS3_OK) ? x : join(y, z);
}

/*
 * the NFS error for errno, after an operation on a name in a directory
 */
nfsstat3 name_err(void)
{
    switch (errno) {
        /* NFS took these numbers from BSD */
        case EPERM:
        case ENOENT:
        case ENXIO:
        case EACCES:
        case EEXIST:
        case EXDEV:
        case ENODEV:
        case ENOTDIR:
        case EISDIR:
        case EINVAL:
        case EFBIG:
        case ENOSPC:
        case EROFS:
        case EMLINK:
        case ENAMETOOLONG:
        case ENOTEMPTY:
        case EDQUOT:
        case ESTALE:
            return errno;
        /* part of the path has just become a symbolic link */
        case ELOOP:
            return NFS3ERR_STALE;
        /* NFS has no number for these two */
        case EBUSY:
        case ETXTBSY:
            return NFS3ERR_ACCES;
        case ENOSYS:
        case EOPNOTSUPP:
            return NFS3ERR_NOTSUPP;
        /* a table is full: the client waits and tries again */
        case EAGAIN:
        case EWOULDBLOCK:
        case ENFILE:
        case EMFILE:
        case ENOMEM:
        case ENOBUFS:
            return NFS3ERR_JUKEBOX;
    }
    return NFS3ERR_IO;
}

/*
 * the NFS error for errno, after an operation on an object whose path was
 * just found from its handle, or on a new name in a directory found so
 */
nfsstat3 object_err(void)
{
    if (errno == ENOENT || errno == ENOTDIR)
        return NFS3ERR_STALE;
    return name_err();
}

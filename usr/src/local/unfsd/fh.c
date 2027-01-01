/*
 * UNFS3 low-level filehandle routines
 * (C) 2004, Pascal Schmidt
 * see file LICENSE for license details
 */

#include "config.h"

#include <sys/mount.h>
#include <sys/dir.h>

#include "nfs.h"
#include "fh.h"

/*
 * hash function for inode numbers
 */
#define FH_HASH(n) ((unsigned char) ((n) ^ ((n) >> 8)))

/*
 * stat cache
 */
int st_cache_valid = FALSE;
struct stat st_cache;

/* 80286: the last filehandle that was made */
static unfs3_fh_t new_fh;

/*
 * --------------------------------
 * FILEHANDLE COMPOSITION FUNCTIONS
 * --------------------------------
 */

/*
 * Convert a nfs_fh3 to a unfs3_fh_t
 *
 * 80286: NULL if its length is wrong.  Otherwise it is used where it is.
 */
unfs3_fh_t *fh_decode(nfs_fh3 nfh)
{
    unfs3_fh_t *fh = (unfs3_fh_t *) nfh.data.data_val;

    if (nfh.data.data_len < FH_MINLEN ||
        nfh.data.data_len != FH_MINLEN + fh->len)
        return NULL;
    return fh;
}

/*
 * Convert a unfs3_fh_t to a nfs_fh3
 */
nfs_fh3 fh_encode(unfs3_fh_t *fh)
{
    nfs_fh3 handle;

    handle.data.data_len = FH_MINLEN + fh->len;
    handle.data.data_val = (char *) fh;

    return handle;
}

/*
 * compose a filehandle for a given path
 * path:     path to compose fh for
 * need_dir: if not 0, path must point to a directory
 */
unfs3_fh_t *fh_comp_raw(const char *path, int need_dir)
{
    char work[NFS_MAXPATHLEN];
    struct stat buf;
    char *last;
    int pos = 0;

    if (lstat(path, &buf) == -1)
        return NULL;

    /* check for dir if need_dir is set */
    if (need_dir != 0 && !S_ISDIR(buf.st_mode))
        return NULL;

    new_fh.dev = buf.st_dev;
    new_fh.ino = buf.st_ino;
    new_fh.gen = buf.st_gen;
    new_fh.len = 0;

    /* special case for root directory */
    if (strcmp(path, "/") == 0)
        return &new_fh;

    strcpy(work, path);
    last = work;

    do {
        *last = '/';
        last = strchr(last + 1, '/');
        if (last != NULL)
            *last = 0;

        if (lstat(work, &buf) == -1)
            return NULL;

        /* store 8 bit hash of the component's inode */
        new_fh.inos[pos] = FH_HASH(buf.st_ino);
        pos++;

    } while (last && pos < FH_MAXLEN);

    if (last)			       /* path too deep for filehandle */
        return NULL;

    new_fh.len = pos;

    return &new_fh;
}

/*
 * extend a filehandle with a given device, inode, and generation number
 */
unfs3_fh_t *fh_extend(nfs_fh3 nfh, const struct stat *buf)
{
    unfs3_fh_t *fh = fh_decode(nfh);

    if (fh == NULL || fh->len == FH_MAXLEN)
        return NULL;

    memcpy(&new_fh, fh, nfh.data.data_len);
    new_fh.dev = buf->st_dev;
    new_fh.ino = buf->st_ino;
    new_fh.gen = buf->st_gen;
    new_fh.inos[new_fh.len] = FH_HASH(buf->st_ino);
    new_fh.len++;

    return &new_fh;
}

/*
 * get post_op_fh3 extended by device, inode, and generation number
 */
post_op_fh3 fh_extend_post(nfs_fh3 fh, const struct stat *buf)
{
    post_op_fh3 post;
    unfs3_fh_t *new;

    new = fh_extend(fh, buf);

    if (new) {
        post.handle_follows = TRUE;
        post.post_op_fh3_u.handle = fh_encode(new);
    } else
        post.handle_follows = FALSE;

    return post;
}

/*
 * -------------------------------
 * FILEHANDLE RESOLUTION FUNCTIONS
 * -------------------------------
 */

/*
 * filehandles have the following fields:
 * dev:  device of the file system object fh points to
 * ino:  inode of the file system object fh points to
 * gen:  inode generation number, if available
 * len:  number of entries in following inos array
 * inos: array of max FH_MAXLEN directories needed to traverse to reach
 *       object, for each name, an 8 bit hash of the inode number is stored
 *
 * - search functions traverse directory structure from the root looking
 *   for directories matching the inode information stored
 * - if such a directory is found, we descend into it trying to locate the
 *   object
 *
 * 80286: the search starts at the root of the file system that dev is, not
 * at /.  In one file system a directory has the inode numbers, except for
 * what is mounted there, so that only the names whose number fits have to be
 * looked at with lstat.
 */

/* 80286: the directory being searched, "" for the root */
static char fh_path[NFS_MAXPATHLEN];

/*
 * 80286: check whether the object at fh_path is the one of a filehandle, and
 * if so, update the stat cache
 */
static int fh_match(const unfs3_fh_t *fh)
{
    if (st_cache.st_dev != fh->dev || st_cache.st_ino != fh->ino ||
        st_cache.st_gen != fh->gen)
        return FALSE;
    st_cache_valid = TRUE;
    return TRUE;
}

/*
 * recursive directory search
 * fh:     filehandle being resolved
 * pos:    position in filehandles path inode array
 *
 * 80286: the directory is fh_path, which becomes the object's path if it is
 * found.  The level above is closed meanwhile: a process can have 30 files.
 */
static int fh_rec(const unfs3_fh_t *fh, int pos)
{
    DIR *search;
    struct direct *entry;
    int len = strlen(fh_path);
    int is_object;
    long place;

    /* went in too deep? */
    if (pos >= (int) fh->len)
        return FALSE;

    search = opendir(len ? fh_path : "/");
    if (!search)
        return FALSE;

    while ((entry = readdir(search)) != NULL) {
        is_object = entry->d_ino == fh->ino;
        if ((!is_object && FH_HASH(entry->d_ino) != fh->inos[pos]) ||
            strcmp(entry->d_name, "..") == 0 ||
            strcmp(entry->d_name, ".") == 0 ||
            len + entry->d_namlen + 2 > NFS_MAXPATHLEN)
            continue;

        fh_path[len] = '/';
        strcpy(fh_path + len + 1, entry->d_name);
        if (lstat(fh_path, &st_cache) == 0 && st_cache.st_dev == fh->dev) {
            if (is_object && fh_match(fh)) {
                /* found the object */
                closedir(search);
                return TRUE;
            }
            if (S_ISDIR(st_cache.st_mode) &&
                FH_HASH(st_cache.st_ino) == fh->inos[pos]) {
                /*
                 * might be directory we're looking for,
                 * try descending into it
                 */
                place = telldir(search);
                closedir(search);
                if (fh_rec(fh, pos + 1))
                    return TRUE;
                fh_path[len] = 0;
                search = opendir(len ? fh_path : "/");
                if (!search)
                    return FALSE;
                seekdir(search, place);
            }
        }
        fh_path[len] = 0;
    }

    closedir(search);
    return FALSE;
}

/*
 * resolve a filehandle into a path
 */
char *fh_decomp_raw(const unfs3_fh_t *fh)
{
    struct statfs *mounts;
    char *name;
    int i, n, pos;

    st_cache_valid = FALSE;
    n = getmntinfo(&mounts, MNT_NOWAIT);
    for (i = 0; i < n; i++) {
        name = mounts[i].f_mntonname;
        if (lstat(name, &st_cache) == -1 || st_cache.st_dev != fh->dev)
            continue;
        strcpy(fh_path, name);
        if (fh_match(fh))
            return fh_path;
        /* the components of the path up to here */
        pos = 0;
        if (strcmp(name, "/") == 0)
            fh_path[0] = 0;
        else
            while (*name)
                if (*name++ == '/')
                    pos++;
        return fh_rec(fh, pos) ? fh_path : NULL;
    }

    /* could not find object */
    return NULL;
}

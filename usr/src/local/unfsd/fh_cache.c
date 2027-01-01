/*
 * UNFS3 filehandle cache
 * (C) 2004, Pascal Schmidt
 * see file LICENSE for license details
 */

#include "config.h"

#include "nfs.h"
#include "mount.h"
#include "fh.h"
#include "fh_cache.h"

/* number of entries in fh cache */
#define CACHE_ENTRIES	128

/* 80286: the path has memory of its own.  NULL means an empty entry. */
typedef struct {
    dev_t dev;			/* device */
    ino_t ino;			/* inode */
    char *path;			/* pathname */
    uint32 use;			/* last use */
} unfs3_cache_t;

static unfs3_cache_t fh_cache[CACHE_ENTRIES];

/* statistics */
int fh_cache_max = 0;
uint32 fh_cache_use = 0;
uint32 fh_cache_hit = 0;

/* counter for LRU */
static uint32 fh_cache_time = 0;

/*
 * 80286: fh_cache_time when the current request began.  Operations use the
 * path inside an entry until they are done, and RENAME and LINK use two of
 * them, so what this request has used must stay.
 */
static uint32 fh_cache_begin = 0;

/*
 * 80286: to be called at the start of each request
 */
void fh_cache_start(void)
{
    fh_cache_begin = fh_cache_time;
}

/*
 * return next pseudo-time value for LRU counter
 */
static uint32 fh_cache_next(void)
{
    return ++fh_cache_time;
}

/*
 * invalidate (clear) a cache entry
 */
static void fh_cache_inval(int idx)
{
    if (fh_cache[idx].path) {
        free(fh_cache[idx].path);
        fh_cache[idx].path = NULL;
        fh_cache_max--;
    }
}

/*
 * find cache index to use for new entry
 * returns either an empty slot or the least recently used slot if no
 * empty slot is present
 *
 * 80286: with must_free, the least recently used slot in any case.  Returns
 * -1 if the current request is using them all.
 */
static int fh_cache_lru(int must_free)
{
    uint32 best = fh_cache_begin;
    int best_idx = -1;
    int i;

    for (i = 0; i < CACHE_ENTRIES; i++) {
        if (fh_cache[i].path == NULL) {
            if (!must_free)
                return i;
        } else if (fh_cache[i].use <= best) {
            best = fh_cache[i].use;
            best_idx = i;
        }
    }

    return best_idx;
}

/*
 * find index given device and inode number
 */
static int fh_cache_index(dev_t dev, ino_t ino)
{
    int i;

    for (i = 0; i < CACHE_ENTRIES; i++)
        if (fh_cache[i].ino == ino && fh_cache[i].dev == dev &&
            fh_cache[i].path != NULL)
            return i;

    return -1;
}

/*
 * 80286: give an entry its path, at the expense of old entries if memory is
 * short
 */
static char *fh_cache_path(int idx, const char *path)
{
    char *new;
    int old;

    while ((new = strdup(path)) == NULL) {
        if ((old = fh_cache_lru(TRUE)) == -1)
            return NULL;
        fh_cache_inval(old);
    }
    fh_cache_inval(idx);
    fh_cache[idx].path = new;
    fh_cache_max++;
    return new;
}

/*
 * add an entry to the filehandle cache
 */
char *fh_cache_add(dev_t dev, ino_t ino, const char *path)
{
    int idx;

    /* if we already have a matching entry, overwrite that */
    idx = fh_cache_index(dev, ino);

    /* otherwise overwrite least recently used entry */
    if (idx == -1 && (idx = fh_cache_lru(FALSE)) == -1)
        return NULL;

    if ((fh_cache[idx].path == NULL || strcmp(path, fh_cache[idx].path) != 0)
        && fh_cache_path(idx, path) == NULL)
        return NULL;

    fh_cache[idx].dev = dev;
    fh_cache[idx].ino = ino;
    fh_cache[idx].use = fh_cache_next();

    return fh_cache[idx].path;
}

/*
 * lookup an entry in the cache given a device, inode, and generation number
 */
static char *fh_cache_lookup(const unfs3_fh_t *fh)
{
    int i;

    i = fh_cache_index(fh->dev, fh->ino);

    if (i != -1) {
        /* check whether path to <dev,ino> relation still holds */
        if (lstat(fh_cache[i].path, &st_cache) == 0 &&
            st_cache.st_dev == fh->dev && st_cache.st_ino == fh->ino) {
            /* 80286: the path is right, but for a later file */
            if (st_cache.st_gen != fh->gen)
                return NULL;

            /* cache hit, update time on cache entry */
            fh_cache[i].use = fh_cache_next();

            /* update stat cache */
            st_cache_valid = TRUE;

            return fh_cache[i].path;
        } else
            /* path to <dev,ino> relation has changed */
            fh_cache_inval(i);
    }

    return NULL;
}

/*
 * 80286: correct the paths after an object got a new name.  If it is a
 * directory, the handles of all that is below it stay valid too.
 */
void fh_cache_rename(const char *from, const char *to)
{
    char new[NFS_MAXPATHLEN];
    char *path;
    int from_len = strlen(from);
    int to_len = strlen(to);
    int i;

    for (i = 0; i < CACHE_ENTRIES; i++) {
        path = fh_cache[i].path;
        if (path == NULL)
            continue;
        if (strncmp(path, from, from_len) == 0 &&
            (path[from_len] == 0 || path[from_len] == '/')) {
            if (to_len + strlen(path + from_len) >= NFS_MAXPATHLEN) {
                fh_cache_inval(i);
                continue;
            }
            strcpy(new, to);
            strcat(new, path + from_len);
            if (fh_cache_path(i, new) == NULL)
                fh_cache_inval(i);
        } else if (strcmp(path, to) == 0)
            /* this one was there before and is gone */
            fh_cache_inval(i);
    }
}

/*
 * resolve a filename into a path
 * cache-using wrapper for fh_decomp_raw
 */
char *fh_decomp(nfs_fh3 nfh)
{
    char *result;
    unfs3_fh_t *fh = fh_decode(nfh);

    st_cache_valid = FALSE;
    if (fh == NULL)
        return NULL;

    /* try lookup in cache, increase cache usage counter */
    result = fh_cache_lookup(fh);
    fh_cache_use++;

    if (!result) {
        /* not found, resolve the hard way */
        result = fh_decomp_raw(fh);

        if (result)
            /* add to cache for later use if resolution ok */
            result = fh_cache_add(fh->dev, fh->ino, result);

        if (!result)
            /* could not resolve in any way */
            st_cache_valid = FALSE;
    } else
        /* found, update cache hit statistic */
        fh_cache_hit++;

    return result;
}

/*
 * compose a filehandle for a path
 * cache-using wrapper for fh_comp_raw
 * exports_options must be called before
 */
unfs3_fh_t *fh_comp(const char *path, int need_dir)
{
    unfs3_fh_t *res;

    res = fh_comp_raw(path, need_dir);
    if (res)
        /* add to cache for later use */
        fh_cache_add(res->dev, res->ino, path);

    return res;
}

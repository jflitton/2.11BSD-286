/*
 * UNFS3 filehandle cache
 * (C) 2003, Pascal Schmidt
 * see file LICENSE for license details
 */

#ifndef UNFS3_FH_CACHE_H
#define UNFS3_FH_CACHE_H

/* statistics */
extern int fh_cache_max;
extern uint32 fh_cache_use;
extern uint32 fh_cache_hit;

void fh_cache_start(void);

char *fh_decomp(nfs_fh3 fh);
unfs3_fh_t *fh_comp(const char *path, int need_dir);

char *fh_cache_add(dev_t dev, ino_t ino, const char *path);
void fh_cache_rename(const char *from, const char *to);

#endif

/*
 * UNFS3 low-level filehandle routines
 * (C) 2004, Pascal Schmidt
 * see file LICENSE for license details
 */

#ifndef UNFS3_FH_H
#define UNFS3_FH_H

/* minimum length of complete filehandle */
#define FH_MINLEN 9

/* maximum length of a filehandle buffer */
#define FH_MAXBUF 64

/* maximum depth of pathname described by filehandle */
#define FH_MAXLEN (FH_MAXBUF - FH_MINLEN)

/*
 * 80286: the sizes are this system's, and the compiler leaves no holes, so
 * a handle is sent as it is in memory
 */
typedef struct {
    dev_t		dev;
    ino_t		ino;
    uint32		gen;
    unsigned char	len;
    unsigned char	inos[FH_MAXLEN];
} unfs3_fh_t;

#define FH_ANY 0
#define FH_DIR 1

extern int st_cache_valid;		/* stat value is valid */
extern struct stat st_cache;		/* cached stat value */

unfs3_fh_t *fh_decode(nfs_fh3 fh);
nfs_fh3 fh_encode(unfs3_fh_t *fh);

unfs3_fh_t *fh_comp_raw(const char *path, int need_dir);
unfs3_fh_t *fh_extend(nfs_fh3 fh, const struct stat *buf);
post_op_fh3 fh_extend_post(nfs_fh3 fh, const struct stat *buf);

char *fh_decomp_raw(const unfs3_fh_t *fh);

#endif

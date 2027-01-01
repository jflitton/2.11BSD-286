/*
 * UNFS3 attribute handling
 * (C) 2004, Pascal Schmidt
 * see file LICENSE for license details
 */

#ifndef NFS_ATTR_H
#define NFS_ATTR_H

nfsstat3 is_reg(void);

post_op_attr get_post_attr(const char *path, nfs_fh3 fh);
post_op_attr get_post_stat(const char *path);
post_op_attr get_post_fd(int fd);
post_op_attr get_post_cached(void);
post_op_attr get_post_buf(const struct stat *buf);
pre_op_attr  get_pre_cached(void);

nfsstat3 set_attr(const char *path, struct stat *old, sattr3 *sattr,
                  struct svc_req *req);
nfsstat3 set_new_attr(const char *path, struct stat *old, sattr3 *sattr,
                      struct svc_req *req);

mode_t create_mode(const sattr3 *sattr);

#endif

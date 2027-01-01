/*
 * UNFS3 user and group id handling
 * (C) 2003, Pascal Schmidt
 * see file LICENSE for license details
 */

#ifndef UNFS3_USER_H
#define UNFS3_USER_H

/* 80286: what a request may do with a file, see file_access */
#define MAY_READ 4
#define MAY_WRITE 2
#define MAY_EXEC 1

uid_t get_uid(struct svc_req *req);

uid_t mangle_uid(uint32 id);
gid_t mangle_gid(uint32 id);

int is_owner(uid_t owner, struct svc_req *req);
int has_group(gid_t group, struct svc_req *req);
int file_access(struct stat *buf, struct svc_req *req);

void get_squash_ids(void);

void switch_to_root(void);
void switch_user(struct svc_req *req);

#endif

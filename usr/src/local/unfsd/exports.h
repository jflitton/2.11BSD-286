/*
 * UNFS3 export controls
 * (C) 2003, Pascal Schmidt
 * see file LICENSE for license details
 */

#ifndef UNFS3_EXPORTS_H
#define UNFS3_EXPORTS_H

#include "mount.h" /* exports type */

#define OPT_NO_ROOT_SQUASH	1
#define OPT_ALL_SQUASH		2
#define OPT_RW			4
#define OPT_INSECURE		16

#define ANON_NOTSPECIAL 0xffffffffL

extern exports	exports_nfslist;
/* Options cache */
extern int	exports_opts;
extern const char *export_path;
extern int	export_bad_port;

int		exports_parse(void);
int		exports_options(const char *path, struct svc_req *rqstp);
nfsstat3	exports_compat(const char *path, struct svc_req *rqstp);
nfsstat3	exports_rw(void);
uint32		exports_anonuid(void);
uint32		exports_anongid(void);

int		real_path(const char *path, char *result);

#endif

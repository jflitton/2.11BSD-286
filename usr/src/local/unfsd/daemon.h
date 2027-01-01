/*
 * UNFS3 server framework
 * (C) 2004, Pascal Schmidt
 * see file LICENSE for license details
 */

#ifndef UNFS3_DAEMON_H
#define UNFS3_DAEMON_H

/* exit status for internal errors */
#define CRISIS	99

/* error handling */
void daemon_exit(int);
void logmsg(int, const char *, ...);

/* remote address */
uint32 get_remote(struct svc_req *);
u_short get_port(struct svc_req *);
char *remote_name(struct svc_req *);

/* write verifier */
extern writeverf3 wverf;
void regenerate_write_verifier(void);

/* options */
extern int	opt_detach;
extern char	*opt_exports;
extern int	opt_readable_executables;

#endif

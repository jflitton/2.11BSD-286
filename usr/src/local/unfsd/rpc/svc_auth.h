#ifndef _RPC_SVCAUTH_H
#define _RPC_SVCAUTH_H

/*
 * Server side authenticators
 */
extern enum auth_stat _authenticate(struct svc_req *, struct rpc_msg *);
extern enum auth_stat _svcauth_unix(struct svc_req *, struct rpc_msg *);

#endif /* !_RPC_SVCAUTH_H */

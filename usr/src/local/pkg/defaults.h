/*
 * The server pkg uses unless /etc/pkg.conf or -s names another, and the public keys it
 * trusts to sign its package lists (64 hex digits each). The server's path names the
 * system its programs are for, as FreeBSD's pkg's does: a program built for one kernel
 * may not run on another. A build for testing sets DEFAULT_SERVER to "", so tests never
 * reach the real one.
 */
#ifndef DEFAULT_SERVER
#define DEFAULT_SERVER	"http://bsd286pkg.zerobytesfree.org/2.11BSD:1:i286/"
#endif

static const char *const default_keys[] = {
	NULL
};

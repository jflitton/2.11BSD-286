/*
 * The server pkg uses unless a server line in /etc/pkg.conf names another, and the keys it
 * trusts to sign its package lists (64 hex digits each). The server's path names the
 * system its programs are for, as FreeBSD's pkg's does: a program built for one kernel
 * may not run on another. A build for testing sets DEFAULT_SERVER to "", so tests never
 * reach the real one.
 */
#ifndef DEFAULT_SERVER
#define DEFAULT_SERVER	"http://bsd286pkg.zerobytesfree.org/" ABI "/"
#endif

static const char *const default_keys[] = {
	"9083fd8f4b7d6afef056757c7898b919042823d5ca869bf2be3f4920cfa768d8",
	NULL
};

/* What pkg's parts share. The formats are in docs/pkg-internals.md. */
#ifndef PKG_H
#define PKG_H

#include "sys.h"
#include "sha.h"
#include "blake2s.h"

#define PKG_VERSION	"1.1p3"
#define FORMAT		4	/* of packages and records this pkg reads */
#define INDEX_FORMAT	2	/* of package lists: 2 may have packages of format 2 */
#define ABI		"2.11BSD:1:i286"	/* the system its packages are built for */

/* under root */
#define PKGDIR		"/var/db/pkg"
#define CONFFILE	"/etc/pkg.conf"

/*
 * The most of a text file pkg reads whole: /etc/passwd, /etc/pkg.conf. A record and a
 * package list are read a line at a time, as they grow.
 */
#define TEXTMAX		((size_t)32000)
#define LINEMAX		4100	/* the longest line of a record: +PKG is at most 4096 */

#define MAINSERVER	"main"	/* the built-in server's name, or pkg.conf's server line's */

#define SELF		"pkg"	/* pkg's own package... */
#define SELFPROG	"/usr/local/pkg"	/* ...and where it puts pkg */

#ifdef BSD2_11
#define GUNZIP		"/usr/local/gunzip"	/* the system's, which unpacks packages */
#else
#define GUNZIP		"gunzip"
#endif

extern const char *root;	/* -r: where to install, "" for / */

/* util.c */
void warn(const char *fmt, ...);	/* "pkg: ...", newline added, to stderr */
void say(const char *fmt, ...);		/* to stdout as given */
void showstatus(const char *label, long done, long total);	/* on a terminal, how far pkg is */
void clearstatus(void);
void *xmalloc(size_t n);		/* these exit if out of memory */
void *xrealloc(void *p, size_t n);
char *xstrdup(const char *s);
char *xsprintf(const char *fmt, ...);
char *pathjoin(const char *a, const char *b);	/* a/b */
char *rootpath(const char *path);	/* root + path, path starting with / */
char *readfile(const char *path, size_t *len, size_t max);	/* NUL-terminated */
int writefile(const char *path, const char *data, size_t n);	/* via a temporary */
struct reader {
	int fd, len, pos;
	char buf[512];
};
int openreader(struct reader *r, const char *path);	/* -1 if it can't be opened */
int readline(struct reader *r, char *line, int max);	/* the next line's length, without
						   its newline; -1 at the end, -2 if longer than max - 1 */
void closereader(struct reader *r);
struct writer {
	int fd, len, bad;
	char *path, *tmp;
	char buf[512];
};
int openwriter(struct writer *w, const char *path);	/* to a temporary beside path */
void wputs(struct writer *w, const char *s);
int closewriter(struct writer *w);	/* renames it to path; -1, with errno, if anything failed */
unsigned long number(const char *s, int base);	/* 8, 10 or 16, as a record has them */
char *nextline(char **p);		/* splits a buffer into lines, in place */
int splittab(char *line, char **f, int max);	/* number of fields */
int mkdirs(const char *path, mode_t mode, void (*made)(const char *path, void *arg),
	void *arg);			/* mkdir -p; made() for each one created */
int validname(const char *s);
int validneeds(const char *s);		/* package names with spaces between them, each alone or
				   as name>=version */
int validversion(const char *s);
const char *validpath(const char *s);	/* NULL, or why it isn't */
int vercmp(const char *a, const char *b);
uint32_t crc32(uint32_t crc, const unsigned char *p, size_t n);	/* gzip's: crc32(0, ...) */
int crcfile(const char *path, uint32_t *crc);
int lock(void);
void unlock(void);
/*
 * Stopping pkg. Once catch_signals is called, an interrupt, a hang-up or a terminate
 * signal ends pkg at once: it removes the download in hand and the lock first. Between
 * hold and release the signal only sets interrupted, and pkg ends at the release, so what
 * is done there is finished or undone, not left half done.
 */
extern volatile int interrupted;	/* the signal that came while pkg held it off, or 0 */
void catch_signals(void);
void hold(void);
void release(void);
void downloading(const char *path);	/* the download in hand; NULL when there's none */
char *size_str(long n);			/* as "12 KiB", in a static buffer */
void datestr(long t, char *out);	/* as "2026-12-05 10:30 UTC": out has 21 bytes */
int match(const char *re, const char *s);	/* a little regular expression: ^ $ . * */
void freev(char **v);			/* a NULL-terminated vector and its strings */

/* A package's description: from +PKG, a record, or the index. */
struct meta {
	int format;
	char *name, *version, *comment, *abi;
	long flatsize;	/* the bytes its files take */
	char *extra;	/* the other "key value" lines, as they were */
};
int parsemeta(char *text, struct meta *m, const char **err);
void freemeta(struct meta *m);
char **metavalues(struct meta *m, const char *key);	/* key's values in extra, NULL-ended */
int metahas(struct meta *m, const char *key, const char *path);	/* a "key /path" line for
							   path (without its /)? */
int ofsystem(struct meta *m);	/* made by the system's build: its origin is system/... */
char **metaneeds(struct meta *m);	/* the packages its "needs" lines name, NULL-ended */
const char *needversion(const char *need);	/* the version that one of metaneeds's names has
				   to have or be later than; NULL if any will do */

/* What a package installed (docs/pkg-internals.md, "What pkg keeps") */
struct entry {
	char type;		/* 'f', 'l', 'h' or 'd' */
	char *path, *target;	/* for 'l', what it points to; for 'h', the file it is
				   another name of, as a path in the package */
	mode_t mode;
	int uid, gid;
	long size;
	uint32_t crc;		/* of a file's contents */
};
struct record {
	struct meta m;
	long installed;
	char *from;	/* the URL or file it came from */
	char *server;	/* the server's name; NULL if it came from a file */
	struct entry *e;
	int n, cap;
	char *buf;	/* the strings point into this */
	int *ix;	/* findentry's hash table of e by path, -1 where empty, */
	int ixsize;	/* its size, a power of 2, */
	int ixn;	/* and how many of e are in it */
	int head;	/* read by readhead: e is empty */
};
int readrecord(const char *name, struct record *r);	/* -1 if not installed */
int readhead(const char *name, struct record *r);	/* the same without the files */
int writerecord(struct record *r);
void freerecord(struct record *r);
void addentry(struct record *r, struct entry *e);
struct entry *findentry(struct record *r, const char *path);
void dropentry(struct record *r, const char *path);	/* takes path out, if it's there */
void dropmarked(struct record *r);	/* takes out every entry whose type was set to 0 */
int listinstalled(char ***names);	/* sorted, NULL-ended; returns how many */
char *owner(const char *path, int dirs);	/* the installed package that has path (or
					   made it, if dirs and it's a directory), or NULL */

/* install.c. What they say starts with prefix, "[1/2] " or "". */
int install_file(const char *file, const char *from, const char *server,
	const char *expect_name, const char *prefix, int force);	/* force: even if
						   that version is installed */
void ignore_needs(int on);	/* install a package though one it needs is not installed */
int remove_package(const char *name, const char *prefix);	/* refuses while a shell
						   of its is in use */
/*
 * An upgrade of the system removes nothing until all of it is installed (install.c).
 * While removals are deferred, an upgrade of one of the system's packages keeps the files
 * its new version no longer has. remove_dropped removes those no other package took.
 */
void defer_removals(int on);
int remove_dropped(void);
void recover(void);		/* once pkg has the lock: what a pkg that was stopped left */
void showmessages(void);	/* the messages of the packages newly installed, once */
void checkadvice(void);	/* after check_package: the commands that repair what it found */
void otherkernels(const char *name);	/* says which kernels are not the package's */
int check_package(struct record *r, const char *label);	/* says what has changed; -1 if
						   anything. label is for showstatus(). */
int package_meta(const char *file, struct meta *m);

/* repo.c */
struct server {
	char *name, *url;	/* url ends in / */
	char *key;		/* the key that signed its list, in hex; NULL if it wasn't */
	long date;		/* its list's */
};
struct avail {
	struct meta m;		/* name, version, comment and flatsize, and in extra its
				   needs line if it has one */
	long size;
	char *hash;	/* its BLAKE2s hash: 64 hex digits */
	char *file;
	struct server *s;	/* the server it's on */
};
struct index {
	struct server *s;	/* in the order they're searched: main first */
	int ns;
	struct avail *a;	/* every server's packages, server by server */
	int n;
};
int update(int force);		/* force: check lists that haven't changed, and take older */
int loadindex(struct index *ix);
struct server *findserver(struct index *ix, const char *name);
/* The highest version of name on s, or if s is NULL, on the first server that has it */
struct avail *findavail(struct index *ix, const char *name, struct server *s);
/* Gets a's package into *path, checked: 1 if that is the repository's own file (file:///),
   0 if it is a download, for the caller to remove; -1 having said why. */
int fetch_package(struct avail *a, const char *prefix, char **path);

#endif

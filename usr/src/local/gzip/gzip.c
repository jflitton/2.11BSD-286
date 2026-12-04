/*
 * gzip [-cdfkntv] [-1 ... -9] [file ...]: compress files in gzip's
 * format.
 *
 * This port's own program (docs/userland.md), beside gunzip, which
 * gzip -d and gzip -t run.  zlib's deflate compresses the data; this
 * file writes the gzip header and trailer (RFC 1952), with the CRC
 * and the length.  deflate's window and three tables are 64K each.  So
 * gzip is built for the large model, where every pointer is far, and
 * gets them from the system in segments of their own (segalloc(2)),
 * 256K in all.  If the system has not that much to give, gzip uses a
 * window of 8K and tables to match, 64K in all, and compresses less
 * well.
 */
#include <sys/param.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <segment.h>
#include "zlib.h"

#define	GUNZIP	"/usr/local/gunzip"
#define	INSIZE	16384		/* the input buffer */
#define	OUTSIZE	16384		/* the output buffer */

/* Exit statuses, as gzip's. */
#define	OK	0
#define	ERROR	1
#define	WARNING	2

/*
 * The suffixes of names gzip leaves alone, as gunzip's.
 */
static char *sfx[] = { ".gz", "-gz", ".z", "-z", "_z", ".tgz", 0 };

/*
 * deflate's window and memory level: the most it can use, and what it
 * can do with if the system has not that much memory.
 */
static struct {
	int	wbits, memlevel;
} sizes[] = { { 15, 8 }, { 13, 6 } };

static unsigned char inbuf[INSIZE];
static unsigned char outbuf[OUTSIZE];

static char	*prog;
static int	cflag, fflag, kflag, nflag, vflag;
static int	level = Z_DEFAULT_COMPRESSION;
static int	bgnd;			/* run in the background: never ask */
static z_stream	strm;

static char	*iname;			/* the input, for messages */
static int	ifd;
static long	nin;			/* bytes of input */

static char	oname[MAXPATHLEN];	/* the output file, while it is made */
static int	ofd;
static long	nout;			/* bytes of output */
static int	making;			/* oname is to be removed on a signal */

/*
 * The CRC-32 of the input, in two halves, as in gunzip.
 */
static unsigned	crclo[256], crchi[256];
static unsigned	clo, chi;

static void	mkcrc(void);
static void	expand(int, char **);
static int	dofile(char *);
static int	squeeze(char *, long);
static int	put(unsigned char *, unsigned);
static voidpf	zgetmem(voidpf, uInt, uInt);
static void	zfreemem(voidpf, voidpf);
static void	ratio(long, long);
static void	onsig(int);

int
main(int argc, char **argv)
{
	int c, i, r, status;

	if ((prog = strrchr(argv[0], '/')) != NULL)
		prog++;
	else
		prog = argv[0];
	while ((c = getopt(argc, argv, "123456789cdfkntv")) != EOF) {
		switch (c) {
		case 'c':
			cflag = 1;
			break;
		case 'd':
		case 't':
			expand(argc, argv);
			break;
		case 'f':
			fflag = 1;
			break;
		case 'k':
			kflag = 1;
			break;
		case 'n':
			nflag = 1;
			break;
		case 'v':
			vflag = 1;
			break;
		case '?':
			fprintf(stderr,
			    "usage: %s [-cdfkntv] [-1 ... -9] [file ...]\n",
			    prog);
			exit(ERROR);
		default:
			level = c - '0';
			break;
		}
	}
	argc -= optind;
	argv += optind;
	if (argc == 0 && isatty(1) && !fflag) {
		fprintf(stderr,
		    "%s: compressed data not written to a terminal; -f to force\n",
		    prog);
		exit(ERROR);
	}
	if (signal(SIGINT, SIG_IGN) != SIG_IGN)
		signal(SIGINT, onsig);
	else
		bgnd = 1;
	if (signal(SIGHUP, SIG_IGN) != SIG_IGN)
		signal(SIGHUP, onsig);
	signal(SIGTERM, onsig);
	mkcrc();

	strm.zalloc = zgetmem;
	strm.zfree = zfreemem;
	strm.opaque = Z_NULL;
	for (i = 0; ; i++) {
		if (i == sizeof(sizes) / sizeof(sizes[0])) {
			fprintf(stderr, "%s: no memory\n", prog);
			exit(ERROR);
		}
		r = deflateInit2(&strm, level, Z_DEFLATED, -sizes[i].wbits,
		    sizes[i].memlevel, Z_DEFAULT_STRATEGY);
		if (r == Z_OK)
			break;
		if (r != Z_MEM_ERROR) {
			fprintf(stderr, "%s: deflateInit2 %d\n", prog, r);
			exit(ERROR);
		}
	}

	if (argc == 0) {
		iname = "stdin";
		ifd = 0;
		ofd = 1;
		exit(squeeze(NULL, 0L));
	}
	status = OK;
	for (; argc > 0; argc--, argv++) {
		r = dofile(*argv);
		if (r == ERROR)
			status = ERROR;
		else if (r == WARNING && status == OK)
			status = WARNING;
	}
	exit(status);
}

/*
 * gzip -d and gzip -t: run gunzip, with the options it knows.
 */
static void
expand(int argc, char **argv)
{
	char **nv, *s, *t;
	int i, n;

	if ((nv = malloc((argc + 1) * sizeof(char *))) == NULL) {
		fprintf(stderr, "%s: no memory\n", prog);
		exit(ERROR);
	}
	nv[0] = "gunzip";
	for (i = n = 1; i < argc; i++) {
		if (strcmp(argv[i], "--") == 0) {
			while (i < argc)
				nv[n++] = argv[i++];
			break;
		}
		if (argv[i][0] != '-' || argv[i][1] == '\0') {
			nv[n++] = argv[i];
			continue;
		}
		/* Keep the options gunzip has. */
		for (s = t = argv[i] + 1; *s; s++)
			if (strchr("cfktv", *s) != NULL)
				*t++ = *s;
		*t = '\0';
		if (argv[i][1] != '\0')
			nv[n++] = argv[i];
	}
	nv[n] = NULL;
	execv(GUNZIP, nv);
	fprintf(stderr, "%s: ", prog);
	perror(GUNZIP);
	exit(ERROR);
}

/*
 * Compress one file: into the file named with .gz added, or with -c
 * to the standard output.
 */
static int
dofile(char *name)
{
	struct stat st, ost;
	struct timeval tv[2];
	char *s, ans[2];
	int i, n, r;

	n = strlen(name);
	for (i = 0; sfx[i] != NULL; i++) {
		s = sfx[i];
		if (n > strlen(s) && strcmp(name + n - strlen(s), s) == 0) {
			fprintf(stderr,
			    "%s: %s already has %s suffix -- unchanged\n",
			    prog, name, s);
			return (WARNING);
		}
	}
	iname = name;
	if (stat(iname, &st) < 0) {
		fprintf(stderr, "%s: ", prog);
		perror(iname);
		return (ERROR);
	}
	if (!cflag) {
		if ((st.st_mode & S_IFMT) != S_IFREG) {
			fprintf(stderr,
			    "%s: %s: not a regular file -- ignored\n",
			    prog, iname);
			return (WARNING);
		}
		if (st.st_nlink > 1 && !kflag && !fflag) {
			fprintf(stderr,
			    "%s: %s has %d other link%s -- unchanged\n",
			    prog, iname, st.st_nlink - 1,
			    st.st_nlink > 2 ? "s" : "");
			return (WARNING);
		}
		if (n + 4 > MAXPATHLEN) {
			fprintf(stderr, "%s: %s: name too long\n", prog, iname);
			return (ERROR);
		}
		strcpy(oname, iname);
		strcat(oname, ".gz");
		if (stat(oname, &ost) == 0 && !fflag) {
			ans[0] = 'n';
			fprintf(stderr, "%s: %s already exists;", prog, oname);
			if (!bgnd && isatty(0)) {
				fprintf(stderr,
				    " do you wish to overwrite (y or n)? ");
				if (read(0, ans, 1) == 1)
					while (ans[0] != '\n' && read(0,
					    ans + 1, 1) == 1 && ans[1] != '\n')
						;
			}
			if (ans[0] != 'y') {
				fprintf(stderr, "\tnot overwritten\n");
				return (WARNING);
			}
		}
	}
	if ((ifd = open(iname, O_RDONLY)) < 0) {
		fprintf(stderr, "%s: ", prog);
		perror(iname);
		return (ERROR);
	}
	if (!cflag) {
		making = 1;
		if ((ofd = open(oname, O_WRONLY | O_CREAT | O_TRUNC,
		    0600)) < 0) {
			making = 0;
			fprintf(stderr, "%s: ", prog);
			perror(oname);
			close(ifd);
			return (ERROR);
		}
	} else
		ofd = 1;
	/* The header has the file's name and time, as gzip's does. */
	if ((s = strrchr(iname, '/')) != NULL)
		s++;
	else
		s = iname;
	r = squeeze(s, (st.st_mode & S_IFMT) == S_IFREG ? st.st_mtime : 0L);
	close(ifd);
	if (cflag) {
		if (r != ERROR && vflag) {
			fprintf(stderr, "%s:\t", iname);
			ratio(nin - nout, nin);
			fprintf(stderr, "\n");
		}
		return (r);
	}
	if (close(ofd) < 0 && r != ERROR) {
		fprintf(stderr, "%s: ", prog);
		perror(oname);
		r = ERROR;
	}
	if (r == ERROR) {
		unlink(oname);
		making = 0;
		return (r);
	}
	making = 0;
	/* The output gets the input's mode, owner and times. */
	if (chmod(oname, st.st_mode & 07777) < 0) {
		fprintf(stderr, "%s: ", prog);
		perror(oname);
	}
	(void)chown(oname, st.st_uid, st.st_gid);
	tv[0].tv_sec = st.st_atime;
	tv[0].tv_usec = 0;
	tv[1].tv_sec = st.st_mtime;
	tv[1].tv_usec = 0;
	(void)utimes(oname, tv);
	if (!kflag && unlink(iname) < 0) {
		fprintf(stderr, "%s: ", prog);
		perror(iname);
	}
	if (vflag) {
		fprintf(stderr, "%s:\t", iname);
		ratio(nin - nout, nin);
		if (kflag)
			fprintf(stderr, " -- created %s\n", oname);
		else
			fprintf(stderr, " -- replaced with %s\n", oname);
	}
	return (r);
}

/*
 * Compress ifd to ofd, as one gzip member with the name and time
 * given, unless -n.  name is NULL for the standard input.
 */
static int
squeeze(char *name, long mtime)
{
	unsigned char h[10];
	register unsigned lo, hi;
	unsigned i, k;
	int c, r, flush;

	nin = nout = 0;
	clo = chi = 0xffff;
	if (deflateReset(&strm) != Z_OK) {
		fprintf(stderr, "%s: deflateReset\n", prog);
		return (ERROR);
	}
	if (nflag) {
		name = NULL;
		mtime = 0;
	}
	h[0] = 0x1f;
	h[1] = 0x8b;
	h[2] = 8;				/* deflate */
	h[3] = name != NULL ? 8 : 0;		/* a name follows */
	h[4] = mtime;
	h[5] = mtime >> 8;
	h[6] = mtime >> 16;
	h[7] = mtime >> 24;
	h[8] = level == 9 ? 2 : level == 1 ? 4 : 0;
	h[9] = 3;				/* Unix */
	if (put(h, 10) || name != NULL &&
	    put((unsigned char *)name, strlen(name) + 1))
		return (ERROR);

	do {
		if ((c = read(ifd, (char *)inbuf, INSIZE)) < 0) {
			fprintf(stderr, "%s: ", prog);
			perror(iname);
			return (ERROR);
		}
		lo = clo;
		hi = chi;
		/*
		 * inbuf is indexed: a pointer to it would be far, and the
		 * compiler would load its segment again for every byte.
		 */
		for (k = 0; k < c; k++) {
			i = (lo ^ inbuf[k]) & 0xff;
			lo = (lo >> 8 | hi << 8) ^ crclo[i];
			hi = hi >> 8 ^ crchi[i];
		}
		clo = lo;
		chi = hi;
		nin += c;
		strm.next_in = inbuf;
		strm.avail_in = c;
		flush = c == 0 ? Z_FINISH : Z_NO_FLUSH;
		do {
			strm.next_out = outbuf;
			strm.avail_out = OUTSIZE;
			r = deflate(&strm, flush);
			if (r == Z_STREAM_ERROR) {
				fprintf(stderr, "%s: deflate %d\n", prog, r);
				return (ERROR);
			}
			if (put(outbuf, OUTSIZE - strm.avail_out))
				return (ERROR);
		} while (strm.avail_out == 0);
	} while (flush != Z_FINISH);

	/* The trailer: the CRC and the length, low byte first. */
	lo = clo ^ 0xffff;
	hi = chi ^ 0xffff;
	h[0] = lo;
	h[1] = lo >> 8;
	h[2] = hi;
	h[3] = hi >> 8;
	h[4] = nin;
	h[5] = nin >> 8;
	h[6] = nin >> 16;
	h[7] = nin >> 24;
	return (put(h, 8) ? ERROR : OK);
}

/*
 * Write to the output.
 */
static int
put(unsigned char *buf, unsigned len)
{
	int w;

	nout += len;
	for (; len > 0; buf += w, len -= w) {
		if ((w = write(ofd, (char *)buf, len)) <= 0) {
			if (w == 0)
				errno = ENOSPC;
			fprintf(stderr, "%s: ", prog);
			perror(cflag || ofd == 1 ? "stdout" : oname);
			return (1);
		}
	}
	return (0);
}

/*
 * The table for CRC-32, as gunzip's.
 */
static void
mkcrc(void)
{
	register unsigned lo, hi;
	int n, k;

	for (n = 0; n < 256; n++) {
		lo = n;
		hi = 0;
		for (k = 0; k < 8; k++) {
			if (lo & 1) {
				lo = (lo >> 1 | hi << 15) ^ 0x8320;
				hi = hi >> 1 ^ 0xedb8;
			} else {
				lo = lo >> 1 | hi << 15;
				hi >>= 1;
			}
		}
		crclo[n] = lo;
		crchi[n] = hi;
	}
}

/*
 * deflate's memory: a segment of its own for each piece.
 */
static voidpf
zgetmem(voidpf opaque, uInt items, uInt size)
{
	return (segalloc((long)items * size));
}

static void
zfreemem(voidpf opaque, voidpf p)
{
	segfree(p);
}

/*
 * How much smaller the output is than the input, as gzip shows it: a
 * percentage of the input, to a tenth.
 */
static void
ratio(long num, long den)
{
	long q;
	char b[16];

	if (den == 0)
		q = 0;
	else if (num > 2147483L || num < -2147483L)
		q = num / (den / 1000L);
	else
		q = 1000L * num / den;
	if (q < 0)
		sprintf(b, "-%ld.%ld", -q / 10, -q % 10);
	else
		sprintf(b, "%ld.%ld", q / 10, q % 10);
	fprintf(stderr, "%5s%%", b);
}

/*
 * A signal: remove the output not yet finished.
 */
static void
onsig(int sig)
{
	if (making)
		unlink(oname);
	exit(ERROR);
}

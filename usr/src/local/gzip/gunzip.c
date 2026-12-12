/*
 * gunzip [-cfktv] [file ...]: expand files that gzip compressed.
 * gzcat [file ...]: the same as gunzip -c.
 *
 * This port's own program (README.286).  2.11BSD has compress,
 * but nothing that reads gzip's files.  zlib's inflateBack expands the
 * deflate data; this file reads the gzip header and trailer (RFC 1952)
 * and checks the length and CRC.  inflateBack uses the window it is
 * given, 32K, as its output buffer, so nothing is copied twice.  The
 * window, the input buffer and zlib's 7K of tables all fit in the
 * program's own data.
 *
 * A file of several gzip members, as cat makes of two .gz files,
 * expands to all of them.  Anything else after a member is ignored,
 * with a warning.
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
#include "zlib.h"

#define	WBITS	15		/* deflate's largest window, 32K */
#define	INSIZE	4096		/* the input buffer */
#define	PIECE	16384		/* most bytes for one write, as an int */

/* Exit statuses, as gzip's. */
#define	OK	0
#define	ERROR	1
#define	WARNING	2

/*
 * The suffixes that gunzip takes off a file's name, and what each is
 * replaced with.
 */
static char *sfx[][2] = {
	{ ".gz", "" }, { "-gz", "" }, { ".z", "" }, { "-z", "" },
	{ "_z", "" }, { ".tgz", ".tar" }, { 0, 0 }
};

static unsigned char window[1U << WBITS];
static unsigned char inbuf[INSIZE];

static char	*prog;
static int	cflag, fflag, kflag, tflag, vflag;
static int	bgnd;			/* run in the background: never ask */

static char	*iname;			/* the input, for messages */
static int	ifd;
static unsigned char *next;		/* the next byte of input */
static unsigned	have;			/* and how many are left */
static long	nread;			/* bytes of input read */
static int	ierrno;			/* errno of a failed read, or 0 */

static char	oname[MAXPATHLEN];	/* the output file, while it is made */
static int	ofd;			/* the output, or -1 to test */
static long	nout;			/* bytes of output */
static int	oerrno;			/* errno of a failed write */
static int	making;			/* oname is to be removed on a signal */

/*
 * The CRC-32 of the output, in two halves.  A long shifted here is
 * shifted one bit at a time, and an int is 16 bits, so the table and
 * the CRC are kept as their low and high words.  crcblock.s adds a
 * block to it, two bytes at a time: crclo1 and crchi1 are the table
 * for the first byte of two, which the second byte's eight shifts
 * follow.
 */
unsigned	crclo[256], crchi[256];
unsigned	crclo1[256], crchi1[256];
static unsigned	crc[2];
void	crcblock(unsigned *, unsigned char *, unsigned);

static void	mkcrc(void);
static int	dofile(char *);
static int	expand(void);
static int	getbyte(void);
static unsigned	fill(void *, unsigned char **);
static int	flush(void *, unsigned char *, unsigned);
static voidpf	zgetmem(voidpf, uInt, uInt);
static void	zfreemem(voidpf, voidpf);
static void	ratio(long, long);
static void	onsig(int);

int
main(int argc, char **argv)
{
	int c, r, status;

	if ((prog = strrchr(argv[0], '/')) != NULL)
		prog++;
	else
		prog = argv[0];
	if (strcmp(prog, "gzcat") == 0)
		cflag = 1;
	while ((c = getopt(argc, argv, "cfktv")) != EOF) {
		switch (c) {
		case 'c':
			cflag = 1;
			break;
		case 'f':
			fflag = 1;
			break;
		case 'k':
			kflag = 1;
			break;
		case 't':
			tflag = 1;
			break;
		case 'v':
			vflag = 1;
			break;
		default:
			fprintf(stderr, "usage: %s [-cfktv] [file ...]\n",
			    prog);
			exit(ERROR);
		}
	}
	argc -= optind;
	argv += optind;
	if (signal(SIGINT, SIG_IGN) != SIG_IGN)
		signal(SIGINT, onsig);
	else
		bgnd = 1;
	if (signal(SIGHUP, SIG_IGN) != SIG_IGN)
		signal(SIGHUP, onsig);
	signal(SIGTERM, onsig);
	mkcrc();

	status = OK;
	if (argc == 0) {
		if (isatty(0) && !fflag) {
			fprintf(stderr,
		    "%s: compressed data not read from a terminal; -f to force\n",
			    prog);
			exit(ERROR);
		}
		iname = "stdin";
		ifd = 0;
		ofd = tflag ? -1 : 1;
		r = expand();
		if (r != ERROR && vflag && tflag)
			fprintf(stderr, "%s:\t OK\n", iname);
		exit(r);
	}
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
 * Expand one file: into the file named without its suffix, or with -c
 * to the standard output, or with -t nowhere.
 */
static int
dofile(char *name)
{
	struct stat st, ost;
	struct timeval tv[2];
	char inpath[MAXPATHLEN];
	char *s;
	int i, n, r, tofile;
	char ans[2];

	tofile = !cflag && !tflag;
	/*
	 * Find the suffix.  A name without one may be given for the file
	 * with .gz added.
	 */
	n = strlen(name);
	for (i = 0; sfx[i][0] != NULL; i++) {
		s = sfx[i][0];
		if (n > strlen(s) && strcmp(name + n - strlen(s), s) == 0)
			break;
	}
	if (n + 4 > MAXPATHLEN) {
		fprintf(stderr, "%s: %s: name too long\n", prog, name);
		return (ERROR);
	}
	strcpy(inpath, name);
	if (sfx[i][0] == NULL && (tofile || stat(name, &st) < 0)) {
		strcat(inpath, ".gz");
		if (stat(inpath, &st) == 0)
			i = 0;
		else if (tofile && stat(name, &st) == 0) {
			fprintf(stderr, "%s: %s: unknown suffix -- ignored\n",
			    prog, name);
			return (WARNING);
		} else
			strcpy(inpath, name);
	}
	iname = inpath;
	if (stat(iname, &st) < 0) {
		fprintf(stderr, "%s: ", prog);
		perror(iname);
		return (ERROR);
	}
	if (tofile) {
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
		strcpy(oname, inpath);
		strcpy(oname + strlen(oname) - strlen(sfx[i][0]), sfx[i][1]);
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
	if (tofile) {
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
		ofd = tflag ? -1 : 1;
	r = expand();
	close(ifd);
	if (!tofile) {
		if (r != ERROR && vflag) {
			fprintf(stderr, "%s:\t", iname);
			if (tflag)
				fprintf(stderr, " OK\n");
			else {
				ratio(nout - nread, nout);
				fprintf(stderr, "\n");
			}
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
		ratio(nout - nread, nout);
		if (kflag)
			fprintf(stderr, " -- created %s\n", oname);
		else
			fprintf(stderr, " -- replaced with %s\n", oname);
	}
	return (r);
}

/*
 * Expand ifd to ofd: one gzip member after another until the input
 * ends.
 */
static int
expand(void)
{
	z_stream strm;
	unsigned char t[8];
	unsigned long len;
	int c, flags, members, r;
	unsigned n;

	next = NULL;
	have = 0;
	nread = 0;
	nout = 0;
	ierrno = oerrno = 0;
	strm.zalloc = zgetmem;
	strm.zfree = zfreemem;
	strm.opaque = Z_NULL;
	if (inflateBackInit(&strm, WBITS, window) != Z_OK) {
		fprintf(stderr, "%s: no memory\n", prog);
		return (ERROR);
	}
	r = OK;
	for (members = 0; ; members++) {
		/*
		 * The header: magic number, method and flags, then the
		 * time, extra flags and system, which are not needed.
		 * After them may come extra data, the file's name, a
		 * comment and the header's own CRC, as the flags say.
		 */
		if ((c = getbyte()) == EOF) {
			if (members > 0 && ierrno == 0)
				break;
			goto eof;
		}
		if (c != 0x1f || getbyte() != 0x8b) {
			if (ierrno)
				goto ioerr;
			if (members == 0)
				fprintf(stderr, "%s: %s: not in gzip format\n",
				    prog, iname);
			else {
				fprintf(stderr,
			    "%s: %s: decompression OK, trailing garbage ignored\n",
				    prog, iname);
				r = WARNING;
				break;
			}
			r = ERROR;
			break;
		}
		if ((c = getbyte()) != 8) {
			if (c == EOF)
				goto eof;
			fprintf(stderr, "%s: %s: unknown method %d\n",
			    prog, iname, c);
			r = ERROR;
			break;
		}
		if ((flags = getbyte()) == EOF)
			goto eof;
		if (flags & 0xe0) {
			fprintf(stderr, "%s: %s: unknown flags 0x%x\n",
			    prog, iname, flags);
			r = ERROR;
			break;
		}
		for (n = 0; n < 6; n++)
			if (getbyte() == EOF)
				goto eof;
		if (flags & 4) {		/* extra data */
			if ((c = getbyte()) == EOF)
				goto eof;
			n = c;
			if ((c = getbyte()) == EOF)
				goto eof;
			for (n += c << 8; n > 0; n--)
				if (getbyte() == EOF)
					goto eof;
		}
		if (flags & 8)			/* name */
			while ((c = getbyte()) != 0)
				if (c == EOF)
					goto eof;
		if (flags & 16)			/* comment */
			while ((c = getbyte()) != 0)
				if (c == EOF)
					goto eof;
		if (flags & 2)			/* the header's CRC */
			if (getbyte() == EOF || getbyte() == EOF)
				goto eof;

		/* The data. */
		crc[0] = crc[1] = 0xffff;
		len = nout;
		strm.next_in = next;
		strm.avail_in = have;
		c = inflateBack(&strm, fill, NULL, flush, NULL);
		next = strm.next_in;
		have = strm.avail_in;
		if (c != Z_STREAM_END) {
			if (c == Z_DATA_ERROR)
				fprintf(stderr,
				    "%s: %s: invalid compressed data--%s\n",
				    prog, iname, strm.msg);
			else if (c == Z_BUF_ERROR && next == NULL) {
				if (ierrno)
					goto ioerr;
				goto eof;
			} else if (c == Z_BUF_ERROR) {
				errno = oerrno;
				fprintf(stderr, "%s: ", prog);
				perror(oname[0] && ofd > 1 ? oname : "stdout");
			} else
				fprintf(stderr, "%s: %s: inflateBack %d\n",
				    prog, iname, c);
			r = ERROR;
			break;
		}
		len = nout - len;

		/* The trailer: the CRC and the length, low byte first. */
		for (n = 0; n < 8; n++) {
			if ((c = getbyte()) == EOF)
				goto eof;
			t[n] = c;
		}
		if ((unsigned)(t[1] << 8 | t[0]) != (crc[0] ^ 0xffff)
		    || (unsigned)(t[3] << 8 | t[2]) != (crc[1] ^ 0xffff)) {
			fprintf(stderr, "%s: %s: invalid compressed data--crc error\n",
			    prog, iname);
			r = ERROR;
			break;
		}
		if ((unsigned)(t[5] << 8 | t[4]) != (unsigned)len
		    || (unsigned)(t[7] << 8 | t[6]) != (unsigned)(len >> 16)) {
			fprintf(stderr,
			    "%s: %s: invalid compressed data--length error\n",
			    prog, iname);
			r = ERROR;
			break;
		}
	}
	inflateBackEnd(&strm);
	return (r);
eof:
	if (ierrno)
		goto ioerr;
	fprintf(stderr, "%s: %s: unexpected end of file\n", prog, iname);
	inflateBackEnd(&strm);
	return (ERROR);
ioerr:
	errno = ierrno;
	fprintf(stderr, "%s: ", prog);
	perror(iname);
	inflateBackEnd(&strm);
	return (ERROR);
}

/*
 * The next byte of input, or EOF.
 */
static int
getbyte(void)
{
	unsigned char *p;

	if (have == 0 && fill(NULL, &p) == 0)
		return (EOF);
	have--;
	return (*next++);
}

/*
 * Refill the input buffer, for getbyte and for inflateBack.
 */
static unsigned
fill(void *desc, unsigned char **bufp)
{
	int n;

	if ((n = read(ifd, (char *)inbuf, INSIZE)) <= 0) {
		if (n < 0)
			ierrno = errno;
		have = 0;
		return (0);
	}
	nread += n;
	next = inbuf;
	have = n;
	*bufp = inbuf;
	return (n);
}

/*
 * Take what inflateBack made: add it to the CRC and write it.
 */
static int
flush(void *desc, unsigned char *buf, unsigned len)
{
	register unsigned char *p;
	int w;

	crcblock(crc, buf, len);
	nout += len;
	if (ofd < 0)
		return (0);
	for (p = buf; len > 0; p += w, len -= w) {
		if ((w = write(ofd, (char *)p, len > PIECE ? PIECE : len)) <= 0) {
			oerrno = w < 0 ? errno : ENOSPC;
			return (1);
		}
	}
	return (0);
}

/*
 * The tables for CRC-32, with gzip's polynomial, 0xedb88320 as it is
 * applied low bit first.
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
	/* an entry moved down a byte, as the CRC is for the byte after */
	for (n = 0; n < 256; n++) {
		k = crclo[n] & 0xff;
		crclo1[n] = (crclo[n] >> 8 | crchi[n] << 8) ^ crclo[k];
		crchi1[n] = crchi[n] >> 8 ^ crchi[k];
	}
}

static voidpf
zgetmem(voidpf opaque, uInt items, uInt size)
{
	return (calloc(items, size));
}

static void
zfreemem(voidpf opaque, voidpf p)
{
	free(p);
}

/*
 * How much smaller the input is than the output, as gzip shows it: a
 * percentage of the output, to a tenth.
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

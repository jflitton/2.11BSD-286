/* Helpers: messages, memory, files, parsing, names and versions, the lock */
#include "pkg.h"

int
listdir(const char *path, int (*fn)(const char *name, void *arg), void *arg)
{
	DIR *d = opendir(path);
	struct dirent *e;
	int r = 0;

	if (!d)
		return -1;
	while (!r && (e = readdir(d)))
		if (strcmp(e->d_name, ".") && strcmp(e->d_name, ".."))
			r = fn(e->d_name, arg);
	closedir(d);
	return r;
}

static int onscreen;		/* the length of the status line on the terminal, or 0 */

/*
 * Shows how far pkg has got, on one line of the terminal: label, as in "[2/9] Checking
 * less", and how much of total is done, if total is not 0. The next one goes over it, and
 * so does a message. It costs a write, so for the same label it is at most one a second.
 * Without a terminal nothing is shown.
 */
void
showstatus(const char *label, long done, long total)
{
	static int terminal = -1;
	static long when;
	char line[96];
	long now;
	int n;

	if (terminal < 0)
		terminal = isatty(2);
	if (!terminal)
		return;
	now = time(NULL);
	if (total && onscreen && now == when)
		return;
	when = now;
	if (total)
		n = snprintf(line, sizeof(line), "\r%.72s: %3d%%", label,
			(int)(done / (total / 100 + 1)));
	else
		n = snprintf(line, sizeof(line), "\r%.72s", label);
	total = n - 1;
	while (n <= onscreen)		/* what is left of a longer one */
		line[n++] = ' ';
	onscreen = total;
	write(2, line, n);
}

void
clearstatus(void)
{
	char line[96];

	if (!onscreen)
		return;
	memset(line, ' ', sizeof(line));
	line[0] = line[onscreen + 1] = '\r';
	write(2, line, onscreen + 2);
	onscreen = 0;
}

void
warn(const char *fmt, ...)
{
	char buf[1024];
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vsnprintf(buf, sizeof(buf) - 1, fmt, ap);
	va_end(ap);
	if (n > (int)sizeof(buf) - 2)
		n = sizeof(buf) - 2;
	buf[n++] = '\n';
	clearstatus();
	write(2, "pkg: ", 5);
	write(2, buf, n);
}

void
say(const char *fmt, ...)
{
	va_list ap;
	char buf[320], *p;
	int n;

	/* as xsprintf: made once, here, unless it's longer */
	va_start(ap, fmt);
	n = vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	if (n <= 0)
		return;
	clearstatus();
	if (n < (int)sizeof(buf)) {
		write(1, buf, n);
		return;
	}
	p = xmalloc(n + 1);
	va_start(ap, fmt);
	vsnprintf(p, n + 1, fmt, ap);
	va_end(ap);
	write(1, p, n);
	free(p);
}

void *
xmalloc(size_t n)
{
	void *p = malloc(n ? n : 1);

	if (!p) {
		warn("out of memory");
		exit(2);
	}
	return p;
}

void *
xrealloc(void *p, size_t n)
{
	if (!(p = realloc(p, n ? n : 1))) {
		warn("out of memory");
		exit(2);
	}
	return p;
}

char *
xstrdup(const char *s)
{
	return strcpy(xmalloc(strlen(s) + 1), s);
}

char *
xsprintf(const char *fmt, ...)
{
	va_list ap;
	char *p;
	int n;

	char buf[320];

	/* Most of what it makes is short, and is made once, here.  Longer, it is
	   made again in memory of its length. */
	va_start(ap, fmt);
	n = vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	p = xmalloc(n + 1);
	if (n < (int)sizeof(buf)) {
		memcpy(p, buf, n + 1);
		return p;
	}
	va_start(ap, fmt);
	vsnprintf(p, n + 1, fmt, ap);
	va_end(ap);
	return p;
}

/* a, a / and b: what xsprintf("%s/%s", a, b) makes, without printf */
char *
pathjoin(const char *a, const char *b)
{
	size_t la = strlen(a), lb = strlen(b);
	char *p = xmalloc(la + lb + 2);

	memcpy(p, a, la);
	p[la] = '/';
	memcpy(p + la + 1, b, lb + 1);
	return p;
}

char *
rootpath(const char *path)
{
	return xsprintf("%s%s", root, path);
}

char *
readfile(const char *path, size_t *len, size_t max)
{
	struct stat st;
	char *buf;
	ssize_t n;
	size_t got = 0;
	int fd;

	if ((fd = open(path, O_RDONLY)) < 0)
		return NULL;
	if (fstat(fd, &st) < 0 || st.st_size > (long)max) {
		if (st.st_size > (long)max)
			errno = EFBIG;
		close(fd);
		return NULL;
	}
	buf = xmalloc((size_t)st.st_size + 1);
	while (got < (size_t)st.st_size &&
	    (n = read(fd, buf + got, (size_t)st.st_size - got)) > 0)
		got += n;
	close(fd);
	buf[got] = 0;
	if (len)
		*len = got;
	return buf;
}

int
writefile(const char *path, const char *data, size_t n)
{
	char *tmp = xsprintf("%s.tmp%d", path, (int)getpid());
	ssize_t w = -1;
	int fd, saved;

	if ((fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644)) >= 0) {
		w = write(fd, data, n);
		if (close(fd) < 0)
			w = -1;
	}
	if (w != (ssize_t)n || rename(tmp, path) < 0) {
		saved = errno;
		unlink(tmp);
		free(tmp);
		errno = saved ? saved : EIO;
		return -1;
	}
	free(tmp);
	return 0;
}

int
openreader(struct reader *r, const char *path)
{
	r->len = r->pos = 0;
	return (r->fd = open(path, O_RDONLY)) < 0 ? -1 : 0;
}

/*
 * memchr finds the newline and memcpy copies the line, each in one instruction repeated
 * (REPNE SCASB, REP MOVSW): a loop of C a byte at a time took the 286 about 240 cycles
 * for each byte, and a record has a line for each of a package's files.
 */
int
readline(struct reader *r, char *line, int max)
{
	int n = 0, k, room, toolong = 0;
	char *p, *nl;

	for (;;) {
		if (r->pos == r->len) {
			r->pos = 0;
			if ((r->len = read(r->fd, r->buf, sizeof(r->buf))) <= 0) {
				r->len = 0;
				if (n == 0 && !toolong)
					return -1;
				break;
			}
		}
		p = r->buf + r->pos;
		k = r->len - r->pos;
		if ((nl = memchr(p, '\n', k)))
			k = nl - p;
		room = max - 1 - n;
		if (k > room)
			toolong = 1;
		memcpy(line + n, p, k < room ? k : room);
		n += k < room ? k : room;
		r->pos += k;
		if (nl) {
			r->pos++;
			break;
		}
	}
	line[n] = 0;
	return toolong ? -2 : n;
}

/*
 * The number s starts with, in base 8, 10 or 16, in the digits pkg writes in a record:
 * 0 to 9, and a to f. strtol checks for a sign, for space and for overflow, and works
 * each digit in 32 bits, which on the 286 are calls; a record has five numbers for
 * each file. Here a number is worked in 16 bits while it fits, and then by shifts.
 */
#define DIGIT(c)	((c) >= '0' && (c) <= '9' ? (c) - '0' : \
			 (c) >= 'a' && (c) <= 'f' ? (c) - 'a' + 10 : 99)

unsigned long
number(const char *s, int base)
{
	unsigned long l;
	unsigned n = 0, d;
	int c;

	for (; c = *s, (d = DIGIT(c)) < (unsigned)base && n < 4096; s++)
		n = n * base + d;
	for (l = n; c = *s, (d = DIGIT(c)) < (unsigned)base; s++)
		l = (base == 16 ? l << 4 : base == 8 ? l << 3 : (l << 3) + (l << 1)) + d;
	return l;
}

void
closereader(struct reader *r)
{
	close(r->fd);
}

int
openwriter(struct writer *w, const char *path)
{
	w->path = xstrdup(path);
	w->tmp = xsprintf("%s.tmp%d", path, (int)getpid());
	w->len = w->bad = 0;
	if ((w->fd = open(w->tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644)) < 0) {
		free(w->path);
		free(w->tmp);
		return -1;
	}
	return 0;
}

static void
flushwriter(struct writer *w)
{
	if (w->len && !w->bad && write(w->fd, w->buf, w->len) != w->len)
		w->bad = errno ? errno : EIO;
	w->len = 0;
}

void
wputs(struct writer *w, const char *s)
{
	while (*s) {
		if (w->len == (int)sizeof(w->buf))
			flushwriter(w);
		w->buf[w->len++] = *s++;
	}
}

int
closewriter(struct writer *w)
{
	int r = 0;

	flushwriter(w);
	if (close(w->fd) < 0 && !w->bad)
		w->bad = errno;
	if (w->bad || rename(w->tmp, w->path) < 0) {
		r = w->bad ? w->bad : errno;
		unlink(w->tmp);
		errno = r;
		r = -1;
	}
	free(w->tmp);
	free(w->path);
	return r;
}

char *
nextline(char **p)
{
	char *s = *p, *e;

	if (!s || !*s)
		return NULL;
	if ((e = strchr(s, '\n'))) {
		*e = 0;
		*p = e + 1;
	} else
		*p = s + strlen(s);
	return s;
}

int
splittab(char *line, char **f, int max)
{
	int n = 0;

	while (n < max) {
		f[n++] = line;
		if (!(line = strchr(line, '\t')))
			break;
		*line++ = 0;
	}
	return n;
}

int
mkdirs(const char *path, mode_t mode, void (*made)(const char *path, void *arg), void *arg)
{
	char *p = xstrdup(path), *s;
	struct stat st;
	int r = 0;

	for (s = p + 1; !r; s++) {
		int end = !*s;

		if (*s != '/' && !end)
			continue;
		*s = 0;
		if (stat(p, &st) < 0) {
			if (mkdir(p, mode) < 0)
				r = -1;
			else if (made)
				made(p, arg);
		} else if (!S_ISDIR(st.st_mode)) {
			errno = ENOTDIR;
			r = -1;
		}
		if (end)
			break;
		*s = '/';
	}
	free(p);
	return r;
}

int
validname(const char *s)
{
	const char *p;

	if (!((*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9')))
		return 0;
	for (p = s; *p; p++)
		if (!((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || strchr("+-._", *p)))
			return 0;
	return p - s <= 64 && !(p - s > 4 && !strcmp(p - 4, ".pkg"));	/* that's a file */
}

int
validneeds(const char *s)
{
	char need[64 + 2 + 64 + 1], *v;
	const char *e;

	for (;; s = e) {
		while (*s == ' ')
			s++;
		if (!*s)
			return 1;
		for (e = s; *e && *e != ' '; e++)
			;
		if (e - s >= (int)sizeof(need))
			return 0;
		memcpy(need, s, e - s);
		need[e - s] = 0;
		if ((v = strchr(need, '>'))) {
			if (v[1] != '=' || !validversion(v + 2))
				return 0;
			*v = 0;
		}
		if (!validname(need))
			return 0;
	}
}

int
validversion(const char *s)
{
	const char *p;

	for (p = s; *p; p++)
		if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
		    (*p >= '0' && *p <= '9') || strchr("+-._~", *p)))
			return 0;
	return p > s && p - s <= 64;
}

const char *
validpath(const char *s)
{
	const char *p, *c;

	if (!*s)
		return "empty name";
	if (strlen(s) > 255)
		return "name longer than 255 bytes";
	if (*s == '/')
		return "absolute path";
	if (s[strlen(s) - 1] == '/')
		return "empty, . or .. in path";
	for (p = s; *p; p++)
		if ((unsigned char)*p < 0x20 || *p == 0x7f)
			return "control character in name";
	for (c = s; *c; c = *p ? p + 1 : p) {
		size_t n;

		p = strchr(c, '/');
		if (!p)
			p = c + strlen(c);
		n = p - c;
		if (n == 0 || (n == 1 && c[0] == '.') || (n == 2 && c[0] == '.' && c[1] == '.'))
			return "empty, . or .. in path";
	}
	if (!strncmp(s, &PKGDIR[1], strlen(PKGDIR) - 1) &&
	    (s[strlen(PKGDIR) - 1] == '/' || !s[strlen(PKGDIR) - 1]))
		return "inside pkg's own directory";
	return NULL;
}

/* Debian's ordering: for each character, ~ first, then the end, then letters, then
   everything else */
static int
order(int c)
{
	if (c == '~')
		return -1;
	if (!c || (c >= '0' && c <= '9'))
		return 0;
	if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))
		return c;
	return c + 256;
}

#define ISDIGIT(c)	((c) >= '0' && (c) <= '9')

int
vercmp(const char *a, const char *b)
{
	while (*a || *b) {
		int first = 0;

		while ((*a && !ISDIGIT(*a)) || (*b && !ISDIGIT(*b))) {
			int ca = order(*a), cb = order(*b);

			if (ca != cb)
				return ca < cb ? -1 : 1;
			a++, b++;
		}
		while (*a == '0')
			a++;
		while (*b == '0')
			b++;
		while (ISDIGIT(*a) && ISDIGIT(*b)) {
			if (!first)
				first = *a - *b;
			a++, b++;
		}
		if (ISDIGIT(*a))
			return 1;
		if (ISDIGIT(*b))
			return -1;
		if (first)
			return first < 0 ? -1 : 1;
	}
	return 0;
}

/*
 * The table of a byte's CRC, as its low and high words, and, for two bytes taken at a
 * time, that of the first, which the second's eight shifts follow. The 286 shifts a long
 * a bit at a time, so the CRC is worked out in 16-bit words.
 */
uint16_t crclo[256], crchi[256];
uint16_t crclo1[256], crchi1[256];

static void
crctables(void)
{
	uint16_t lo, hi;
	int i, k;

	for (i = 0; i < 256; i++) {
		for (lo = i, hi = k = 0; k < 8; k++) {
			int bit = lo & 1;

			lo = lo >> 1 | (hi & 1) << 15;
			hi >>= 1;
			if (bit)
				lo ^= 0x8320, hi ^= 0xedb8;
		}
		crclo[i] = lo;
		crchi[i] = hi;
	}
	for (i = 0; i < 256; i++) {
		k = crclo[i] & 0xff;
		crclo1[i] = (crclo[i] >> 8 | (crchi[i] & 0xff) << 8) ^ crclo[k];
		crchi1[i] = crchi[i] >> 8 ^ crchi[k];
	}
}

#ifdef BSD2_11
uint32_t crcblock(uint32_t crc, const unsigned char *p, unsigned n);	/* crcblock.s */
#else
static uint32_t
crcblock(uint32_t crc, const unsigned char *p, unsigned n)
{
	uint16_t lo = crc, hi = crc >> 16;
	int a, b;

	for (; n > 1; n -= 2, p += 2) {
		a = (lo ^ p[0]) & 0xff;
		b = lo >> 8 ^ p[1];
		lo = hi ^ crclo1[a] ^ crclo[b];
		hi = crchi1[a] ^ crchi[b];
	}
	if (n) {
		a = (lo ^ *p) & 0xff;
		lo = (lo >> 8 | (hi & 0xff) << 8) ^ crclo[a];
		hi = hi >> 8 ^ crchi[a];
	}
	return (uint32_t)hi << 16 | lo;
}
#endif

uint32_t
crc32(uint32_t crc, const unsigned char *p, size_t n)
{
	if (!crclo[1])
		crctables();
	return ~crcblock(~crc, p, n);
}

int
crcfile(const char *path, uint32_t *crc)
{
	static unsigned char buf[4096];
	ssize_t n;
	int fd;

	if ((fd = open(path, O_RDONLY)) < 0)
		return -1;
	*crc = 0;
	while ((n = read(fd, buf, sizeof(buf))) > 0)
		*crc = crc32(*crc, buf, n);
	close(fd);
	return n < 0 ? -1 : 0;
}

static char *lockpath;

int
lock(void)
{
	char *dir = rootpath(PKGDIR), buf[16];
	int fd, tries;

	lockpath = rootpath(PKGDIR "/lock");
	if (mkdirs(dir, 0755, NULL, NULL) < 0) {
		warn("can't make %s: %s", dir, strerror(errno));
		free(dir);
		return -1;
	}
	free(dir);
	for (tries = 0; tries < 2; tries++) {
		char *old;
		long pid;

		if ((fd = open(lockpath, O_WRONLY | O_CREAT | O_EXCL, 0644)) >= 0) {
			snprintf(buf, sizeof(buf), "%d\n", (int)getpid());
			write(fd, buf, strlen(buf));
			close(fd);
			return 0;
		}
		if (errno != EEXIST)
			break;
		old = readfile(lockpath, NULL, 64);
		pid = old ? strtol(old, NULL, 10) : 0;
		free(old);
		if (pid == getpid())
			return 0;	/* taken before an upgrade ran the new pkg in its place */
		if (pid > 0 && (kill(pid, 0) == 0 || errno == EPERM)) {
			warn("another pkg is running (process %ld)", pid);
			return -1;
		}
		unlink(lockpath);	/* left by a pkg that's gone */
	}
	warn("can't make %s: %s", lockpath, strerror(errno));
	return -1;
}

void
unlock(void)
{
	if (lockpath)
		unlink(lockpath);
}

volatile int interrupted;
static volatile int held;	/* how many holds are not yet released */
static const char *partial;	/* the download in hand, */
static volatile int havepartial;	/* which a signal looks at only while this is set */

/* Ends pkg by signal sig, which its shell then sees it died of */
static void
quit(int sig)
{
	if (havepartial)
		unlink(partial);
	unlock();
	signal(sig, SIG_DFL);
	kill(getpid(), sig);
}

static void
stop(int sig)
{
	if (held)
		interrupted = sig;
	else
		quit(sig);	/* the signal ends pkg as this handler returns */
}

/*
 * A signal that is ignored as pkg starts stays ignored, as for a pkg run in the
 * background. The handler is set without SA_RESTART, so that a read the signal interrupts
 * returns, and pkg sees interrupted at once.
 */
void
catch_signals(void)
{
	static const int sigs[] = { SIGHUP, SIGINT, SIGTERM };
	struct sigaction sa, was;
	int i;

	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = stop;
	sigemptyset(&sa.sa_mask);
	for (i = 0; i < 3; i++)
		if (sigaction(sigs[i], NULL, &was) == 0 && was.sa_handler != SIG_IGN)
			sigaction(sigs[i], &sa, NULL);
}

void
hold(void)
{
	held++;
}

void
release(void)
{
	if (--held == 0 && interrupted) {
		quit(interrupted);
		_exit(1);
	}
}

void
downloading(const char *path)
{
	havepartial = 0;
	partial = path;
	havepartial = path != NULL;
}

char *
size_str(long n)
{
	static char buf[24];

	if (n < 1024)
		snprintf(buf, sizeof(buf), "%ld B", n);
	else if (n < 1048576L)
		snprintf(buf, sizeof(buf), "%ld KiB", (n + 512) / 1024);
	else
		snprintf(buf, sizeof(buf), "%ld.%ld MiB", n / 1048576L, n % 1048576L * 10 / 1048576L);
	return buf;
}

void
datestr(long t, char *out)
{
	static const char mdays[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
	long days = t / 86400, s = t % 86400, y;
	int m, n, leap;

	for (y = 1970;; y++) {
		leap = (y % 4 == 0 && y % 100) || y % 400 == 0;
		if (days < 365 + leap)
			break;
		days -= 365 + leap;
	}
	for (m = 0;; m++) {
		n = mdays[m] + (m == 1 && leap);
		if (days < n)
			break;
		days -= n;
	}
	snprintf(out, 21, "%04ld-%02d-%02ld %02ld:%02ld UTC", y, m + 1, days + 1, s / 3600,
		s % 3600 / 60);
}

/* The little regular expressions of Kernighan and Pike's grep, without case */
static int here(const char *re, const char *s);

static int
lower(int c)
{
	return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

static int
star(int c, const char *re, const char *s)
{
	for (;;) {
		if (here(re, s))
			return 1;
		if (!*s || (c != '.' && lower(*s) != lower(c)))
			return 0;
		s++;
	}
}

static int
here(const char *re, const char *s)
{
	if (!*re)
		return 1;
	if (re[1] == '*')
		return star(re[0], re + 2, s);
	if (re[0] == '$' && !re[1])
		return !*s;
	if (*s && (re[0] == '.' || lower(re[0]) == lower(*s)))
		return here(re + 1, s + 1);
	return 0;
}

int
match(const char *re, const char *s)
{
	if (*re == '^')
		return here(re + 1, s);
	do
		if (here(re, s))
			return 1;
	while (*s++);
	return 0;
}

void
freev(char **v)
{
	char **p;

	for (p = v; p && *p; p++)
		free(*p);
	free(v);
}

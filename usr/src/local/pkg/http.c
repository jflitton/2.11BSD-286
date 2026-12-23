/*
 * HTTP/1.1 GET, plain HTTP only, one request per connection. Names are looked up by the
 * C library, in /etc/hosts and with the servers in /etc/resolv.conf. Every wait for the
 * server has a timeout, so a dead server or network can't leave pkg hanging.
 *
 * A file:///PATH address, as FreeBSD's pkg has, is read from this system's own disk.
 */
#include "pkg.h"
#include "http.h"

#define CONNECT_SECS	20
#define READ_SECS	60

struct sink {
	int fd;			/* or -1: to buf */
	blake2s_ctx *hash;
	char *buf;
	size_t len, cap, max;
	long total, expect;
	const char *label;
	long shown;		/* when progress was last shown, in ms */
};

struct conn {
	int fd;
	unsigned char buf[4096];
	int pos, len;
};

static long
now_ms(void)
{
	struct timeval tv;

	gettimeofday(&tv, NULL);
	return tv.tv_sec * 1000L + tv.tv_usec / 1000;
}

/* wait until fd can be read (or written); -1 with errno ETIMEDOUT if it can't in time */
static int
await(int fd, int writing, int secs)
{
	fd_set set;
	struct timeval tv;
	int r;

	do {
		FD_ZERO(&set);
		FD_SET(fd, &set);
		tv.tv_sec = secs;
		tv.tv_usec = 0;
		r = select(fd + 1, writing ? NULL : &set, writing ? &set : NULL, NULL, &tv);
	} while (r < 0 && errno == EINTR);
	if (r == 0)
		errno = ETIMEDOUT;
	return r > 0 ? 0 : -1;
}

static int
resolve(const char *host, unsigned long *addr)
{
	struct hostent *h;
	uint32_t a;

	/* 2.11BSD's gethostbyname takes only names, so a dotted quad is read here. */
	if ((a = inet_addr(host)) != (uint32_t)-1) {
		*addr = ntohl(a);
		return 0;
	}
	h = gethostbyname(host);
	if (!h || h->h_addrtype != AF_INET || h->h_length != 4) {
		warn("can't look up %s", host);
		return -1;
	}
	*addr = (unsigned long)(unsigned char)h->h_addr[0] << 24 |
		(unsigned long)(unsigned char)h->h_addr[1] << 16 |
		(unsigned long)(unsigned char)h->h_addr[2] << 8 | (unsigned char)h->h_addr[3];
	return 0;
}

static int
dial(const char *host, unsigned port)
{
	struct sockaddr_in sin;
	unsigned long addr;
	int fd, on = 1, off = 0, err = 0, r;
	socklen_t len = sizeof(err);

	if (resolve(host, &addr) < 0)
		return -1;
	if ((fd = socket(AF_INET, SOCK_STREAM, 0)) < 0) {
		warn("can't make a socket: %s", strerror(errno));
		return -1;
	}
	memset(&sin, 0, sizeof(sin));
	sin.sin_family = AF_INET;
	sin.sin_port = htons(port);
	sin.sin_addr.s_addr = htonl(addr);
	ioctl(fd, FIONBIO, &on);
	r = connect(fd, (struct sockaddr *)&sin, sizeof(sin));
	if (r < 0 && errno == EINPROGRESS) {
		if (await(fd, 1, CONNECT_SECS) == 0 &&
		    getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) == 0)
			r = err ? (errno = err, -1) : 0;
	}
	if (r < 0) {
		warn("can't connect to %s port %u: %s", host, port, strerror(errno));
		close(fd);
		return -1;
	}
	ioctl(fd, FIONBIO, &off);
	return fd;
}

static int
fill(struct conn *c)
{
	ssize_t n;

	if (await(c->fd, 0, READ_SECS) < 0)
		return -1;
	if ((n = recv(c->fd, c->buf, sizeof(c->buf), 0)) < 0)
		return -1;
	c->pos = 0;
	c->len = n;
	return n;
}

/* a line without its CRLF, or NULL at the end or on an error */
static char *
getline_(struct conn *c, char *line, int max)
{
	int n = 0;

	for (;;) {
		if (c->pos == c->len && fill(c) <= 0)
			return NULL;
		while (c->pos < c->len) {
			char ch = c->buf[c->pos++];

			if (ch == '\n') {
				if (n && line[n - 1] == '\r')
					n--;
				line[n] = 0;
				return line;
			}
			if (n < max - 1)
				line[n++] = ch;
		}
	}
}

static void
progress(struct sink *s, int done)
{
	long t = now_ms();
	char line[100];

	if (!s->label || !isatty(2) || (!done && t - s->shown < 500))
		return;
	s->shown = t;
	if (s->expect > 0)
		snprintf(line, sizeof(line), "\r%s: %3d%%  %s ", s->label,
			(int)(s->total * 100 / s->expect), size_str(s->expect));
	else
		snprintf(line, sizeof(line), "\r%s: %s ", s->label, size_str(s->total));
	write(2, line, strlen(line));
	if (done)
		write(2, "\n", 1);
}

static int
put(struct sink *s, const unsigned char *p, size_t n)
{
	if (s->hash)
		blake2s_update(s->hash, p, n);
	s->total += n;
	if (s->fd >= 0) {
		while (n > 0) {
			ssize_t w = write(s->fd, p, n);

			if (w <= 0) {
				warn("can't save the download: %s", w < 0 ? strerror(errno) :
					"disk full?");
				return -1;
			}
			p += w, n -= w;
		}
	} else {
		if (s->len + n > s->max) {
			warn("the server sent more than expected");
			return -1;
		}
		if (s->len + n + 1 > s->cap) {	/* (max is well under 32K: no overflow) */
			s->cap = s->len + n + 1 < s->max / 2 ? (s->len + n + 1) * 2 : s->max + 1;
			s->buf = xrealloc(s->buf, s->cap);
		}
		memcpy(s->buf + s->len, p, n);
		s->len += n;
	}
	progress(s, 0);
	return 0;
}

/* n bytes of body, or (n < 0) all there is */
static int
body(struct conn *c, struct sink *s, long n)
{
	while (n != 0) {
		long take;

		if (c->pos == c->len) {
			int r = fill(c);

			if (r < 0) {
				warn("the connection failed: %s", strerror(errno));
				return -1;
			}
			if (r == 0) {
				if (n < 0)
					return 0;
				warn("the connection closed before the end of the file");
				return -1;
			}
		}
		take = c->len - c->pos;
		if (n >= 0 && take > n)
			take = n;
		if (put(s, c->buf + c->pos, take) < 0)
			return -1;
		c->pos += take;
		if (n > 0)
			n -= take;
	}
	return 0;
}

static int
chunked(struct conn *c, struct sink *s)
{
	char line[256];

	for (;;) {
		char *end;
		long n;

		if (!getline_(c, line, sizeof(line)))
			goto broken;
		n = strtol(line, &end, 16);
		if (end == line || n < 0)
			goto broken;
		if (n == 0)
			break;
		if (body(c, s, n) < 0)
			return -1;
		if (!getline_(c, line, sizeof(line)) || line[0])
			goto broken;
	}
	while (getline_(c, line, sizeof(line)) && line[0])
		;		/* trailers */
	return 0;
broken:
	warn("bad reply from the server");
	return -1;
}

static int
parseurl(const char *url, char *host, int hostmax, unsigned *port, const char **path)
{
	const char *h, *e;
	long p;

	if (!strncmp(url, "https:", 6)) {
		warn("%s: pkg can't use HTTPS; give the server's http:// address", url);
		return -1;
	}
	if (strncmp(url, "http://", 7)) {
		warn("%s: not an http:// or file:/// address", url);
		return -1;
	}
	h = url + 7;
	for (e = h; *e && *e != ':' && *e != '/'; e++)
		;
	if (e == h || e - h >= hostmax) {
		warn("%s: the host name is missing or too long", url);
		return -1;
	}
	memcpy(host, h, e - h);
	host[e - h] = 0;
	*port = 80;
	if (*e == ':') {
		p = strtol(e + 1, (char **)&e, 10);	/* (an int is 16 bits on the 286) */
		if (p <= 0 || p > 65535 || (*e && *e != '/')) {
			warn("%s: bad port number", url);
			return -1;
		}
		*port = (unsigned)p;
	}
	*path = *e ? e : "/";
	return 0;
}

const char *
filepath(const char *url)
{
	return strncmp(url, "file:///", 8) ? NULL : url + 7;
}

/* get, for a file on this system */
static int
getfile(const char *path, struct sink *s, int quiet_404)
{
	static unsigned char buf[1024];
	ssize_t n = 0;
	int fd = open(path, O_RDONLY), ret = 0;

	if (fd < 0) {
		if (errno == ENOENT && quiet_404)
			return -2;
		warn("can't read %s: %s", path, strerror(errno));
		return -1;
	}
	while (ret == 0 && (n = read(fd, buf, sizeof(buf))) > 0)
		ret = put(s, buf, n);
	if (n < 0) {
		warn("can't read %s: %s", path, strerror(errno));
		ret = -1;
	}
	close(fd);
	return ret;
}

static int
get(const char *url, struct sink *s, int quiet_404)
{
	char host[256], line[1024], answer[64], *where = NULL, *cur;
	int redirects, ret = -1;

	if (filepath(url))
		return getfile(filepath(url), s, quiet_404);
	cur = xstrdup(url);
	for (redirects = 0; redirects < 5; redirects++) {
		static struct conn c;
		const char *path;
		char *req, *hostport;
		unsigned port;
		int status, is_chunked = 0;
		long length = -1;
		ssize_t n, w;

		if (parseurl(cur, host, sizeof(host), &port, &path) < 0)
			break;
		if ((c.fd = dial(host, port)) < 0)
			break;
		c.pos = c.len = 0;
		hostport = port == 80 ? xstrdup(host) : xsprintf("%s:%u", host, port);
		req = xsprintf("GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: pkg/%s (2.11BSD)\r\n"
			"Accept-Encoding: identity\r\nConnection: close\r\n\r\n", path,
			hostport, PKG_VERSION);
		free(hostport);
		for (n = 0, w = 0; n < (ssize_t)strlen(req); n += w)
			if ((w = send(c.fd, req + n, strlen(req) - n, 0)) <= 0)
				break;
		free(req);
		if (w <= 0 || !getline_(&c, line, sizeof(line)) ||
		    strncmp(line, "HTTP/1.", 7) || !line[8] ||
		    (status = strtol(line + 9, NULL, 10)) < 100) {
			warn("%s: bad answer from %s", cur, host);
			close(c.fd);
			break;
		}
		/* The headers are read into line, so the status text is kept here. */
		strncpy(answer, line + 9, sizeof(answer) - 1);
		answer[sizeof(answer) - 1] = 0;
		free(where);
		where = NULL;
		while (getline_(&c, line, sizeof(line)) && line[0]) {
			char *v = strchr(line, ':'), *k;

			if (!v)
				continue;
			*v++ = 0;
			while (*v == ' ' || *v == '\t')
				v++;
			for (k = line; *k; k++)
				if (*k >= 'A' && *k <= 'Z')
					*k += 32;
			if (!strcmp(line, "content-length"))
				length = strtol(v, NULL, 10);
			else if (!strcmp(line, "transfer-encoding") && strstr(v, "chunked"))
				is_chunked = 1;
			else if (!strcmp(line, "location"))
				where = xstrdup(v);
		}
		if (status >= 300 && status < 400 && where) {
			close(c.fd);
			if (where[0] == '/') {
				char *abs = xsprintf("http://%s:%u%s", host, port, where);

				free(where);
				where = abs;
			}
			if (!strncmp(where, "https:", 6)) {
				warn("%s redirects to HTTPS, which pkg can't use", cur);
				break;
			}
			free(cur);
			cur = where;
			where = NULL;
			continue;
		}
		if (status != 200) {
			if (status != 404 || !quiet_404)
				warn("%s: the server answered %s", cur, answer);
			close(c.fd);
			ret = status == 404 ? -2 : -1;
			break;
		}
		s->expect = length;
		ret = is_chunked ? chunked(&c, s) : body(&c, s, length);
		close(c.fd);
		progress(s, 1);
		break;
	}
	if (redirects == 5)
		warn("%s: too many redirects", url);
	free(where);
	free(cur);
	return ret;
}

int
http_file(const char *url, int fd, blake2s_ctx *h, long *size, const char *label)
{
	struct sink s;
	int r;

	memset(&s, 0, sizeof(s));
	s.fd = fd;
	s.hash = h;
	s.label = label;
	r = get(url, &s, 0);
	*size = s.total;
	return r < 0 ? -1 : 0;
}

char *
http_mem(const char *url, size_t *len, size_t max, int quiet_404)
{
	struct sink s;

	memset(&s, 0, sizeof(s));
	s.fd = -1;
	s.max = max;
	if (get(url, &s, quiet_404) < 0) {
		free(s.buf);
		return NULL;
	}
	if (!s.buf)
		s.buf = xmalloc(1);
	s.buf[s.len] = 0;
	if (len)
		*len = s.len;
	return s.buf;
}

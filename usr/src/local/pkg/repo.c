/* Servers: settings, the signed package lists, and downloads (docs/pkg-internals.md) */
#include "pkg.h"
#include "defaults.h"
#include "ed25519.h"
#include "http.h"

#define SIGMAX		((size_t)4096)	/* index.sig: a few lines */

/* A server as /etc/pkg.conf gives it, with the keys trusted to sign its list */
struct source {
	char *name, *url;	/* url "" if there's none */
	unsigned char (*keys)[32];
	int nkeys, unsigned_ok;
};

struct conf {
	struct source *s;	/* main first, then the repo lines in order */
	int n;
};

/* url, ending in / */
static char *
slash(const char *url)
{
	return xsprintf("%s%s", url, *url && url[strlen(url) - 1] != '/' ? "/" : "");
}

/* The next word of *p, ended in place; NULL if there are no more */
static char *
word(char **p)
{
	char *s = *p, *w;

	while (*s == ' ' || *s == '\t' || *s == '\r')
		s++;
	if (!*s)
		return NULL;
	for (w = s; *s && *s != ' ' && *s != '\t' && *s != '\r'; s++)
		;
	if (*s)
		*s++ = 0;
	*p = s;
	return w;
}

static struct source *
addsource(struct conf *c, const char *name, const char *url)
{
	struct source *s;

	c->s = xrealloc(c->s, (c->n + 1) * sizeof(*c->s));
	s = &c->s[c->n++];
	memset(s, 0, sizeof(*s));
	s->name = xstrdup(name);
	s->url = slash(url);
	return s;
}

static int
addkey(struct source *s, const char *key)
{
	s->keys = xrealloc(s->keys, (s->nkeys + 1) * sizeof(*s->keys));
	if (unhex(key, s->keys[s->nkeys], 32) < 0)
		return -1;
	s->nkeys++;
	return 0;
}

/* "repo NAME URL [KEY ...] [unsigned]": rest is what follows URL */
static void
addrepo(struct conf *c, const char *path, const char *name, const char *url, char *rest)
{
	struct source *s;
	char *w;
	int i;

	if (!validname(name) || !strcmp(name, MAINSERVER)) {
		warn("%s: repo %s: bad name; ignored", path, name);
		return;
	}
	for (i = 0; i < c->n; i++)
		if (!strcmp(c->s[i].name, name)) {
			warn("%s: two repo lines for %s; second one ignored", path,
				name);
			return;
		}
	s = addsource(c, name, url);
	while ((w = word(&rest)))
		if (!strcmp(w, "unsigned"))
			s->unsigned_ok = 1;
		else if (addkey(s, w) < 0)
			warn("%s: bad key `%s' for repo %s (not 64 hex digits); ignored", path,
				w, name);
}

static void
readconf(struct conf *c)
{
	char *path = rootpath(CONFFILE), *text = readfile(path, NULL, TEXTMAX), *p, *line;
	int i;

	memset(c, 0, sizeof(*c));
	addsource(c, MAINSERVER, DEFAULT_SERVER);
	for (i = 0; default_keys[i]; i++)
		addkey(&c->s[0], default_keys[i]);
	p = text;
	while ((line = nextline(&p))) {
		char *k, *v, *url, *end;

		if ((end = strchr(line, '#')))
			*end = 0;
		if (!(k = word(&line)))
			continue;
		v = word(&line);
		if (!strcmp(k, "server") && v && !word(&line)) {
			free(c->s[0].url);
			c->s[0].url = slash(v);
		} else if (!strcmp(k, "key") && v && !word(&line)) {
			if (addkey(&c->s[0], v) < 0)
				warn("%s: bad key `%s' (not 64 hex digits); ignored", path, v);
		} else if (!strcmp(k, "unsigned") && !v) {
			c->s[0].unsigned_ok = 1;
		} else if (!strcmp(k, "repo") && v && (url = word(&line))) {
			addrepo(c, path, v, url, line);
		} else
			warn("%s: `%s' not understood; ignored", path, k);
	}
	free(text);
	free(path);
}

static void
freeconf(struct conf *c)
{
	int i;

	for (i = 0; i < c->n; i++) {
		free(c->s[i].name);
		free(c->s[i].url);
		free(c->s[i].keys);
	}
	free(c->s);
}

static int
trusted(struct source *s, const unsigned char *pk)
{
	int i;

	for (i = 0; i < s->nkeys; i++)
		if (!memcmp(s->keys[i], pk, 32))
			return 1;
	return 0;
}

/*
 * The key, in hex, that signed the index with one of sigs' lines, if it's one trusted for s;
 * otherwise NULL. d is the index's BLAKE2s hash, which is what is signed: the SHA-512 inside
 * Ed25519, which is slow on the 286, then hashes those 32 bytes and not the whole list.
 */
static char *
checksig(struct source *s, const unsigned char *d, char *sigs)
{
	char *line;

	while ((line = nextline(&sigs))) {
		unsigned char pk[32], sig[64];
		char *f[3];

		if (splittab(line, f, 3) != 3 || strcmp(f[0], "ed25519") ||
		    unhex(f[1], pk, 32) || unhex(f[2], sig, 64))
			continue;
		if (trusted(s, pk) && ed25519_verify(sig, d, 32, pk) == 0)
			return xstrdup(f[1]);
	}
	return NULL;
}

/*
 * The most packages the lists may name together: their entries are one array, which on the
 * 286 must fit in a segment, some 1,500 of them.
 */
static int
maxavail(void)
{
	size_t m = (size_t)-1 / sizeof(struct avail);

	return m < 30000 ? (int)m : 30000;
}

/*
 * Reads server s's list from path a line at a time, setting s->date, and adds its packages
 * to the end of ix, or with ix NULL only checks them. Each package has its own copy of its
 * line, which its strings point into, so a list may be any size. The number of packages, or
 * -1 having said why the list is no good; -2, saying nothing, if path can't be read.
 */
static int
readlist(const char *path, struct index *ix, struct server *s)
{
	struct reader r;
	char *line, *end;
	int len, lineno = 2, n = 0, ret = -1, cap = ix ? ix->n : 0, last = -1;

	if (openreader(&r, path) < 0)
		return -2;
	line = xmalloc(LINEMAX);
	if (readline(&r, line, LINEMAX) < 0 || strncmp(line, "pkg-index ", 10)) {
		warn("%s: not a package list", s->url);
		goto out;
	}
	if (strtol(line + 10, NULL, 10) > INDEX_FORMAT) {
		warn("the package list from %s is for a newer pkg; upgrade pkg", s->url);
		goto out;
	}
	if (readline(&r, line, LINEMAX) < 0 || strncmp(line, "date ", 5) ||
	    (s->date = strtol(line + 5, &end, 10)) <= 0 || *end) {
		warn("the package list from %s has no date", s->url);
		goto out;
	}
	while ((len = readline(&r, line, LINEMAX)) != -1) {
		struct avail a;
		char *f[8], *copy;
		int nf = 0;

		lineno++;
		/* What the package on the line before needs, where a version matters. The
		   eighth field has only the names, as pkg 1.0 refuses a whole list for
		   anything else there, and has to read the list to upgrade itself. So a line
		   that this pkg can't read is no reason to refuse the list either: the
		   package's own format says whether pkg can install it. */
		if (len > 7 && !strncmp(line, "#needs ", 7) && ix && last >= 0 &&
		    validneeds(line + 7)) {
			free(ix->a[last].m.extra);
			ix->a[last].m.extra = xsprintf("%s\n", line + 1);
		}
		last = -1;
		if (len == 0 || *line == '#')
			continue;
		memset(&a, 0, sizeof(a));
		copy = len < 0 ? NULL : xstrdup(line);
		/* an eighth field names the packages it needs */
		if (!copy || (nf = splittab(copy, f, 8)) < 7 || !validname(f[0]) ||
		    (nf == 8 && !validneeds(f[7])) ||
		    !validversion(f[1]) || (a.size = strtol(f[2], &end, 10)) < 0 || *end ||
		    (a.m.flatsize = strtol(f[3], &end, 10)) < 0 || *end || strlen(f[4]) != 64 ||
		    validpath(f[5]) || strchr(f[5], ':')) {
			warn("bad line %d in the package list from %s", lineno, s->url);
			free(copy);
			goto out;
		}
		n++;
		if (!ix) {
			free(copy);
			continue;
		}
		a.m.name = f[0];	/* copy itself */
		a.m.version = f[1];
		a.m.comment = f[6];
		a.hash = f[4];
		a.file = f[5];
		a.s = s;
		if (ix->n == cap) {
			if (cap == maxavail()) {
				warn("too many packages in the package lists (%d at most)", cap);
				free(copy);
				goto out;
			}
			cap = cap ? 2 * cap : 64;
			if (cap > maxavail())
				cap = maxavail();
			ix->a = xrealloc(ix->a, cap * sizeof(*ix->a));
		}
		if (nf == 8 && *f[7])
			a.m.extra = xsprintf("needs %s\n", f[7]);
		last = ix->n;
		ix->a[ix->n++] = a;
	}
	ret = n;
out:
	free(line);
	closereader(&r);
	return ret;
}

static char *
listpath(const char *name)
{
	return xsprintf("%s%s/lists/%s", root, PKGDIR, name);
}

/* Whether files a and b hold the same bytes */
static int
samefiles(const char *a, const char *b)
{
	static char ba[512], bb[512];
	int fa = open(a, O_RDONLY), fb = open(b, O_RDONLY), same = fa >= 0 && fb >= 0;
	ssize_t na, nb;

	while (same) {
		na = read(fa, ba, sizeof(ba));
		nb = read(fb, bb, sizeof(bb));
		if (na != nb || na < 0 || memcmp(ba, bb, na))
			same = 0;
		else if (na == 0)
			break;
	}
	if (fa >= 0)
		close(fa);
	if (fb >= 0)
		close(fb);
	return same;
}

/* File path's BLAKE2s hash, in d, and its size: -1 if it can't be read */
static int
hashfile(const char *path, unsigned char *d, long *size)
{
	static unsigned char buf[1024];
	blake2s_ctx c;
	ssize_t n;
	int fd = open(path, O_RDONLY);

	if (fd < 0)
		return -1;
	blake2s_init(&c);
	*size = 0;
	while ((n = read(fd, buf, sizeof(buf))) > 0) {
		blake2s_update(&c, buf, n);
		*size += n;
	}
	close(fd);
	if (n < 0)
		return -1;
	blake2s_final(&c, d);
	return 0;
}

/*
 * Gets s's package list into lists/: 0, or -1 having said why. was is what pkg had from
 * s, if anything; now gets the new list's key and date. A list that hasn't changed isn't
 * checked again, if its key is still trusted; one older than the list pkg has from the
 * same address is refused, as someone may be sending an old list to keep updates away.
 * force does both anyway.
 */
static int
getlist(struct source *s, struct server *was, int force, struct server *now)
{
	unsigned char pk[32], d[32];
	char *path, *tmp, *url, *sigs = NULL;
	long size;
	int fd, n, ret = -1, here = was && !strcmp(was->url, s->url);

	say("Updating %s repository catalogue...\n", s->name);
	path = listpath(s->name);
	tmp = xsprintf("%s.new", path);
	url = xsprintf("%sindex", s->url);
	if ((fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644)) < 0) {
		warn("can't save the package list in %s: %s", tmp, strerror(errno));
		goto out;
	}
	n = http_file(url, fd, NULL, &size, NULL);
	if (close(fd) < 0 && n == 0) {
		warn("can't save the package list in %s: %s", tmp, strerror(errno));
		n = -1;
	}
	if (n < 0)
		goto out;
	if (here && !force && samefiles(path, tmp) && (was->key ?
	    unhex(was->key, pk, 32) == 0 && trusted(s, pk) : s->unsigned_ok)) {
		say("%s repository is up to date.\n", s->name);
		now->key = was->key ? xstrdup(was->key) : NULL;
		now->date = was->date;
		ret = 0;
		goto out;
	}
	if (hashfile(tmp, d, &size) < 0) {
		warn("can't read %s: %s", tmp, strerror(errno));
		goto out;
	}
	free(url);
	url = xsprintf("%sindex.sig", s->url);
	sigs = http_mem(url, NULL, SIGMAX, 1);
	now->key = sigs ? checksig(s, d, sigs) : NULL;
	if (!now->key && !s->unsigned_ok) {
		if (!strcmp(s->name, MAINSERVER))
			warn("the package list from %s is not signed by a trusted key.\n"
				"If you trust that server, add its key to %s, or add an\n"
				"unsigned line to accept the list without a signature (see pkg(8)).",
				s->url, CONFFILE);
		else
			warn("the package list from %s is not signed by a trusted key for %s.\n"
				"If you trust that server, add its key to its repo line in %s,\n"
				"or add unsigned there to accept it without a signature (see pkg(8)).",
				s->url, s->name,
				CONFFILE);
		goto out;
	}
	now->name = s->name;
	now->url = s->url;
	if ((n = readlist(tmp, NULL, now)) < 0) {
		if (n == -2)
			warn("can't read %s: %s", tmp, strerror(errno));
		goto out;
	}
	if (here && !force && now->date < was->date) {
		warn("the package list from %s is older than the one pkg has: refused.\n"
			"It may have been sent to hide updates from you.  Type `pkg update -f'\n"
			"to accept it.", s->url);
		goto out;
	}
	if (rename(tmp, path) < 0) {
		warn("can't save the package list in %s: %s", path, strerror(errno));
		goto out;
	}
	say("%s repository update completed. %d package%s processed.\n", s->name, n,
		n == 1 ? "" : "s");
	if (!now->key)
		warn("the package list from %s is not signed: its packages can't be checked", s->name);
	ret = 0;
out:
	unlink(tmp);
	free(tmp);
	if (ret < 0) {
		free(now->key);
		now->key = NULL;
	}
	free(url);
	free(sigs);
	free(path);
	return ret;
}

/* The servers whose lists pkg has: ix->ns is 0 if there are none yet. -1 having said why
   if the file saying what they are is damaged. */
static int
readservers(struct index *ix)
{
	char *path = rootpath(PKGDIR "/servers"), *text, *p, *line;
	int ret = 0;

	memset(ix, 0, sizeof(*ix));
	text = readfile(path, NULL, TEXTMAX);
	p = text;
	while ((line = nextline(&p))) {
		struct server *s;
		char *f[4];

		if (splittab(line, f, 4) != 4 || !validname(f[0]) ||
		    (strncmp(f[1], "http://", 7) && !filepath(f[1]))) {
			warn("%s is damaged; type `pkg update' to replace it", path);
			ret = -1;
			break;
		}
		ix->s = xrealloc(ix->s, (ix->ns + 1) * sizeof(*ix->s));
		s = &ix->s[ix->ns++];
		memset(s, 0, sizeof(*s));
		s->name = xstrdup(f[0]);
		s->url = xstrdup(f[1]);
		s->key = strcmp(f[2], "unsigned") ? xstrdup(f[2]) : NULL;
		s->date = strtol(f[3], NULL, 10);
	}
	free(text);
	free(path);
	return ret;
}

static void
freeservers(struct index *ix)
{
	int i;

	for (i = 0; i < ix->ns; i++) {
		free(ix->s[i].name);
		free(ix->s[i].url);
		free(ix->s[i].key);
	}
	for (i = 0; i < ix->n; i++) {
		free(ix->a[i].m.name);	/* the copy of its line */
		free(ix->a[i].m.extra);
	}
	free(ix->s);
	free(ix->a);
}

/* removes a list from lists/ that's not one of the servers' */
static int
prune(const char *name, void *arg)
{
	if (!findserver(arg, name)) {
		char *path = listpath(name);

		unlink(path);
		free(path);
	}
	return 0;
}

/* A line of the servers file, after text */
static char *
serverline(char *text, const char *name, const char *url, const char *key, long date)
{
	char *t = xsprintf("%s%s\t%s\t%s\t%ld\n", text, name, url, key ? key : "unsigned",
		date);

	free(text);
	return t;
}

/*
 * Gets every server's list. One that can't be had leaves what pkg had from that server
 * before, so a server being down doesn't take its packages away; one that's no longer in
 * /etc/pkg.conf is dropped.
 */
int
update(int force)
{
	struct conf c;
	struct index old, now;
	char *text = xstrdup(""), *path, *dir;
	int i, n = 0, ret = 0;

	readconf(&c);
	for (i = 0; i < c.n; i++)
		n += *c.s[i].url != 0;
	if (!n) {
		warn("no repository to get packages from; add a server line to %s", CONFFILE);
		free(text);
		freeconf(&c);
		return -1;
	}
	readservers(&old);
	dir = rootpath(PKGDIR "/lists");
	mkdirs(dir, 0755, NULL, NULL);
	for (i = 0; i < c.n; i++) {
		struct source *s = &c.s[i];
		struct server *was = findserver(&old, s->name), sv;

		if (!*s->url)
			continue;
		memset(&sv, 0, sizeof(sv));
		if (getlist(s, was, force, &sv) == 0)
			text = serverline(text, s->name, s->url, sv.key, sv.date);
		else {
			ret = -1;
			if (was) {
				text = serverline(text, was->name, was->url, was->key, was->date);
				warn("using the old package list from %s", s->name);
			}
		}
		free(sv.key);
	}
	path = rootpath(PKGDIR "/servers");
	hold();
	if (writefile(path, text, strlen(text)) < 0) {
		warn("can't save %s: %s", path, strerror(errno));
		ret = -1;
	} else if (readservers(&now) == 0) {
		listdir(dir, prune, &now);
		freeservers(&now);
	}
	release();
	if (ret == 0)
		say("All repositories are up to date.\n");
	free(path);
	free(dir);
	free(text);
	freeservers(&old);
	freeconf(&c);
	return ret;
}

int
loadindex(struct index *ix)
{
	int i;

	if (readservers(ix) < 0)
		return -1;
	if (ix->ns == 0) {
		warn("no package list yet; type `pkg update' to get one");
		return -1;
	}
	for (i = 0; i < ix->ns; i++) {
		struct server *s = &ix->s[i];
		char *path = listpath(s->name);
		int r = readlist(path, ix, s);

		free(path);
		if (r == -2)
			warn("the package list from %s is missing; type `pkg update' to get it", s->name);
		if (r < 0)
			return -1;
	}
	return 0;
}

struct server *
findserver(struct index *ix, const char *name)
{
	int i;

	for (i = 0; i < ix->ns; i++)
		if (!strcmp(ix->s[i].name, name))
			return &ix->s[i];
	return NULL;
}

struct avail *
findavail(struct index *ix, const char *name, struct server *s)
{
	struct avail *best = NULL;
	int i;

	for (i = 0; i < ix->n; i++) {
		struct avail *a = &ix->a[i];

		if (best && a->s != best->s)
			break;		/* the first server that has it is the one */
		if ((!s || a->s == s) && !strcmp(a->m.name, name) &&
		    (!best || vercmp(a->m.version, best->m.version) > 0))
			best = a;
	}
	return best;
}

/* Whether a file of this size and hash is the one the list gives for a */
static int
aslisted(struct avail *a, long size, const unsigned char *d)
{
	char sum[65];

	hex(d, 32, sum);
	return size == a->size && !strcmp(sum, a->hash);
}

/* fetch_package from a file:/// repository: the file is used where it is */
static int
check_package_file(struct avail *a, const char *url, char **path)
{
	const char *p = filepath(url);
	unsigned char d[32];
	long size;

	if (hashfile(p, d, &size) < 0)
		warn("can't read %s: %s", p, strerror(errno));
	else if (!aslisted(a, size, d))
		warn("%s does not match the package list.\n"
			"The file is damaged, or has changed since the last `pkg update'.", p);
	else {
		*path = xstrdup(p);
		return 1;
	}
	return -1;
}

int
fetch_package(struct avail *a, const char *prefix, char **path)
{
	char *dir, *url = xsprintf("%s%s", a->s->url, a->file), *part, *label;
	unsigned char d[32];
	blake2s_ctx hash;
	long size;
	int fd, r;

	if (filepath(url)) {
		r = check_package_file(a, url, path);
		free(url);
		return r;
	}
	dir = rootpath(PKGDIR "/download");
	mkdirs(dir, 0755, NULL, NULL);
	*path = xsprintf("%s/%s-%s.pkg", dir, a->m.name, a->m.version);
	part = xsprintf("%s.part", *path);
	label = xsprintf("%sFetching %s-%s.pkg", prefix, a->m.name, a->m.version);
	free(dir);
	if ((fd = open(part, O_WRONLY | O_CREAT | O_TRUNC, 0644)) < 0) {
		warn("can't make %s: %s", part, strerror(errno));
		r = -1;
	} else {
		downloading(part);
		blake2s_init(&hash);
		r = http_file(url, fd, &hash, &size, label);
		if (close(fd) < 0 && r == 0) {
			warn("can't save %s: %s", part, strerror(errno));
			r = -1;
		}
	}
	if (r == 0) {
		blake2s_final(&hash, d);
		if (!aslisted(a, size, d)) {
			warn("%s does not match the package list.\n"
				"The download was damaged, or the server has changed since the last\n"
				"`pkg update'.", url);
			r = -1;
		} else if (rename(part, *path) < 0) {
			warn("can't rename %s: %s", part, strerror(errno));
			r = -1;
		}
	}
	/* a signal now removes the package, until the caller has installed it; and if
	   the signal comes right here, the next pkg removes what is left (recover) */
	downloading(r < 0 ? NULL : *path);
	if (r < 0) {
		unlink(part);
		free(*path);
		*path = NULL;
	}
	free(part);
	free(url);
	free(label);
	return r;
}

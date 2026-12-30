/* Package descriptions, and the records of installed packages (docs/pkg-internals.md) */
#include "pkg.h"

/* One "key value" line into m. Keys it doesn't know go to m->extra. */
static int
metaline(struct meta *m, char *line, const char **err)
{
	char *v = strchr(line, ' ');

	if (!*line || *line == '#')
		return 0;
	if (!v) {
		*err = "a line has no value";
		return -1;
	}
	*v++ = 0;
	if (!strcmp(line, "format")) {
		if ((m->format = strtol(v, NULL, 10)) > FORMAT) {
			*err = "needs a newer pkg; type `pkg upgrade pkg'";
			return -1;
		}
	} else if ((!strcmp(line, "shell") || !strcmp(line, "config") ||
	    !strcmp(line, "kernel")) && (*v != '/' || validpath(v + 1))) {
		*err = "a shell, config or kernel path must start with /";
		return -1;
	} else if (!strcmp(line, "needs") && !validneeds(v)) {
		*err = "a needs line must name packages";
		return -1;
	} else if (!strcmp(line, "name")) {
		free(m->name);
		m->name = xstrdup(v);
	} else if (!strcmp(line, "version")) {
		free(m->version);
		m->version = xstrdup(v);
	} else if (!strcmp(line, "comment")) {
		free(m->comment);
		m->comment = xstrdup(v);
	} else if (!strcmp(line, "abi")) {
		free(m->abi);
		m->abi = xstrdup(v);
	} else if (!strcmp(line, "flatsize")) {
		m->flatsize = strtol(v, NULL, 10);
	} else if (!strcmp(line, "installed") || !strcmp(line, "from") ||
	    !strcmp(line, "server")) {
		*err = "installed, from and server lines are not allowed";
		return -1;
	} else {
		/* added to the end: made again by printf, the lines before took the
		   286 more than all else in reading a record's first lines */
		size_t o = m->extra ? strlen(m->extra) : 0, k = strlen(line), n = strlen(v);
		char *p;

		m->extra = xrealloc(m->extra, o + k + n + 3);
		p = m->extra + o;
		memcpy(p, line, k);
		p[k] = ' ';
		memcpy(p + k + 1, v, n);
		p[k + 1 + n] = '\n';
		p[k + 2 + n] = 0;
	}
	return 0;
}

static int
checkmeta(struct meta *m, const char **err)
{
	if (!m->name || !validname(m->name))
		*err = "missing or bad name";
	else if (!m->version || !validversion(m->version))
		*err = "missing or bad version";
	else if (!m->comment)
		*err = "no comment line";
	else if (!m->abi)
		*err = "no abi line";
	else
		return 0;
	return -1;
}

int
parsemeta(char *text, struct meta *m, const char **err)
{
	char *line;
	int format = 0;

	memset(m, 0, sizeof(*m));
	while ((line = nextline(&text))) {
		if (!strncmp(line, "format ", 7))
			format = 1;
		if (metaline(m, line, err) < 0)
			return -1;
	}
	if (!format) {
		*err = "no format line";
		return -1;
	}
	return checkmeta(m, err);
}

void
freemeta(struct meta *m)
{
	free(m->name);
	free(m->version);
	free(m->comment);
	free(m->abi);
	free(m->extra);
	memset(m, 0, sizeof(*m));
}

char **
metavalues(struct meta *m, const char *key)
{
	char **v = xmalloc(sizeof(char *));
	const char *s = m->extra, *e;
	size_t k = strlen(key);
	int n = 0;

	while (s && (e = strchr(s, '\n'))) {
		if (!strncmp(s, key, k) && s[k] == ' ') {
			v = xrealloc(v, (n + 2) * sizeof(char *));
			v[n] = xmalloc(e - s - k);
			memcpy(v[n], s + k + 1, e - s - k - 1);
			v[n++][e - s - k - 1] = 0;
		}
		s = e + 1;
	}
	v[n] = NULL;
	return v;
}

int
metahas(struct meta *m, const char *key, const char *path)
{
	const char *s = m->extra, *e;
	size_t k = strlen(key), n = strlen(path);

	while (s && (e = strchr(s, '\n'))) {
		if (!strncmp(s, key, k) && s[k] == ' ' && s[k + 1] == '/' &&
		    (size_t)(e - s) == k + 2 + n && !strncmp(s + k + 2, path, n))
			return 1;
		s = e + 1;
	}
	return 0;
}

int
ofsystem(struct meta *m)
{
	char **v = metavalues(m, "origin");
	int r = v[0] && !strncmp(v[0], "system/", 7);

	freev(v);
	return r;
}

/* Each string is the package's name. After its NUL comes what is left of name>=version,
   "=version", for needversion, or another NUL. */
char **
metaneeds(struct meta *m)
{
	char **lines = metavalues(m, "needs"), **v = xmalloc(sizeof(char *)), *version;
	const char *p, *e;
	int i, n = 0;

	for (i = 0; lines[i]; i++)
		for (p = lines[i];; p = e) {
			while (*p == ' ')
				p++;
			if (!*p)
				break;
			for (e = p; *e && *e != ' '; e++)
				;
			v = xrealloc(v, (n + 2) * sizeof(char *));
			v[n] = xmalloc(e - p + 2);
			memcpy(v[n], p, e - p);
			v[n][e - p] = v[n][e - p + 1] = 0;
			if ((version = strchr(v[n], '>')))
				*version = 0;
			n++;
		}
	freev(lines);
	v[n] = NULL;
	return v;
}

const char *
needversion(const char *need)
{
	need += strlen(need) + 1;
	return *need == '=' ? need + 1 : NULL;
}

static char *
recordpath(const char *name)
{
	return xsprintf("%s%s/installed/%s", root, PKGDIR, name);
}

void
addentry(struct record *r, struct entry *e)
{
	if (r->n == r->cap) {
		r->cap = r->cap ? 2 * r->cap : 64;
		r->e = xrealloc(r->e, r->cap * sizeof(*r->e));
	}
	r->e[r->n] = *e;
	r->e[r->n].path = xstrdup(e->path);
	r->e[r->n].target = e->target ? xstrdup(e->target) : NULL;
	r->n++;
}

/* Takes m's "config /path" line out, if it has one: the record no longer has path */
static void
unconfig(struct meta *m, const char *path)
{
	char *s = m->extra, *e;
	size_t n = strlen(path);

	for (; s && (e = strchr(s, '\n')); s = e + 1)
		if (!strncmp(s, "config /", 8) && (size_t)(e - s) == 8 + n &&
		    !strncmp(s + 8, path, n)) {
			/* the rest moves down over the line (2.11BSD has no memmove) */
			do
				*s++ = *++e;
			while (*e);
			return;
		}
}

void
dropentry(struct record *r, const char *path)
{
	struct entry *e = findentry(r, path);

	if (!e)
		return;
	unconfig(&r->m, path);
	free(e->path);
	free(e->target);
	for (r->n--; e < r->e + r->n; e++)
		*e = e[1];
	free(r->ix);		/* the entries after it have moved */
	r->ix = NULL;
	r->ixsize = r->ixn = 0;
}

void
dropmarked(struct record *r)
{
	int i, n = 0;

	for (i = 0; i < r->n; i++)
		if (r->e[i].type)
			r->e[n++] = r->e[i];
		else {
			unconfig(&r->m, r->e[i].path);
			free(r->e[i].path);
			free(r->e[i].target);
		}
	r->n = n;
	free(r->ix);		/* the entries have moved */
	r->ix = NULL;
	r->ixsize = r->ixn = 0;
}

static unsigned
pathhash(const char *s)
{
	unsigned h = 0;

	while (*s)
		h = h * 31 + (unsigned char)*s++;
	return h;
}

/*
 * A package may have hundreds of files, and each is looked for as it is
 * installed: a search of them all, each time, took half a minute for one
 * package on a 10 MHz 286.  So a record of more than a few entries is
 * looked in by a hash table of them, made as it is first needed and
 * added to as entries are.
 */
#define IXMAX	16384		/* slots: an int each, in 32K */

struct entry *
findentry(struct record *r, const char *path)
{
	unsigned k;
	int i;

	if (r->n < 16 || r->n >= IXMAX / 2) {
		for (i = 0; i < r->n; i++)
			if (!strcmp(r->e[i].path, path))
				return &r->e[i];
		return NULL;
	}
	if (r->ixsize < 2 * r->n) {	/* none yet, or more than half full */
		free(r->ix);
		for (r->ixsize = 64; r->ixsize < 4 * r->n && r->ixsize < IXMAX; r->ixsize *= 2)
			;
		r->ix = xmalloc(r->ixsize * sizeof(int));
		for (i = 0; i < r->ixsize; i++)
			r->ix[i] = -1;
		r->ixn = 0;
	}
	for (; r->ixn < r->n; r->ixn++) {
		k = pathhash(r->e[r->ixn].path) & (r->ixsize - 1);
		while (r->ix[k] >= 0)
			k = (k + 1) & (r->ixsize - 1);
		r->ix[k] = r->ixn;
	}
	for (k = pathhash(path) & (r->ixsize - 1); (i = r->ix[k]) >= 0;
	    k = (k + 1) & (r->ixsize - 1))
		if (!strcmp(r->e[i].path, path))
			return &r->e[i];
	return NULL;
}

/*
 * A record, or with head only its first lines, which say what the package is and where it
 * came from: its files' lines follow them, and most commands want none of those.
 */
static int
readrec(const char *name, struct record *r, int head)
{
	static char line[LINEMAX];
	char *path = recordpath(name);
	const char *err = NULL;
	struct reader rd;
	int len;

	memset(r, 0, sizeof(*r));
	r->head = head;
	len = openreader(&rd, path);
	free(path);
	if (len < 0)
		return -1;
	while (!err && (len = readline(&rd, line, sizeof(line))) != -1) {
		struct entry e;
		char *f[7];
		int n;

		if (len == -2) {
			err = "a line is too long";
			break;
		}
		if (!(line[0] && line[1] == '\t')) {
			if (!strncmp(line, "installed ", 10))
				r->installed = strtol(line + 10, NULL, 10);
			else if (!strncmp(line, "from ", 5)) {
				free(r->from);
				r->from = xstrdup(line + 5);
			} else if (!strncmp(line, "server ", 7)) {
				free(r->server);
				r->server = xstrdup(line + 7);
			} else
				metaline(&r->m, line, &err);
			continue;
		}
		if (head)
			break;
		memset(&e, 0, sizeof(e));
		e.type = line[0];
		n = splittab(line + 2, f, 7);
		e.path = f[0];
		if (e.type == 'f' && n == 6) {
			e.mode = number(f[1], 8);
			e.uid = number(f[2], 10);
			e.gid = number(f[3], 10);
			e.size = number(f[4], 10);
			e.crc = number(f[5], 16);
		} else if ((e.type == 'l' || e.type == 'h') && n == 2) {
			e.target = f[1];
		} else if (e.type != 'd' || n != 1) {
			err = "a line is not understood";
			break;
		}
		addentry(r, &e);
	}
	closereader(&rd);
	if (!err)
		checkmeta(&r->m, &err);
	if (err) {
		warn("the record of %s is damaged: %s", name, err);
		freerecord(r);
		return -1;
	}
	return 0;
}

int
readrecord(const char *name, struct record *r)
{
	return readrec(name, r, 0);
}

int
readhead(const char *name, struct record *r)
{
	return readrec(name, r, 1);
}

/* line to w, freed */
static void
put(struct writer *w, char *line)
{
	wputs(w, line);
	free(line);
}

int
writerecord(struct record *r)
{
	char *dir = xsprintf("%s%s/installed", root, PKGDIR), *path = recordpath(r->m.name);
	struct writer w;
	int i, ret;

	if (r->head) {		/* its files' lines would be lost */
		warn("the record of %s was read without its files", r->m.name);
		free(dir);
		free(path);
		return -1;
	}
	ret = mkdirs(dir, 0755, NULL, NULL);
	if (ret == 0)
		ret = openwriter(&w, path);
	if (ret == 0) {
		put(&w, xsprintf("format %d\nname %s\nversion %s\ncomment %s\nabi %s\n"
			"flatsize %ld\n", r->m.format, r->m.name, r->m.version, r->m.comment,
			r->m.abi, r->m.flatsize));
		if (r->m.extra)
			wputs(&w, r->m.extra);
		put(&w, xsprintf("installed %ld\nfrom %s\n", r->installed, r->from ? r->from :
			""));
		if (r->server)
			put(&w, xsprintf("server %s\n", r->server));
		for (i = 0; i < r->n; i++) {
			struct entry *e = &r->e[i];

			char t[3], num[48];

			/* a line for each of hundreds of files: only a file's
			   numbers go through printf */
			t[0] = e->type, t[1] = '\t', t[2] = 0;
			wputs(&w, t);
			wputs(&w, e->path);
			if (e->type == 'f') {
				snprintf(num, sizeof(num), "\t%o\t%d\t%d\t%ld\t%08lx",
					(int)(e->mode & 07777), e->uid, e->gid, e->size,
					(unsigned long)e->crc);
				wputs(&w, num);
			} else if (e->type == 'l' || e->type == 'h') {
				wputs(&w, "\t");
				wputs(&w, e->target);
			}
			wputs(&w, "\n");
		}
		ret = closewriter(&w);
	}
	if (ret < 0)
		warn("can't write %s: %s", path, strerror(errno));
	free(dir);
	free(path);
	return ret;
}

void
freerecord(struct record *r)
{
	int i;

	for (i = 0; i < r->n; i++) {
		free(r->e[i].path);
		free(r->e[i].target);
	}
	free(r->e);
	free(r->ix);
	free(r->from);
	free(r->server);
	freemeta(&r->m);
	memset(r, 0, sizeof(*r));
}

struct names {
	char **v;
	int n, cap;
};

static int
addname(const char *name, void *arg)
{
	struct names *l = arg;

	if (!validname(name))
		return 0;	/* a temporary, or not ours */
	if (l->n == l->cap) {
		l->cap = l->cap ? 2 * l->cap : 32;
		l->v = xrealloc(l->v, l->cap * sizeof(char *));
	}
	l->v[l->n++] = xstrdup(name);
	return 0;
}

int
listinstalled(char ***names)
{
	char *dir = xsprintf("%s%s/installed", root, PKGDIR);
	struct names l;
	int i, j;

	memset(&l, 0, sizeof(l));	/* (the system's compiler can't initialize it) */

	listdir(dir, addname, &l);
	free(dir);
	for (i = 1; i < l.n; i++)
		for (j = i; j > 0 && strcmp(l.v[j - 1], l.v[j]) > 0; j--) {
			char *t = l.v[j];

			l.v[j] = l.v[j - 1];
			l.v[j - 1] = t;
		}
	l.v = xrealloc(l.v, (l.n + 1) * sizeof(char *));
	l.v[l.n] = NULL;
	*names = l.v;
	return l.n;
}

/*
 * Whether the record of name has a line for path, of a file or link, or with dirs of a
 * directory too. Its lines are only compared: made into entries, the lines of every
 * package installed took the 286 most of a minute.
 */
static int
haspath(const char *name, const char *path, int len, int dirs)
{
	static char line[LINEMAX];
	char *p = recordpath(name);
	struct reader rd;
	int k, found = 0;

	k = openreader(&rd, p);
	free(p);
	if (k < 0)
		return 0;
	while (!found && (k = readline(&rd, line, sizeof(line))) != -1)
		if (k >= len + 2 && line[1] == '\t' && (line[len + 2] == '\t' || !line[len + 2]) &&
		    !memcmp(line + 2, path, len) && (dirs || line[0] != 'd'))
			found = 1;
	closereader(&rd);
	return found;
}

char *
owner(const char *path, int dirs)
{
	char **names, *found = NULL;
	int i, n = listinstalled(&names), len = strlen(path);

	for (i = 0; i < n; i++) {
		if (!found && haspath(names[i], path, len, dirs))
			found = xstrdup(names[i]);
		free(names[i]);
	}
	free(names);
	return found;
}

/*
 * Installing, removing and checking packages.
 *
 * Installing reads the package once, as the system's gunzip decompresses it. Each file is written to a
 * temporary name in its own directory (.pkg-PID-N) and only renamed into place once the
 * whole package has been read, its checksum matched and no file found in the way; until
 * then nothing visible changes, and on any failure the temporaries, and directories made
 * for them, are removed again. In a directory the install itself made there is nothing to
 * replace, so a file, a link or another name of a file goes straight to its place there,
 * and is removed with the directory on a failure. A file in the way is one that exists and
 * doesn't belong to an older version of the same package. There is no --force.
 *
 * The system's packages (origin system/...) are cut from one build, and a later build may
 * move a file from one to another. So one of them takes over what another of them from the
 * same server has: a file, a link, a config file, or a directory that is empty. Once it is
 * installed, the other's record no longer has the path, and removing or upgrading that
 * one leaves it.
 *
 * A config file (a "config /path" line in +PKG) is the system's to change. Where it has
 * been changed, the package's is put beside it as FILE.pkgnew if the package changed it,
 * and nothing is done if not; removing the package leaves it. A package's kernel (a
 * "kernel /path" line) keeps the one it replaces as PATH.old, as the kernel's Makefile
 * does, and runs only once the system is started again.
 *
 * An upgrade of the system removes nothing until all of it is installed. A file that
 * moves from one of the system's packages to another would otherwise be gone from when
 * the first is upgraded until the second is, and for good if the second fails. So while
 * removals are deferred (defer_removals), the upgrade of one of the system's packages
 * keeps the files its new version no longer has. They stay in its record, and the file
 * dropped lists them. The package that now has such a file takes it over as usual. Once
 * every package of the system is installed, remove_dropped removes the files in the list
 * that no package took.
 *
 * pkg can be stopped part of the way. A signal waits until the install in hand is
 * finished or undone (hold, release). A reset, or a kill, leaves pkg no chance to undo.
 * So while pkg installs a package, the file installing names the package, the time and
 * pkg's process, and then each directory the install makes in one that was there before.
 * The next pkg to change things finds that file, says so, and moves its lines to the file
 * stopped (recover). When the same package is installed again, pkg removes the stopped
 * install's temporaries from each directory it comes to, and replaces a file in the way
 * that no package has, if the file is as new as the stopped install. The directories the
 * stopped install made, which are in no record, become the package's (claim_left).
 */
#include "pkg.h"
#include "tar.h"

#define METAMAX	4096
#define NDEAD	4		/* the stopped installs of one package that pkg tidies up after */

/*
 * A file read, to be put in place once the whole package has been read. There is one for
 * each of the package's files, so it holds no names: its target is its entry's path in new,
 * under root, and its temporary is beside its target.
 */
struct pending {
	int entry;		/* its entry in new, which it has once it has been read */
	int tmp;		/* its temporary is .pkg-PID-TMP; -1: it went straight to its target */
	char how;		/* PUT, SKIP or PKGNEW */
};
#define PUT	0		/* put in place */
#define SKIP	1		/* not put in place: the config file there is kept */
#define PKGNEW	2		/* put beside the config file there, as FILE.pkgnew */

struct inst {
	const char *file, *server, *expect, *prefix;
	struct record new, old;
	int have_old, got_meta, same, force;
	char *meta;
	size_t metalen;
	struct entry cur;	/* the member being read */
	long mtime;
	char *tmp, *target;	/* the member being read's temporary and target */
	int tmpn;		/* the temporary's number; -1 if it's the target */
	int fd;
	uint32_t crc;		/* of the file being read */
	int knowcrc;		/* crc came with it, in its header */
	struct pending *pend;
	int npend, cappend;
	char **made;		/* directories made, in order */
	int nmade, capmade;
	int counter, root_user;
	char *lastdir;		/* the directory parents last found or made, */
	int lastmade;		/* and whether this install made it */
	int cfgdisk;		/* the config file being read is on the disk: */
	long cfgsize;		/* its size, */
	uint32_t cfgcrc;	/* and its checksum */
	struct entry cfgwas;	/* as the package it was taken from installed it */
	int cfgtook;
	char **took, **whose;	/* the paths taken over, and the package each was in */
	int ntook, captook;
	int noted;		/* the file installing names this install, */
	int note;		/* and is open here */
	char **tops;		/* the directories made in one that was there before */
	int ntops, captops;
	char **left;		/* those that this package's stopped installs made */
	int nleft, capleft;
	int dead[NDEAD];	/* the processes of this package's installs that were stopped, */
	int ndead;		/* how many, */
	long since;		/* and when the first of them began */
	char err[600];
};

static void
fail(struct inst *s, const char *fmt, ...)
{
	va_list ap;

	if (s->err[0])
		return;
	va_start(ap, fmt);
	vsnprintf(s->err, sizeof(s->err), fmt, ap);
	va_end(ap);
}

static int needless;

void
ignore_needs(int on)
{
	needless = on;
}

/* Whether a package that the one being installed needs is not installed, or is too old:
   fails if so */
static int
lacks(struct inst *s)
{
	char **v = metaneeds(&s->new.m);
	const char *version;
	struct record r;
	int i;

	for (i = 0; v[i] && !s->err[0]; i++)
		if (!strcmp(v[i], s->new.m.name))
			;
		else if (readhead(v[i], &r) == 0) {
			version = needversion(v[i]);
			if (version && vercmp(r.m.version, version) < 0)
				fail(s, "it needs %s %s or later, and %s is installed", v[i],
					version, r.m.version);
			freerecord(&r);
		} else
			fail(s, "it needs %s, which is not installed", v[i]);
	freev(v);
	return s->err[0] != 0;
}

/* Whether path is the directory dir, or is in it */
static int
within(const char *dir, const char *path)
{
	size_t n = strlen(dir);

	return !strncmp(path, dir, n) && (!path[n] || path[n] == '/');
}

/* Whether a stopped install of this package made the directory path, which is as a
   record has it, without the root */
static int
wasleft(struct inst *s, const char *path)
{
	int i;

	for (i = 0; i < s->nleft; i++)
		if (within(s->left[i], path))
			return 1;
	return 0;
}

static void
made(const char *path, void *arg)
{
	struct inst *s = arg;
	struct entry e;
	char *line;
	int i;

	if (strlen(path) <= strlen(root))
		return;		/* root itself */
	if (s->nmade == s->capmade) {
		s->capmade = s->capmade ? 2 * s->capmade : 16;
		s->made = xrealloc(s->made, s->capmade * sizeof(char *));
	}
	s->made[s->nmade++] = xstrdup(path);
	memset(&e, 0, sizeof(e));
	e.type = 'd';
	e.path = (char *)path + strlen(root) + 1;
	addentry(&s->new, &e);
	/* The file installing gets a line for the directory, unless it is in a directory
	   that has one: what is in a directory this install made, this install made. */
	if (!s->noted)
		return;
	for (i = 0; i < s->ntops; i++)
		if (within(s->tops[i], path))
			return;
	if (s->ntops == s->captops) {
		s->captops = s->captops ? 2 * s->captops : 8;
		s->tops = xrealloc(s->tops, s->captops * sizeof(char *));
	}
	s->tops[s->ntops++] = s->made[s->nmade - 1];
	line = xsprintf("%s\t%s\n", s->new.m.name, e.path);
	write(s->note, line, strlen(line));
	free(line);
	fsync(s->note);
}

struct sweep {
	struct inst *s;
	const char *dir;
};

/* listdir's: removes name from the directory if it is a temporary of a stopped install */
static int
sweeptmp(const char *name, void *arg)
{
	struct sweep *w = arg;
	char *end, *p;
	long pid;
	int i;

	if (strncmp(name, ".pkg-", 5))
		return 0;
	pid = strtol(name + 5, &end, 10);
	if (end == name + 5 || *end != '-')
		return 0;
	for (i = 0; i < w->s->ndead; i++)
		if (w->s->dead[i] == pid) {
			p = pathjoin(w->dir, name);
			unlink(p);
			free(p);
			break;
		}
	return 0;
}

/* make path's parent directories, recording those made */
static int
parents(struct inst *s, const char *target)
{
	char *dir = xstrdup(target), *slash = strrchr(dir, '/');
	int r = 0;

	if (slash && slash > dir) {
		*slash = 0;
		/* A package's files come a directory at a time: each looked
		   for from / costs the kernel a lookup of each in its path. */
		if (s->lastdir && !strcmp(dir, s->lastdir)) {
			free(dir);
			return 0;
		}
		if (mkdirs(dir, 0755, made, s) < 0) {
			fail(s, "can't make %s: %s", dir, strerror(errno));
			r = -1;
		} else {
			free(s->lastdir);
			s->lastdir = dir;
			for (r = s->nmade; r-- > 0;)
				if (!strcmp(s->made[r], dir))
					break;
			s->lastmade = r >= 0;
			if (s->ndead && !s->lastmade) {
				struct sweep w;

				w.s = s;
				w.dir = dir;
				listdir(dir, sweeptmp, &w);
			}
			return 0;
		}
	}
	free(dir);
	return r;
}

/*
 * Whether the package may take a path over from who, which has it: both are the system's,
 * from the same server. If so, and e isn't NULL, *e is who's entry for it.
 */
static int
maytake(struct inst *s, const char *who, const char *path, struct entry *e)
{
	struct record r;
	struct entry *f;
	int ok;

	if (!ofsystem(&s->new.m) || (e ? readrecord(who, &r) : readhead(who, &r)) < 0)
		return 0;
	ok = ofsystem(&r.m) && (r.server && s->server ? !strcmp(r.server, s->server) :
	    r.server == s->server);
	if (ok && e && (f = findentry(&r, path))) {
		*e = *f;
		e->path = e->target = NULL;	/* they go with r */
	}
	freerecord(&r);
	return ok;
}

/* path is taken over from who (freed in the end) */
static void
take(struct inst *s, const char *path, char *who)
{
	if (s->ntook == s->captook) {
		s->captook = s->captook ? 2 * s->captook : 16;
		s->took = xrealloc(s->took, s->captook * sizeof(char *));
		s->whose = xrealloc(s->whose, s->captook * sizeof(char *));
	}
	s->took[s->ntook] = xstrdup(path);
	s->whose[s->ntook++] = who;
}

/* Whether who, if it isn't NULL, gives path up to the package: frees who if not */
static int
taken(struct inst *s, const char *path, char *who, struct entry *e)
{
	if (!who)
		return 0;
	if (maytake(s, who, path, e)) {
		take(s, path, who);
		return 1;
	}
	free(who);
	return 0;
}

/* listdir's: there's something in the directory */
/*ARGSUSED*/
static int
some(const char *name, void *arg)
{
	return 1;
}

/* Once it's installed: the paths taken over out of the records of the packages they were
   in */
static void
handover(struct inst *s)
{
	int i, j, n;

	for (i = 0; i < s->ntook; i++) {
		struct record r;

		if (!s->whose[i] || readrecord(s->whose[i], &r) < 0)
			continue;
		for (n = 0, j = i; j < s->ntook; j++)
			if (s->whose[j] && !strcmp(s->whose[j], s->whose[i])) {
				dropentry(&r, s->took[j]);
				n++;
				if (j > i) {
					free(s->whose[j]);
					s->whose[j] = NULL;
				}
			}
		if (writerecord(&r) == 0)
			say("%s%s took over %d of %s's files\n", s->prefix, s->new.m.name, n,
				s->whose[i]);
		freerecord(&r);
	}
}

/* fail with a description of what's at target, if anything is */
static int
in_the_way(struct inst *s, const char *path, const char *target)
{
	struct stat st;
	struct entry *mine;
	char *who;

	if (lstat(target, &st) < 0)
		return 0;
	mine = s->have_old ? findentry(&s->old, path) : NULL;
	if (mine && mine->type != 'd' && !S_ISDIR(st.st_mode))
		return 0;
	if (S_ISDIR(st.st_mode))
		fail(s, "/%s already exists, and is a directory", path);
	else if ((who = owner(path, 0))) {
		if (maytake(s, who, path, NULL)) {
			take(s, path, who);
			return 0;
		}
		fail(s, "/%s already exists, from package %s", path, who);
		free(who);
	} else if (s->ndead && st.st_ctime >= s->since)
		return 0;	/* a stopped install of this package left it */
	else
		fail(s, "/%s already exists, and is not from a package", path);
	return -1;
}

/* s->tmp: the name of a temporary beside s->target, numbered s->tmpn */
static void
newtmp(struct inst *s)
{
	char *dir = xstrdup(s->target);

	*strrchr(dir, '/') = 0;
	s->tmpn = s->counter++;
	s->tmp = xsprintf("%s/.pkg-%d-%d", dir, (int)getpid(), s->tmpn);
	free(dir);
}

/* The member being read as the next to be put in place: its entry is the next in new */
static void
pend(struct inst *s)
{
	struct pending *pd;

	if (s->npend == s->cappend) {
		s->cappend = s->cappend ? 2 * s->cappend : 64;
		s->pend = xrealloc(s->pend, s->cappend * sizeof(*s->pend));
	}
	pd = &s->pend[s->npend++];
	pd->entry = s->new.n;
	pd->tmp = s->tmpn;
	pd->how = PUT;
}

/* The name of pd's target, under root: FILE.pkgnew if it goes there */
static char *
targetof(struct inst *s, struct pending *pd)
{
	if (pd->how != PKGNEW)
		return pathjoin(root, s->new.e[pd->entry].path);
	return xsprintf("%s/%s.pkgnew", root, s->new.e[pd->entry].path);
}

/* The name of pd's temporary: its target if it went straight there */
static char *
tmpname(struct inst *s, struct pending *pd)
{
	char *dir = pathjoin(root, s->new.e[pd->entry].path), *t;

	if (pd->tmp < 0)
		return dir;
	*strrchr(dir, '/') = 0;
	t = xsprintf("%s/.pkg-%d-%d", dir, (int)getpid(), pd->tmp);
	free(dir);
	return t;
}

static void
untmp(struct inst *s, struct pending *pd)
{
	char *t = tmpname(s, pd);

	unlink(t);
	free(t);
}

/* The temporary of the file e in new, read before: NULL if there's none */
static char *
tmpof(struct inst *s, struct entry *e)
{
	int n = e - s->new.e, lo = 0, hi = s->npend - 1, i;

	/* The pending are in the order of their entries.  A package may have
	   hundreds of hard links, each of which looks for its file. */
	while (lo <= hi) {
		i = lo + (hi - lo) / 2;
		if (s->pend[i].entry < n)
			lo = i + 1;
		else if (s->pend[i].entry > n)
			hi = i - 1;
		else
			return s->pend[i].how == PUT ? tmpname(s, &s->pend[i]) : NULL;
	}
	return NULL;
}

/* The file installing names the install in hand. It is on the disk before the install
   makes its first file, and stays open for the directories the install makes (made). */
static void
noting(struct inst *s)
{
	char *path = rootpath(PKGDIR "/installing"), *line;
	int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);

	if (fd >= 0) {
		line = xsprintf("%s\t%s\t%ld\t%d\n", s->new.m.name, s->new.m.version,
			(long)time(NULL), (int)getpid());
		write(fd, line, strlen(line));
		free(line);
		fsync(fd);
		s->note = fd;
		s->noted = 1;
	}
	free(path);
}

/* The installs of this package that were stopped, and the directories they made, from
   the file stopped */
static void
stoppedbefore(struct inst *s)
{
	char *path = rootpath(PKGDIR "/stopped"), *text = readfile(path, NULL, TEXTMAX);
	char *p = text, *line, *f[4];
	long t;
	int n;

	while (text && (line = nextline(&p))) {
		n = splittab(line, f, 4);
		if (n < 2 || strcmp(f[0], s->new.m.name))
			continue;
		if (n == 4) {
			t = strtol(f[2], NULL, 10);
			if (!s->ndead || t < s->since)
				s->since = t;
			if (s->ndead < NDEAD)
				s->dead[s->ndead++] = (int)strtol(f[3], NULL, 10);
		} else if (n == 2) {
			if (s->nleft == s->capleft) {
				s->capleft = s->capleft ? 2 * s->capleft : 8;
				s->left = xrealloc(s->left, s->capleft * sizeof(char *));
			}
			s->left[s->nleft++] = xstrdup(f[1]);
		}
	}
	free(text);
	free(path);
}

/*
 * A stopped install of this package made the directories in left, and the directories in
 * them, and none of those is in a record. The ones this install has put files in are the
 * package's now, as if this install had made them.
 */
static void
claim_left(struct inst *s)
{
	struct entry d;
	char *path, *slash;
	int i, n = s->new.n;

	memset(&d, 0, sizeof(d));
	d.type = 'd';
	for (i = 0; i < n; i++) {
		path = xstrdup(s->new.e[i].path);
		while ((slash = strrchr(path, '/'))) {
			*slash = 0;
			if (!wasleft(s, path))
				break;
			if (!findentry(&s->new, path)) {
				d.path = path;
				addentry(&s->new, &d);
			}
		}
		free(path);
	}
}

/* Takes name's lines out of the file stopped: it is installed whole, or removed */
static void
forget_stopped(const char *name)
{
	char *path = rootpath(PKGDIR "/stopped"), *text = readfile(path, NULL, TEXTMAX);
	char *p = text, *line, *out, *tab;
	size_t n = 0, l, k = strlen(name);

	if (text) {
		out = xmalloc(strlen(text) + 2);
		while ((line = nextline(&p))) {
			tab = strchr(line, '\t');
			if (tab && (size_t)(tab - line) == k && !strncmp(line, name, k))
				continue;
			l = strlen(line);
			memcpy(out + n, line, l);
			out[n + l] = '\n';
			n += l + 1;
		}
		if (n == 0)
			unlink(path);
		else
			writefile(path, out, n);
		free(out);
		free(text);
	}
	free(path);
}

/* listdir's: removes name from the directory arg */
static int
rmname(const char *name, void *arg)
{
	char *p = pathjoin(arg, name);

	unlink(p);
	free(p);
	return 0;
}

void
recover(void)
{
	char *dir = rootpath(PKGDIR "/download"), *path = rootpath(PKGDIR "/installing");
	char *text = readfile(path, NULL, TEXTMAX), *list, *old, *new, *line, *p, *f[4];

	/* no pkg is running, so a download here is one a stopped pkg left */
	listdir(dir, rmname, dir);
	free(dir);
	if (text) {
		/* a last line that a reset cut short is no line */
		if ((p = strrchr(text, '\n')))
			p[1] = 0;
		else
			text[0] = 0;
		list = rootpath(PKGDIR "/stopped");
		p = new = xstrdup(text);
		line = nextline(&p);
		if (line && splittab(line, f, 4) == 4 && validname(f[0]) && validversion(f[1])) {
			old = readfile(list, NULL, TEXTMAX);
			p = xsprintf("%s%s", old ? old : "", text);
			writefile(list, p, strlen(p));
			free(p);
			free(old);
			warn("an install of %s-%s was stopped part of the way, and may have left "
				"files.\nInstalling %s again removes them.", f[0], f[1], f[0]);
		}
		unlink(path);
		free(new);
		free(list);
		free(text);
	}
	free(path);
}

static int
begin(void *arg, struct tarentry *e)
{
	struct inst *s = arg;
	const char *why;
	struct stat st;
	int fresh;

	if (!s->got_meta) {
		if (strcmp(e->name, "+PKG") || e->type != '0' || e->size > METAMAX) {
			fail(s, "not a package: does not start with +PKG");
			return -1;
		}
		s->meta = xmalloc(e->size + 1);
		s->metalen = 0;
		return 0;
	}
	memset(&s->cur, 0, sizeof(s->cur));
	if ((why = validpath(e->name)) || (e->name[0] == '+' && (why = "reserved name"))) {
		fail(s, "file not allowed in a package (%s: %s)", e->name, why);
		return -1;
	}
	if (findentry(&s->new, e->name) && e->type != '5') {
		fail(s, "%s is in the package twice", e->name);
		return -1;
	}
	s->cur.path = e->name;
	s->cur.mode = e->mode & 07777;
	s->cur.uid = e->uid;
	s->cur.gid = e->gid;
	s->cur.size = e->size;
	s->mtime = e->mtime;
	s->target = pathjoin(root, e->name);

	switch (e->type) {
	case '5':
		s->cur.type = 'd';
		if (lstat(s->target, &st) == 0) {
			if (!S_ISDIR(st.st_mode))
				return in_the_way(s, e->name, s->target);
			/* there already: ours only if the old version made it, a stopped
			   install of this package did, or it's empty and we take it over */
			if (findentry(&s->new, e->name))
				;
			else if ((s->have_old && findentry(&s->old, e->name)) ||
			    wasleft(s, e->name))
				addentry(&s->new, &s->cur);
			else if (listdir(s->target, some, NULL) == 0 &&
			    taken(s, e->name, owner(e->name, 1), NULL))
				addentry(&s->new, &s->cur);
		} else if (mkdirs(s->target, 0755, made, s) < 0) {
			fail(s, "can't make %s: %s", s->target, strerror(errno));
			return -1;
		} else {
			chmod(s->target, s->cur.mode);
			if (s->root_user)
				chown(s->target, s->cur.uid, s->cur.gid);
			free(s->lastdir);
			s->lastdir = xstrdup(s->target);
			s->lastmade = s->nmade && !strcmp(s->made[s->nmade - 1], s->target);
		}
		return 0;
	case '1':
		s->cur.type = 'h';
		{
			struct entry *to = e->linkname[0] && !validpath(e->linkname) ?
			    findentry(&s->new, e->linkname) : NULL;
			char *from = to && to->type == 'f' ? tmpof(s, to) : NULL;
			int r;

			if (!from) {
				fail(s, "%s is a link to %s, which is not an earlier file",
					e->name, e->linkname);
				return -1;
			}
			if (metahas(&s->new.m, "config", e->name) ||
			    metahas(&s->new.m, "config", e->linkname)) {
				fail(s, "%s and %s are links to one config file: not allowed", e->name,
					e->linkname);
				free(from);
				return -1;
			}
			/* In a directory this install made, the name goes straight
			   to its place, as a file does below. */
			if (parents(s, s->target) < 0 ||
			    (!s->lastmade && in_the_way(s, e->name, s->target) < 0)) {
				free(from);
				return -1;
			}
			s->cur.target = e->linkname;
			if (s->lastmade) {
				s->tmp = xstrdup(s->target);
				s->tmpn = -1;
			} else
				newtmp(s);
			r = link(from, s->tmp);
			free(from);
			if (r < 0) {
				fail(s, "can't make %s: %s", s->tmp, strerror(errno));
				return -1;
			}
		}
		pend(s);
		return 0;
	case '0':
	case '2':
		s->cur.type = e->type == '0' ? 'f' : 'l';
		if (parents(s, s->target) < 0)
			return -1;
		s->cfgdisk = s->cfgtook = 0;
		/* In a directory this install made, nothing is in the way, and
		   the file goes straight to its place: no temporary to rename,
		   which for each file costs the kernel lookups in a directory
		   that may be big, and writes it waits for.  undo removes it. */
		fresh = s->lastmade && !metahas(&s->new.m, "config", e->name);
		if (fresh)
			;
		else if (s->cur.type == 'f' && metahas(&s->new.m, "config", e->name) &&
		    lstat(s->target, &st) == 0 && S_ISREG(st.st_mode)) {
			s->cfgdisk = 1;
			if (!(s->have_old && findentry(&s->old, e->name)) &&
			    taken(s, e->name, owner(e->name, 0), &s->cfgwas))
				s->cfgtook = 1;
			s->cfgsize = st.st_size;
			if (crcfile(s->target, &s->cfgcrc) < 0)
				s->cfgsize = -1;	/* unreadable: as if changed */
		} else if (in_the_way(s, e->name, s->target) < 0)
			return -1;
		if (fresh) {
			s->tmp = xstrdup(s->target);
			s->tmpn = -1;
		} else
			newtmp(s);
		if (s->cur.type == 'l') {
			if (!e->linkname[0]) {
				fail(s, "%s is a link to nothing", e->name);
				return -1;
			}
			s->cur.target = e->linkname;
			if (symlink(e->linkname, s->tmp) < 0) {
				fail(s, "can't make %s: %s", s->tmp, strerror(errno));
				return -1;
			}
		} else {
			s->fd = open(s->tmp, O_WRONLY | O_CREAT | O_EXCL, 0600);
			if (s->fd < 0) {
				fail(s, "can't make %s: %s", s->tmp, strerror(errno));
				return -1;
			}
			/* The package's hash and gunzip's CRC have checked what is
			   written, so a CRC in the header is the file's. */
			s->knowcrc = e->hascrc;
			s->crc = e->hascrc ? e->crc : 0;
		}
		pend(s);
		return 0;
	default:
		fail(s, "%s: can't install this type of file (%c)", e->name, e->type);
		return -1;
	}
}

static int
data(void *arg, const unsigned char *p, size_t n)
{
	struct inst *s = arg;

	if (!s->got_meta) {
		memcpy(s->meta + s->metalen, p, n);
		s->metalen += n;
		return 0;
	}
	if (!s->knowcrc)
		s->crc = crc32(s->crc, p, n);
	while (n > 0) {
		ssize_t w = write(s->fd, p, n);

		if (w <= 0) {
			fail(s, "can't write %s: %s", s->target,
				w < 0 ? strerror(errno) : "disk full?");
			return -1;
		}
		p += w, n -= w;
	}
	return 0;
}

static void
announce(struct inst *s)
{
	const char *n = s->new.m.name, *v = s->new.m.version, *was;
	int c;

	if (!s->have_old) {
		say("%sInstalling %s-%s...\n", s->prefix, n, v);
		return;
	}
	was = s->old.m.version;
	if ((c = vercmp(v, was)) == 0)
		say("%sReinstalling %s-%s...\n", s->prefix, n, v);
	else
		say("%s%s %s from %s to %s...\n", s->prefix, c > 0 ? "Upgrading" : "Downgrading",
			n, was, v);
}

/*
 * A config file that is on the disk: replaced if it's as the version before installed it;
 * left if it's the same as the package's, or if the package's hasn't changed; otherwise
 * the package's goes beside it as FILE.pkgnew.
 */
static void
config(struct inst *s, struct pending *pd)
{
	struct entry *was = s->have_old ? findentry(&s->old, s->cur.path) : NULL;

	if (!was && s->cfgtook)
		was = &s->cfgwas;
	if (was && was->type != 'f')
		was = NULL;
	if (was && s->cfgsize == was->size && s->cfgcrc == was->crc)
		return;
	if ((s->cfgsize == s->cur.size && s->cfgcrc == s->cur.crc) ||
	    (was && was->size == s->cur.size && was->crc == s->cur.crc))
		pd->how = SKIP;
	else
		pd->how = PKGNEW;
}

static int
end(void *arg)
{
	struct inst *s = arg;
	struct pending *pd;
	const char *why;

	if (!s->got_meta) {
		s->meta[s->metalen] = 0;
		s->got_meta = 1;
		if (parsemeta(s->meta, &s->new.m, &why) < 0) {
			fail(s, "bad +PKG: %s", why);
			return -1;
		}
		if (s->expect && strcmp(s->new.m.name, s->expect)) {
			fail(s, "it is package %s, not %s", s->new.m.name, s->expect);
			return -1;
		}
		if (strcmp(s->new.m.abi, ABI)) {
			fail(s, "built for %s, not %s", s->new.m.abi, ABI);
			return -1;
		}
		if (!needless && lacks(s))
			return -1;
		if (readrecord(s->new.m.name, &s->old) == 0) {
			s->have_old = 1;
			/* the same version from somewhere else replaces it */
			if (!s->force && !strcmp(s->old.m.version, s->new.m.version) &&
			    (s->old.server && s->server ? !strcmp(s->old.server, s->server) :
			    s->old.server == s->server)) {
				s->same = 1;
				return 1;
			}
		}
		stoppedbefore(s);
		noting(s);
		announce(s);
		return 0;
	}
	if (s->cur.type == 'd') {
		free(s->target);
		s->target = NULL;
		return 0;
	}
	pd = &s->pend[s->npend - 1];
	if (s->cur.type == 'f') {
		struct timeval tv[2];

		/* on the open file: by its name is a lookup of each directory */
		fchmod(s->fd, s->cur.mode);
		if (s->root_user)
			fchown(s->fd, s->cur.uid, s->cur.gid);
		if (close(s->fd) < 0) {
			s->fd = -1;
			fail(s, "can't write %s: %s", s->target, strerror(errno));
			return -1;
		}
		s->fd = -1;
		s->cur.crc = s->crc;
		tv[0].tv_sec = tv[1].tv_sec = s->mtime;
		tv[0].tv_usec = tv[1].tv_usec = 0;
		utimes(s->tmp, tv);
		if (s->cfgdisk)
			config(s, pd);
	}
	addentry(&s->new, &s->cur);
	free(s->tmp);
	free(s->target);
	s->tmp = s->target = NULL;
	return 0;
}

/* longest first, so a directory goes after what's in it */
static void
rmdirs(char **dirs, int n)
{
	int i, j;

	for (i = 1; i < n; i++)
		for (j = i; j > 0 && strlen(dirs[j - 1]) < strlen(dirs[j]); j--) {
			char *t = dirs[j];

			dirs[j] = dirs[j - 1];
			dirs[j - 1] = t;
		}
	for (i = 0; i < n; i++)
		rmdir(dirs[i]);
}

static void
undo(struct inst *s)
{
	int i;

	if (s->fd >= 0)
		close(s->fd);
	if (s->tmp)
		unlink(s->tmp);		/* the member being read's */
	for (i = 0; i < s->npend; i++)
		if (s->pend[i].entry < s->new.n)
			untmp(s, &s->pend[i]);
	rmdirs(s->made, s->nmade);
}

/* Whether the file e installed is as it was installed */
static int
as_installed(struct entry *e)
{
	char *p = xsprintf("%s/%s", root, e->path);
	struct stat st;
	uint32_t crc;
	int same;

	same = lstat(p, &st) == 0 && S_ISREG(st.st_mode) && st.st_size == e->size &&
	    crcfile(p, &crc) == 0 && crc == e->crc;
	free(p);
	return same;
}

/* Removes the file (not a directory) that a package installed at p, as e says, but leaves
   a config file that has been changed: -1 if it can't */
static int
remove_entry(struct entry *e, const char *p, int config)
{
	struct stat st;

	if (e->type == 'f' && config && lstat(p, &st) == 0 && !as_installed(e)) {
		say("Kept /%s, which has been changed\n", e->path);
		return 0;
	}
	if (unlink(p) < 0 && errno != ENOENT) {
		warn("can't remove %s: %s", p, strerror(errno));
		return -1;
	}
	return 0;
}

/* What an upgrade leaves behind: the old version's files that the new one doesn't
   have. */
static void
remove_leftovers(struct inst *s)
{
	char **dirs = xmalloc(s->old.n * sizeof(char *) + 1);
	int i, nd = 0;

	for (i = 0; i < s->old.n; i++) {
		struct entry *e = &s->old.e[i];
		char *p;

		if (findentry(&s->new, e->path))
			continue;
		p = xsprintf("%s/%s", root, e->path);
		if (e->type == 'd')
			dirs[nd++] = p;
		else {
			remove_entry(e, p, metahas(&s->old.m, "config", e->path));
			free(p);
		}
	}
	rmdirs(dirs, nd);
	for (i = 0; i < nd; i++)
		free(dirs[i]);
	free(dirs);
}

static int deferring;

void
defer_removals(int on)
{
	deferring = on;
}

/*
 * What an upgrade of one of the system's packages does in place of remove_leftovers
 * while removals are deferred. The old version's files that the new one doesn't have stay
 * on the disk and in the new record, and the file dropped gets a line for each: the
 * package, the path, and "config" for a config file. A config file also keeps its config
 * line in the new record, so that check and delete still treat it as one.
 */
static void
keep_dropped(struct inst *s)
{
	char *path = rootpath(PKGDIR "/dropped"), *line;
	int i, n = s->old.n, fd = -1, config;

	for (i = 0; i < n; i++) {
		struct entry *e = &s->old.e[i];

		if (findentry(&s->new, e->path))
			continue;
		if (fd < 0 && (fd = open(path, O_WRONLY | O_CREAT | O_APPEND, 0644)) < 0) {
			/* nowhere to list them: removed now, as they were before */
			remove_leftovers(s);
			break;
		}
		config = e->type == 'f' && metahas(&s->old.m, "config", e->path);
		line = xsprintf("%s\t%s%s\n", s->new.m.name, e->path, config ? "\tconfig" : "");
		write(fd, line, strlen(line));
		free(line);
		if (config) {
			line = xsprintf("%sconfig /%s\n", s->new.m.extra ? s->new.m.extra : "",
				e->path);
			free(s->new.m.extra);
			s->new.m.extra = line;
		}
		addentry(&s->new, e);
	}
	if (fd >= 0)
		close(fd);
	free(path);
}

/* remove_dropped's: r's entries that are marked are removed from its record, and the
   directories among them from the disk */
static int
dropped_done(struct record *r, char **dirs, int nd)
{
	int i, ret;

	rmdirs(dirs, nd);
	for (i = 0; i < nd; i++)
		free(dirs[i]);
	free(dirs);
	dropmarked(r);
	ret = writerecord(r);
	freerecord(r);
	return ret;
}

/*
 * Every package of the system is installed, so the files in the list dropped that are
 * still in their package's record are removed: no other package took them. A package's
 * lines come together, and its record is read and written once. -1 if a record couldn't
 * be written.
 */
int
remove_dropped(void)
{
	char *path = rootpath(PKGDIR "/dropped"), *line, *cur = NULL, **dirs = NULL, *f[3], *p;
	struct reader rd;
	struct record r;
	struct entry *e;
	int len, n, nd = 0, have = 0, ret = 0;

	if (openreader(&rd, path) < 0) {
		free(path);
		return 0;
	}
	hold();
	line = xmalloc(LINEMAX);
	for (;;) {
		len = readline(&rd, line, LINEMAX);
		n = len > 0 ? splittab(line, f, 3) : 0;
		if (len == -1 || (n >= 2 && (!cur || strcmp(cur, f[0])))) {
			if (have && dropped_done(&r, dirs, nd) < 0)
				ret = -1;
			free(cur);
			cur = NULL;
			have = 0;
			if (len == -1)
				break;
			cur = xstrdup(f[0]);
			if (validname(cur) && readrecord(cur, &r) == 0) {
				have = 1;
				nd = 0;
				dirs = xmalloc((r.n + 1) * sizeof(char *));
			}
		}
		if (n < 2 || !have || !(e = findentry(&r, f[1])) || !e->type)
			continue;
		p = pathjoin(root, e->path);
		if (e->type == 'd')
			dirs[nd++] = p;
		else {
			remove_entry(e, p, n == 3);
			free(p);
		}
		e->type = 0;
	}
	closereader(&rd);
	unlink(path);
	free(line);
	free(path);
	release();
	return ret;
}

/*
 * Shells: a package's "shell PATH" lines name its programs that are login shells.
 * Installing it adds them to /etc/shells, the list chpass and ftpd check;
 * removing it takes them out, and is refused while one is someone's login shell.
 */

#define shells(m)	metavalues(m, "shell")

static int
listed(char **v, const char *s)
{
	for (; v && *v; v++)
		if (!strcmp(*v, s))
			return 1;
	return 0;
}

/* Whether shell is in /etc/shells (-1 if that can't be read), having added it (add > 0)
   or taken it out (add < 0) if need be. The file keeps its owner and mode. */
static int
etcshells(const char *shell, int add)
{
	char *path = rootpath("/etc/shells"), *text, *out, *p, *line;
	size_t len, n = 0, l;
	struct stat st;
	int was = 0;

	if (stat(path, &st) < 0 || !(text = readfile(path, &len, TEXTMAX))) {
		if (add > 0)
			warn("can't add %s to /etc/shells: %s", shell, strerror(errno));
		else if (add < 0)
			warn("can't take %s out of /etc/shells: %s", shell, strerror(errno));
		free(path);
		return -1;
	}
	out = xmalloc(len + strlen(shell) + 2);
	p = text;
	while ((line = nextline(&p))) {
		if (!strcmp(line, shell)) {
			was = 1;
			if (add < 0)
				continue;
		}
		l = strlen(line);
		memcpy(out + n, line, l);
		out[n + l] = '\n';
		n += l + 1;
	}
	if ((add > 0 && !was) || (add < 0 && was)) {
		if (add > 0) {
			l = strlen(shell);
			memcpy(out + n, shell, l);
			out[n + l] = '\n';
			n += l + 1;
		}
		if (writefile(path, out, n) < 0)
			warn("can't change /etc/shells: %s", strerror(errno));
		else {
			chown(path, st.st_uid, st.st_gid);
			chmod(path, st.st_mode & 07777);
			say(add > 0 ? "Added %s to /etc/shells\n" : "Took %s out of /etc/shells\n",
				shell);
		}
	}
	free(text);
	free(out);
	free(path);
	return was;
}

/* The users in /etc/passwd whose login shell is shell, as "a, b", or NULL */
static char *
users_of(const char *shell)
{
	char *path = rootpath("/etc/passwd"), *text = readfile(path, NULL, TEXTMAX);
	char *p = text, *line, *who = NULL;

	while (p && (line = nextline(&p))) {
		char *f[7], *c = line;
		int n = 0;

		while (n < 7) {
			f[n++] = c;
			if (!(c = strchr(c, ':')))
				break;
			*c++ = 0;
		}
		if (n == 7 && !strcmp(f[6], shell)) {
			char *old = who;

			who = old ? xsprintf("%s, %s", old, f[0]) : xstrdup(f[0]);
			free(old);
		}
	}
	free(text);
	free(path);
	return who;
}

/* Why old's shells that keep (if any) doesn't have too can't go, or NULL if they can */
static char *
shells_in_use(struct meta *old, struct meta *keep)
{
	char **sh = shells(old), **k = keep ? shells(keep) : NULL, *who, *why = NULL;
	int i;

	for (i = 0; sh[i] && !why; i++)
		if (!listed(k, sh[i]) && (who = users_of(sh[i]))) {
			why = xsprintf("%s is the login shell of %s; change that with chsh first",
				sh[i], who);
			free(who);
		}
	freev(sh);
	freev(k);
	return why;
}

/* old's shells that keep (if any) doesn't have too out of /etc/shells */
static void
drop_shells(struct meta *old, struct meta *keep)
{
	char **sh = shells(old), **k = keep ? shells(keep) : NULL;
	int i;

	for (i = 0; sh[i]; i++)
		if (!listed(k, sh[i]))
			etcshells(sh[i], -1);
	freev(sh);
	freev(k);
}

/* Before anything is put in place: the package's shells, config files and kernel are
   in it, and the old version's shells that it drops aren't in use */
static void
check_paths(struct inst *s)
{
	static const char *const keys[] = { "shell", "config", "kernel" };
	char **v, *why;
	struct entry *e;
	int i, k;

	for (k = 0; k < 3; k++) {
		v = metavalues(&s->new.m, keys[k]);
		for (i = 0; v[i]; i++)
			if (!(e = findentry(&s->new, v[i] + 1)) || e->type == 'd' ||
			    (k > 0 && e->type != 'f'))
				fail(s, "bad +PKG: %s %s is not a file in the package", keys[k], v[i]);
		freev(v);
	}
	if (s->have_old && (why = shells_in_use(&s->old.m, &s->new.m))) {
		fail(s, "%s", why);
		free(why);
	}
}

/*
 * Reads package file into t as the system's gunzip decompresses it: 0 if it was all read
 * and gunzip found it whole; -1 if not, with *err saying why when t hasn't; or what a
 * callback of t's returned to stop, gunzip then being stopped too. A signal that asks pkg
 * to stop ends the reading, with -1.
 */
static int
unpack(const char *file, struct tar *t, const char **err)
{
	static unsigned char buf[4096];
	char *argv[3];
	int p[2], in, status, r = 0;
	ssize_t n;
	pid_t pid;

	if ((in = open(file, O_RDONLY)) < 0) {
		*err = strerror(errno);
		return -1;
	}
	if (pipe(p) < 0 || (pid = fork()) < 0) {
		*err = strerror(errno);
		close(in);
		return -1;
	}
	if (pid == 0) {
		dup2(in, 0);
		dup2(p[1], 1);
		close(in);
		close(p[0]);
		close(p[1]);
		argv[0] = "gunzip";
		argv[1] = "-c";
		argv[2] = NULL;
		execvp(GUNZIP, argv);
		_exit(127);
	}
	close(in);
	close(p[1]);
	while (!r && !interrupted && (n = read(p[0], buf, sizeof(buf))) > 0)
		r = tar_feed(t, buf, n);
	if (!r && interrupted) {
		*err = "interrupted";
		r = -1;
	}
	if (r)
		kill(pid, SIGTERM);	/* before the pipe closes, which gunzip would report */
	close(p[0]);
	while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
		;
	if (r)
		return r;
	/* how it ended, by hand: 2.11BSD's WIFEXITED takes a union wait */
	if ((status & 0377) == 0 && (status >> 8 & 0377) == 127)
		*err = "can't run " GUNZIP;
	else if (status)
		*err = "not a complete gzip file";
	else
		return 0;
	return -1;
}

/*
 * If target is one of the package's kernels, and there is one there already, keeps that
 * as TARGET.old, as the kernel's Makefile does (sys/conf): 1 if it did.
 */
static int
keepkernel(char **kern, const char *target)
{
	char *old, *tmp;
	struct stat st;
	int i, r = 0;

	for (i = 0; kern[i]; i++)
		if (!strcmp(target + strlen(root), kern[i]))
			break;
	if (!kern[i] || lstat(target, &st) < 0 || !S_ISREG(st.st_mode))
		return 0;
	old = xsprintf("%s.old", target);
	tmp = xsprintf("%s.old.pkg-%d", target, (int)getpid());
	unlink(tmp);
	if (link(target, tmp) == 0 && rename(tmp, old) == 0)
		r = 1;
	else {
		warn("can't save the old kernel as %s: %s", old, strerror(errno));
		unlink(tmp);
	}
	free(old);
	free(tmp);
	return r;
}

/*
 * Says, of each kernel that the installed package name put in place, if another is there
 * now, such as one built on the machine: a new version of the package is about to
 * replace it.
 */
void
otherkernels(const char *name)
{
	struct record r;
	struct stat st;
	char **kern, *p;
	int i, k;

	if (readrecord(name, &r) < 0)
		return;
	kern = metavalues(&r.m, "kernel");
	for (k = 0; kern[k]; k++)
		for (i = 0; i < r.n; i++) {
			if (r.e[i].type != 'f' || strcmp(r.e[i].path, kern[k] + 1))
				continue;
			p = xsprintf("%s%s", root, kern[k]);
			if (lstat(p, &st) == 0 && !as_installed(&r.e[i]))
				say("%s is not the kernel that %s installed.\n"
					"It will be replaced, and kept as %s.old.\n\n", kern[k],
					name, kern[k]);
			free(p);
		}
	freev(kern);
	freerecord(&r);
}

/* What the packages newly installed say in +PKG's message lines, kept to be shown after
   what pkg says of installing them; and the lines that said a changed config file was
   kept, which are said again there if several packages were installed (ninstalls) */
static char *messages, *keptlines;
static int ninstalls;

static void
keepmessage(struct meta *m)
{
	char **v = metavalues(m, "message"), *p;
	int i;

	for (i = 0; v[i]; i++) {
		if (i)
			p = xsprintf("%s%s\n", messages, v[i]);
		else
			p = xsprintf("%s\nMessage from %s-%s:\n%s\n", messages ? messages : "",
				m->name, m->version, v[i]);
		free(messages);
		messages = p;
	}
	freev(v);
}

void
showmessages(void)
{
	if (keptlines && ninstalls > 1)
		say("\n%s", keptlines);
	if (messages)
		say("%s", messages);
	free(messages);
	free(keptlines);
	messages = keptlines = NULL;
	ninstalls = 0;
}

int
install_file(const char *file, const char *from, const char *server, const char *expect,
	const char *prefix, int force)
{
	static struct inst st;
	struct inst *s = &st;
	struct tar t;
	const char *gzerr = NULL;
	int r, i, ok;

	memset(s, 0, sizeof(*s));
	s->file = file;
	s->server = server;
	s->expect = expect;
	s->prefix = prefix;
	s->force = force;
	s->fd = -1;
	s->root_user = getuid() == 0;
	memset(&t, 0, sizeof(t));
	t.begin = begin;
	t.data = data;
	t.end = end;
	t.arg = s;

	if (access(file, R_OK) < 0) {
		warn("can't open %s: %s", file, strerror(errno));
		return -1;
	}
	hold();
	r = unpack(file, &t, &gzerr);
	if (r == 0 && tar_finish(&t) < 0)
		r = -1;
	if (r == 0 && !s->got_meta)
		fail(s, "not a package: empty file");
	if (r == -1 && !s->err[0])
		fail(s, "%s", t.err ? t.err : gzerr ? gzerr : "unreadable");
	if (r == 0 && !s->err[0] && !s->same)
		check_paths(s);

	ok = !s->err[0] && (r == 0 || s->same);
	if (!ok || s->same) {
		undo(s);
		if (s->same)
			say("%sthe most recent version of %s-%s is already installed\n", prefix,
				s->new.m.name, s->new.m.version);
		else
			warn("can't install %s: %s", file, s->err);
	} else {
		/* everything's read and checked: put it in place */
		char **kern = metavalues(&s->new.m, "kernel");
		int kept = 0;

		for (i = 0; i < s->npend; i++) {
			struct pending *pd = &s->pend[i];
			const char *path = s->new.e[pd->entry].path;
			char *tmp, *target;

			if (pd->how == SKIP) {
				untmp(s, pd);
				continue;
			}
			target = targetof(s, pd);
			if (pd->how == PUT && keepkernel(kern, target))
				kept = 1;
			if (pd->tmp >= 0) {
				tmp = tmpname(s, pd);
				if (rename(tmp, target) < 0) {
					warn("can't install %s: %s; %s is only partly installed",
						target, strerror(errno), s->new.m.name);
					for (; i < s->npend; i++)
						untmp(s, &s->pend[i]);
					ok = 0;
				}
				free(tmp);
			}
			free(target);
			if (!ok)
				break;
			if (pd->how == PKGNEW) {
				char *line = xsprintf("Kept /%s, which has been changed; the new "
					"one is /%s.pkgnew\n", path, path), *all;

				say("%s", line);
				all = xsprintf("%s%s", keptlines ? keptlines : "", line);
				free(line);
				free(keptlines);
				keptlines = all;
			}
		}
		ninstalls++;
		if (ok && kept)
			for (i = 0; kern[i]; i++)
				say("Type `reboot' to start the new kernel, %s.  The old one is %s.old.\n",
					kern[i], kern[i]);
		freev(kern);
		if (s->nleft)
			claim_left(s);
		if (s->have_old && deferring && ofsystem(&s->old.m) && ofsystem(&s->new.m))
			keep_dropped(s);
		else if (s->have_old)
			remove_leftovers(s);
		s->new.installed = time(NULL);
		s->new.from = xstrdup(from);
		s->new.server = server ? xstrdup(server) : NULL;
		if (writerecord(&s->new) < 0)
			ok = 0;
		if (ok) {
			char **sh = shells(&s->new.m);

			if (s->have_old)
				drop_shells(&s->old.m, &s->new.m);
			for (i = 0; sh[i]; i++)
				etcshells(sh[i], 1);
			freev(sh);
			handover(s);
			if (!s->have_old)
				keepmessage(&s->new.m);
			if (s->ndead)
				forget_stopped(s->new.m.name);
		}
	}
	if (s->noted) {
		char *note = rootpath(PKGDIR "/installing");

		close(s->note);
		unlink(note);
		free(note);
	}
	free(s->tops);
	for (i = 0; i < s->nleft; i++)
		free(s->left[i]);
	free(s->left);
	for (i = 0; i < s->ntook; i++) {
		free(s->took[i]);
		free(s->whose[i]);
	}
	free(s->took);
	free(s->whose);
	free(s->pend);
	for (i = 0; i < s->nmade; i++)
		free(s->made[i]);
	free(s->made);
	free(s->tmp);
	free(s->lastdir);
	free(s->target);
	free(s->meta);
	freerecord(&s->new);
	if (s->have_old)
		freerecord(&s->old);
	release();
	return ok ? 0 : -1;
}

struct peek {
	struct meta *m;
	char *buf;
	size_t len;
	const char *err;
	int got;
};

static int
peek_begin(void *arg, struct tarentry *e)
{
	struct peek *p = arg;

	if (strcmp(e->name, "+PKG") || e->type != '0' || e->size > METAMAX) {
		p->err = "not a package: does not start with +PKG";
		return -1;
	}
	p->buf = xmalloc(e->size + 1);
	return 0;
}

static int
peek_data(void *arg, const unsigned char *d, size_t n)
{
	struct peek *p = arg;

	memcpy(p->buf + p->len, d, n);
	p->len += n;
	return 0;
}

static int
peek_end(void *arg)
{
	struct peek *p = arg;

	p->buf[p->len] = 0;
	if (parsemeta(p->buf, p->m, &p->err) < 0)
		return -1;
	p->got = 1;
	return 1;		/* that's all we want */
}

int
package_meta(const char *file, struct meta *m)
{
	struct peek p;
	struct tar t;
	const char *gzerr = NULL;

	memset(&p, 0, sizeof(p));
	memset(&t, 0, sizeof(t));
	p.m = m;
	t.begin = peek_begin;
	t.data = peek_data;
	t.end = peek_end;
	t.arg = &p;
	if (access(file, R_OK) < 0) {
		warn("can't open %s: %s", file, strerror(errno));
		return -1;
	}
	unpack(file, &t, &gzerr);
	free(p.buf);
	if (!p.got) {
		warn("%s: %s", file, p.err ? p.err : t.err ? t.err : gzerr ? gzerr :
			"not a package");
		return -1;
	}
	return 0;
}

int
remove_package(const char *name, const char *prefix)
{
	struct record r;
	char **dirs, *path, *why;
	int i, nd = 0, ret = 0;

	if (readrecord(name, &r) < 0) {
		warn("%s: not installed", name);
		return -1;
	}
	if ((why = shells_in_use(&r.m, NULL))) {
		warn("can't remove %s: %s", name, why);
		free(why);
		freerecord(&r);
		return -1;
	}
	say("%sDeinstalling %s-%s...\n", prefix, r.m.name, r.m.version);
	hold();
	dirs = xmalloc(r.n * sizeof(char *) + 1);
	for (i = 0; i < r.n; i++) {
		struct entry *e = &r.e[i];
		char *p = xsprintf("%s/%s", root, e->path);

		if (e->type == 'd') {
			dirs[nd++] = p;
			continue;
		}
		if (remove_entry(e, p, metahas(&r.m, "config", e->path)) < 0)
			ret = -1;
		free(p);
	}
	rmdirs(dirs, nd);
	for (i = 0; i < nd; i++)
		free(dirs[i]);
	free(dirs);
	if (ret == 0) {
		path = xsprintf("%s%s/installed/%s", root, PKGDIR, name);
		unlink(path);
		free(path);
		drop_shells(&r.m, NULL);
		forget_stopped(name);
	} else
		warn("%s is only partly removed; its record is kept", name);
	freerecord(&r);
	release();
	return ret;
}

/*
 * What check_package found that a command repairs, each as " NAME NAME": the packages
 * with something to put back, which installing them again does, and the needed packages
 * that are not installed.
 */
static char *refit, *lack;

/* name at the end of *list, if it is not in it */
static void
addname(char **list, const char *name)
{
	size_t len = strlen(name);
	char *p, *t;

	for (p = *list; p && (p = strstr(p, name)); p += len)
		if (p[-1] == ' ' && (!p[len] || p[len] == ' '))
			return;
	t = xsprintf("%s %s", *list ? *list : "", name);
	free(*list);
	*list = t;
}

static void
advise(const char *lead, const char *cmd, char **names)
{
	if (!*names)
		return;
	say("%s%c`pkg %s%s'.\n", lead, strlen(lead) + strlen(cmd) + strlen(*names) > 71 ?
		'\n' : ' ', cmd, *names);
	free(*names);
	*names = NULL;
}

void
checkadvice(void)
{
	advise("To put the files back, type", "install -f", &refit);
	advise("To install what is missing, type", "install", &lack);
}

/*
 * Says what has changed. A config file is only looked for: it's the system's to change.
 * Owners are looked at only when root checks, as only root installs files as theirs.
 * A package from a repository can be installed again to put back what has changed, but
 * not what only root can read.
 */
int
check_package(struct record *r, const char *label)
{
	struct record other;
	char **sh;
	long done = 0, total = 0;
	int i, bad = 0, fix = 0, root_user = getuid() == 0;

	for (i = 0; i < r->n; i++)
		if (r->e[i].type == 'f')
			total += r->e[i].size;
	for (i = 0; i < r->n; i++) {
		struct entry *e = &r->e[i];
		char *p = xsprintf("%s/%s", root, e->path), link[256], *q;
		uint32_t crc;
		const char *problem = NULL;
		struct stat st, to;
		ssize_t n;
		int cfg = e->type == 'f' && metahas(&r->m, "config", e->path);

		if (lstat(p, &st) < 0)
			problem = "missing file";
		else if (cfg)
			;
		else if (e->type == 'h') {
			q = xsprintf("%s/%s", root, e->target);
			if (lstat(q, &to) < 0 || to.st_ino != st.st_ino || to.st_dev != st.st_dev)
				problem = "no longer linked to its other name:";
			free(q);
		}
		else if (e->type == 'd' && !S_ISDIR(st.st_mode))
			problem = "not a directory:";
		else if (e->type == 'l' && (!S_ISLNK(st.st_mode) ||
		    (n = readlink(p, link, sizeof(link) - 1)) < 0 ||
		    (link[n] = 0, strcmp(link, e->target))))
			problem = "symbolic link changed:";
		else if (e->type == 'f' && !S_ISREG(st.st_mode))
			problem = "not a file:";
		else if (e->type == 'f' && st.st_size != e->size)
			problem = "checksum mismatch for";
		else if (e->type == 'f' && crcfile(p, &crc) < 0)
			problem = "can't read";
		else if (e->type == 'f' && crc != e->crc)
			problem = "checksum mismatch for";
		else if (e->type == 'f' && (st.st_mode & 07777) != e->mode)
			problem = "permissions changed for";
		else if (e->type == 'f' && root_user && (st.st_uid != e->uid || st.st_gid != e->gid))
			problem = "owner changed for";
		if (problem) {
			say("%s-%s: %s /%s\n", r->m.name, r->m.version, problem, e->path);
			bad++;
			fix |= strcmp(problem, "can't read");
		}
		if (e->type == 'f')
			done += e->size;
		if (total)
			showstatus(label, done, total);
		free(p);
	}
	sh = shells(&r->m);
	for (i = 0; sh[i]; i++)
		if (etcshells(sh[i], 0) != 1) {
			say("%s-%s: not in /etc/shells: %s\n", r->m.name, r->m.version, sh[i]);
			bad++;
			fix = 1;
		}
	freev(sh);
	if (fix && r->server)
		addname(&refit, r->m.name);
	sh = metaneeds(&r->m);
	for (i = 0; sh[i]; i++)
		if (strcmp(sh[i], r->m.name) && readhead(sh[i], &other) < 0) {
			say("%s-%s: needs %s, which is not installed\n", r->m.name, r->m.version,
				sh[i]);
			bad++;
			addname(&lack, sh[i]);
		} else if (strcmp(sh[i], r->m.name)) {
			const char *version = needversion(sh[i]);

			if (version && vercmp(other.m.version, version) < 0) {
				say("%s-%s: needs %s %s or later, and %s is installed\n",
					r->m.name, r->m.version, sh[i], version, other.m.version);
				bad++;
				addname(&lack, sh[i]);
			}
			freerecord(&other);
		}
	freev(sh);
	return bad ? -1 : 0;
}

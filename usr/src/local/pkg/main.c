/* pkg: installs software on 2.11BSD, from repositories or from package files */
#include "pkg.h"
#include "http.h"

const char *root = "";

static char opt[128];		/* the command's options given, by letter */
static const char *repo;	/* -r: the repository to take packages from */

static const struct command {
	const char *name, *opts, *args, *what, *help;
	int min, max;		/* how many arguments; max -1 for any number */
	int locks;		/* changes things */
} commands[] = {
	{ "add", "f", "[-f] file ...", "install package files",
		"  -f       install even if that version is already installed, or a package it\n"
		"           needs is not\n",
		1, -1, 1 },
	{ "check", "as", "[-s] [-a | package ...]", "check installed files against their checksums",
		"  -s       check the files' checksums (the default)\n"
		"  -a       check every package (the default)\n",
		0, -1, 0 },
	{ "delete", "fny", "[-fny] package ...", "remove packages",
		"  -f       remove even pkg itself, a package of the system (base-), or one\n"
		"           that an installed package needs\n"
		"  -n       show what would be done, but don't do it\n"
		"  -y       don't ask for confirmation\n",
		1, -1, 1 },
	{ "help", "", "[command]", "how to use pkg, or a command", "", 0, 1, 0 },
	{ "info", "aeFl", "[-a | -e | -l] [package ...] | -F file",
		"show packages, installed or not, or a package file",
		"  -a       list all installed packages (the default)\n"
		"  -e       print nothing; the exit status is 0 if they are installed\n"
		"  -l       list the files they installed\n"
		"  -F file  show a package file\n",
		0, -1, 0 },
	{ "install", "fnr:Uxy", "[-fnUxy] [-r repo] package ...",
		"install packages from the repositories",
		"  -f       reinstall packages that are already installed\n"
		"  -n       show what would be done, but don't do it\n"
		"  -r repo  take packages from that repository\n"
		"  -U       don't update the package lists first\n"
		"  -x       the names are patterns: install every package that matches\n"
		"  -y       don't ask for confirmation\n"
		"The package base is the system, and src is its source code.\n",
		1, -1, 1 },
	{ "remove", "fny", "[-fny] package ...", "the same as delete", "", 1, -1, 1 },
	{ "search", "cr:", "[-c] [-r repo] [word]", "find packages by name or comment",
		"  -c       search the comments only\n"
		"  -r repo  search that repository only\n"
		"Lists the packages with the word in their name or comment, in upper or lower\n"
		"case.  Without a word, lists all but the packages of the system (base-, src-).\n",
		0, 1, 0 },
	{ "update", "f", "[-f]", "get the repositories' package lists",
		"  -f       check the lists even if unchanged, and accept an older one\n",
		0, 0, 1 },
	{ "upgrade", "nr:Uy", "[-nUy] [-r repo] [package ...]",
		"install newer versions of installed packages",
		"  -n       show what would be done, but don't do it\n"
		"  -r repo  take packages from that repository\n"
		"  -U       don't update the package lists first\n"
		"  -y       don't ask for confirmation\n",
		0, -1, 1 },
	{ "version", "v", "[-v]", "compare installed packages with the repositories",
		"Each installed package is marked = if it's up to date, < if a repository has\n"
		"a newer version, > if only an older one, and ? if none has it.\n"
		"  -v       print it in words\n",
		0, 0, 0 },
	{ "which", "", "/path | command", "which package installed a file",
		"A name with no / in it is a command, which is looked for along PATH.  A path\n"
		"must start with / and have no . or .. in it.\n", 1, 1, 0 },
};
#define NCOMMANDS	(int)(sizeof(commands) / sizeof(commands[0]))

/* s to fd, freed */
static void
put(int fd, char *s)
{
	write(fd, s, strlen(s));
	free(s);
}

static void
usage(int fd)
{
	int i;

	put(fd, xstrdup("usage: pkg [-v] [-r rootdir] command [argument ...]\n\n"
		"  -v          print pkg's version\n"
		"  -r rootdir  act on the system installed under rootdir instead of /\n\n"
		"Commands:\n"));
	for (i = 0; i < NCOMMANDS; i++)
		put(fd, xsprintf("  %-9s %s\n", commands[i].name, commands[i].what));
	put(fd, xstrdup("\nType `pkg help command' for more about a command.\n"));
}

/* A mistake on the command line: says what, and returns pkg's exit status for one */
static int
mistake(const char *fmt, ...)
{
	char buf[300];
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	warn("%s", buf);
	return 2;
}

/* The same, for a command, with its usage */
static int
badusage(const struct command *c, const char *fmt, ...)
{
	char buf[300];
	va_list ap;

	if (fmt) {
		va_start(ap, fmt);
		vsnprintf(buf, sizeof(buf), fmt, ap);
		va_end(ap);
		warn("%s", buf);
	}
	put(2, xsprintf("usage: pkg %s %s\n", c->name, c->args));
	return 2;
}

static int
ask(const char *question)
{
	char c, first = 0;
	int n;

	if (opt['y'])
		return 1;
	say("%s [y/N]: ", question);
	while ((n = read(0, &c, 1)) == 1 && c != '\n')
		if (!first)
			first = c;
	if (n != 1)
		say("\n");
	return first == 'y' || first == 'Y';
}

/* An installed package's record, with head only its first lines (readhead): -1, having
   said so, if it isn't installed */
static int
installed(const char *name, struct record *r, int head)
{
	if (validname(name) && (head ? readhead(name, r) : readrecord(name, r)) == 0)
		return 0;
	warn("%s: not installed", name);
	return -1;
}

static void
listrow(const char *name, const char *version, const char *comment)
{
	char *nv = xsprintf("%s-%s", name, version);

	say("%-20s %s\n", nv, comment);
	free(nv);
}

/*
 * Where an installed package's new versions come from: the repository it came from. One
 * installed from a file follows the first repository that has it. NULL if there's none,
 * with *gone set if that's because pkg no longer has a list from its repository.
 */
static struct avail *
follows(struct index *ix, struct record *r, int *gone)
{
	struct server *s = NULL;

	*gone = 0;
	if (r->server && !(s = findserver(ix, r->server))) {
		*gone = 1;
		return NULL;
	}
	return findavail(ix, r->m.name, s);
}

static void
gonewarn(struct record *r)
{
	warn("%s came from %s, and pkg has no package list from there.\n"
		"Type `pkg install -r repo %s' to get it from another repository.",
		r->m.name, r->server, r->m.name);
}

/*
 * The package name means: from the repository -r names, if it does; otherwise, if it's
 * installed, from the repository it came from, and if not, from the first that has it.
 * NULL, having said why, if there's none.
 */
static struct avail *
choose(struct index *ix, const char *name, struct server *only)
{
	struct avail *a = NULL;
	struct record r;
	int gone = 0;

	if (!validname(name))
		;
	else if (only || readhead(name, &r) < 0)
		a = findavail(ix, name, only);
	else {
		if (!(a = follows(ix, &r, &gone)) && gone)
			gonewarn(&r);
		freerecord(&r);
	}
	if (!a && !gone)
		warn("No packages available to install matching '%s' have been found in the "
			"repositories", name);
	return a;
}

/* The repository -r names: -1, having said so, if there's none */
static int
onlyrepo(struct index *ix, struct server **only)
{
	*only = NULL;
	if (repo && !(*only = findserver(ix, repo))) {
		warn("%s: no such repository", repo);
		return -1;
	}
	return 0;
}

/* The system's packages, which go together, and their sources */
#define BASE(name)	(!strncmp((name), "base-", 5))
#define SRC(name)	(!strncmp((name), "src-", 4))

/*
 * What install, upgrade and delete are to do: a job for each package, which they show,
 * and do once it's agreed.
 */
enum { INSTALL, UPGRADE, DOWNGRADE, REINSTALL, REMOVE };

struct job {
	int kind;
	struct avail *a;	/* what to install; NULL to remove */
	const char *name;
	char *old;		/* the version installed, if any */
	long oldsize;		/* its flatsize */
	char **needs;		/* and the packages it needs */
	int sys;		/* the package is one of the system's */
	int kern;		/* the version installed has a kernel */
};

static const char *const heads[] = {
	"New packages to be INSTALLED:", "Installed packages to be UPGRADED:",
	"Installed packages to be DOWNGRADED:", "Installed packages to be REINSTALLED:",
	"Installed packages to be REMOVED:"
};
static const char *const done[] = {
	"installed", "upgraded", "downgraded", "reinstalled", "removed"
};

/* Where name's job is in j, or -1 */
static int
jobof(struct job *j, int n, const char *name)
{
	int i;

	for (i = 0; i < n; i++)
		if (!strcmp(j[i].name, name))
			return i;
	return -1;
}

/* A new job for name, of kind, at the end of j; NULL if name has one already */
static struct job *
addjob(struct job *j, int *n, const char *name, int kind)
{
	if (jobof(j, *n, name) >= 0)
		return NULL;
	memset(&j[*n], 0, sizeof(*j));
	j[*n].name = name;
	j[*n].kind = kind;
	j[*n].sys = BASE(name) || SRC(name);
	return &j[(*n)++];
}

static void
setold(struct job *j, struct record *r)
{
	char **kern = metavalues(&r->m, "kernel");

	j->old = xstrdup(r->m.version);
	j->oldsize = r->m.flatsize;
	j->needs = metaneeds(&r->m);
	j->sys |= ofsystem(&r->m);
	j->kern = kern[0] != NULL;
	freev(kern);
}

static void
showplan(struct job *j, int n, int tags)
{
	long space = 0, down = 0;
	int k, i, count[5];

	say("The following %d package(s) will be affected:\n", n);
	for (k = 0; k < 5; k++)
		for (count[k] = i = 0; i < n; i++) {
			struct job *p = &j[i];
			char *tag;

			if (p->kind != k)
				continue;
			if (!count[k]++)
				say("\n%s\n", heads[k]);
			tag = tags && p->a ? xsprintf(" [%s]", p->a->s->name) : xstrdup("");
			if (k == REMOVE)
				say("\t%s: %s\n", p->name, p->old);
			else if (k == INSTALL)
				say("\t%s: %s%s\n", p->name, p->a->m.version, tag);
			else if (k == REINSTALL)
				say("\t%s-%s%s\n", p->name, p->a->m.version, tag);
			else
				say("\t%s: %s -> %s%s\n", p->name, p->old, p->a->m.version, tag);
			free(tag);
			if (p->a) {
				space += p->a->m.flatsize;
				if (!filepath(p->a->s->url))
					down += p->a->size;
			}
			space -= p->oldsize;
		}
	say("\n");
	for (k = 0; k < 5; k++)
		if (count[k])
			say("Number of packages to be %s: %d\n", done[k], count[k]);
	if (space > 0)
		say("\nThe process will require %s more space.\n", size_str(space));
	else if (space < 0)
		say("\nThe operation will free %s.\n", size_str(-space));
	if (down > 0)
		say("%s%s to be downloaded.\n", space ? "" : "\n", size_str(down));
	say("\n");
	for (i = 0; i < n; i++)
		if (j[i].a && j[i].kern)
			otherkernels(j[i].name);
}

static int
install_avail(struct avail *a, const char *prefix)
{
	char *path, *url;
	int r, own;

	if (!a->s->key)
		warn("the package list from %s is not signed: installing %s unchecked", a->s->name,
			a->m.name);
	if ((own = fetch_package(a, prefix, &path)) < 0)
		return -1;
	url = xsprintf("%s%s", a->s->url, a->file);
	r = install_file(path, url, a->s->name, a->m.name, prefix, 1);
	if (!own) {
		unlink(path);
		downloading(NULL);
	}
	free(path);
	free(url);
	return r;
}

/*
 * Shows the jobs, and does them if that's agreed: pkg's exit status. system says that the
 * jobs are an upgrade of the system (unit, cmd_upgrade). Such an upgrade removes nothing
 * of the system until every package of the system is installed. If one of them fails, the
 * packages the server dropped stay, and so do the files the upgraded packages no longer
 * have, because the package that failed may be the one that takes them over.
 */
static int
run(struct job *j, int n, int tags, const char *question, int system)
{
	char prefix[16];
	int i, r, bad = 0, sysbad = 0;

	showplan(j, n, tags);
	if (opt['n'])
		return 0;
	if (!ask(question))
		return 1;
	defer_removals(system);
	for (i = 0; i < n; i++) {
		sprintf(prefix, "[%d/%d] ", i + 1, n);
		if (j[i].a) {
			r = install_avail(j[i].a, prefix) < 0;
			sysbad |= r && j[i].sys;
		} else if (system && sysbad)
			continue;
		else
			r = remove_package(j[i].name, prefix) < 0;
		bad |= r;
	}
	defer_removals(0);
	if (system && sysbad)
		warn("the upgrade of the system is not finished, so nothing of the system has "
			"been removed.\nType `pkg upgrade' to finish it.");
	else if (system)
		bad |= remove_dropped() < 0;
	showmessages();
	return bad;
}

/* How many packages are installed */
static int
ninstalled(void)
{
	char **names;
	int i, n = listinstalled(&names);

	for (i = 0; i < n; i++)
		free(names[i]);
	free(names);
	return n;
}

/*
 * The system is one unit. If the jobs install or upgrade a base- package, they also bring
 * every installed base- package up to date with the server that one comes from, install
 * the base- packages new there, and remove those it no longer has; and the same for the
 * src- packages installed, but for installing new ones. The system's other packages that
 * are installed, such as cc and games (origin system/...), are brought up to date too:
 * they are made by the same build. Removing comes last, once what
 * takes over its files is in place. j has room for every package installed and listed.
 * Whether the jobs are such an upgrade of the system.
 *
 * from is NULL, or the server that the installed base- packages follow. Then the system
 * is brought up to date with it even if no job is for a base- package: an upgrade that
 * stopped after the last of those may not have installed a package new to the system, or
 * removed one the server no longer has.
 */
static int
unit(struct index *ix, struct job *j, int *nj, struct server *from)
{
	struct server *s = NULL;
	struct record r;
	struct job *p, t;
	struct avail *a;
	char **names;
	int i, k, n, more, forced = 0, before = *nj;

	for (i = 0; i < *nj && !s; i++)
		if (j[i].a && BASE(j[i].name))
			s = j[i].a->s;
	if (!s) {
		if (!(s = from))
			return 0;
		forced = 1;
	}
	n = listinstalled(&names);
	for (i = 0; i < n; i++) {
		int part = BASE(names[i]) || SRC(names[i]);

		a = findavail(ix, names[i], s);
		if ((part || a) && readhead(names[i], &r) == 0) {
			if (a && (part || ofsystem(&r.m)) &&
			    vercmp(a->m.version, r.m.version) > 0) {
				if ((p = addjob(j, nj, a->m.name, UPGRADE))) {
					p->a = a;
					setold(p, &r);
				}
			} else if (part && !a && r.server && !strcmp(r.server, s->name) &&
			    (p = addjob(j, nj, names[i], REMOVE))) {
				setold(p, &r);
				names[i] = NULL;	/* the job's now */
			}
			freerecord(&r);
		}
		free(names[i]);
	}
	free(names);
	for (i = 0; i < ix->n; i++) {
		a = &ix->a[i];
		if (a->s != s || !BASE(a->m.name) || findavail(ix, a->m.name, s) != a)
			continue;
		if (readhead(a->m.name, &r) == 0)
			freerecord(&r);
		else if ((p = addjob(j, nj, a->m.name, INSTALL)))
			p->a = a;
	}
	more = *nj > before;
	/* and pkg, which a system needs to install its fixes: first, so that a system whose
	   install stopped part way has it */
	if (readhead("pkg", &r) == 0)
		freerecord(&r);
	else if ((a = findavail(ix, "pkg", s)) && (p = addjob(j, nj, a->m.name, INSTALL))) {
		p->a = a;
		t = *p;
		for (; p > j; p--)
			p[0] = p[-1];
		j[0] = t;
		before++;
	}
	for (i = before, k = before; i < *nj; i++)	/* the removals last, in order */
		if (j[i].kind != REMOVE) {
			t = j[i];
			for (p = &j[i]; p > &j[k]; p--)
				p[0] = p[-1];
			j[k++] = t;
		}
	if (more && !forced)
		say("The packages of the system are upgraded together, so the others that are\n"
			"out of date are included.\n");
	return more || !forced;
}

/*
 * A package can name others that it needs ("needs" lines), and the version that one has to
 * have or be later than. Those that are not installed, or are too old, and have no job get
 * one, and so in turn for what they need. A needed package comes from the repository of the
 * package that needs it, or if that repository does not have it, or not a version late
 * enough, from the first that does. -1, having said so, if no repository has one.
 */
static int
needed(struct index *ix, struct job *j, int *nj)
{
	struct record r;
	struct avail *a;
	struct job *p;
	const char *version, *has;
	char **v, *what;
	int i, k, s, old, bad = 0;

	for (i = 0; i < *nj; i++) {	/* the jobs added here are gone through too */
		if (!j[i].a)
			continue;
		v = metaneeds(&j[i].a->m);
		for (k = 0; v[k]; k++) {
			version = needversion(v[k]);
			if ((s = jobof(j, *nj, v[k])) >= 0) {
				has = j[s].a ? j[s].a->m.version : NULL;
				if (version && has && vercmp(has, version) < 0) {
					warn("%s needs %s %s or later, and %s is to be installed",
						j[i].name, v[k], version, has);
					bad = 1;
				}
				continue;
			}
			old = readhead(v[k], &r) == 0;
			if (old && (!version || vercmp(r.m.version, version) >= 0)) {
				freerecord(&r);
				continue;
			}
			a = findavail(ix, v[k], j[i].a->s);
			for (s = 0; s < ix->ns && (!a ||
			    (version && vercmp(a->m.version, version) < 0)); s++)
				a = findavail(ix, v[k], &ix->s[s]);
			what = version ? xsprintf("%s %s or later", v[k], version) : xstrdup(v[k]);
			if (!a || (version && vercmp(a->m.version, version) < 0)) {
				warn("%s needs %s, which no repository has", j[i].name, what);
				bad = 1;
			} else if ((p = addjob(j, nj, a->m.name, old ? UPGRADE : INSTALL))) {
				p->a = a;
				if (old)
					setold(p, &r);
				say("%s needs %s, so %s is %s too.\n", j[i].name, what,
					a->m.name, old ? "upgraded" : "installed");
			}
			free(what);
			if (old)
				freerecord(&r);
		}
		freev(v);
	}
	return bad ? -1 : 0;
}

/* order's: puts job i in out, after the jobs for the packages it needs. Each goes in
   once, which also ends it for packages that need each other. */
static void
place(struct job *j, int n, int i, int removing, struct job *out, int *no, char *seen)
{
	char **v;
	int k, m;

	if (seen[i])
		return;
	seen[i] = 1;
	v = removing ? j[i].needs : j[i].a ? metaneeds(&j[i].a->m) : NULL;
	for (k = 0; v && v[k]; k++)
		if ((m = jobof(j, n, v[k])) >= 0 && (removing || j[m].a))
			place(j, n, m, removing, out, no, seen);
	if (!removing)
		freev(v);
	out[(*no)++] = j[i];
}

/*
 * Puts the jobs in an order that installs a package after the packages it needs, or with
 * removing, removes it before them. Jobs that do not need one another stay in the order
 * they were in.
 */
static void
order(struct job *j, int n, int removing)
{
	struct job *out = xmalloc((n + 1) * sizeof(*j));
	char *seen = xmalloc(n + 1);
	int i, no = 0;

	memset(seen, 0, n + 1);
	if (removing)
		for (i = n; i-- > 0;)
			place(j, n, i, 1, out, &no, seen);
	else
		for (i = 0; i < n; i++)
			place(j, n, i, 0, out, &no, seen);
	for (i = 0; i < n; i++)
		j[i] = out[removing ? n - 1 - i : i];
	free(out);
	free(seen);
}

/* Whether an installed package that has no job needs a package that has one: says which */
static int
stillneeded(struct job *j, int nj)
{
	struct record r;
	char **names, **v;
	int i, k, n = listinstalled(&names), bad = 0;

	for (i = 0; i < n; i++) {
		if (jobof(j, nj, names[i]) < 0 && readhead(names[i], &r) == 0) {
			v = metaneeds(&r.m);
			for (k = 0; v[k]; k++)
				if (jobof(j, nj, v[k]) >= 0) {
					warn("%s needs %s; delete %s too, or type `pkg delete -f "
						"%s' to remove %s anyway", names[i], v[k],
						names[i], v[k], v[k]);
					bad = 1;
				}
			freev(v);
			freerecord(&r);
		}
		free(names[i]);
	}
	free(names);
	return bad;
}

/* With -x, the names of the packages the patterns match, each once: -1 having said so
   if one matches none */
static int
matching(struct index *ix, struct server *only, char **pats, int n, char ***names)
{
	int i, k, m, nn = 0, bad = 0;

	*names = xmalloc((ix->n + 1) * sizeof(char *));
	for (k = 0; k < n; k++) {
		int found = 0;

		for (i = 0; i < ix->n; i++) {
			struct avail *a = &ix->a[i];

			if ((only && a->s != only) || !match(pats[k], a->m.name))
				continue;
			found = 1;
			for (m = 0; m < nn && strcmp((*names)[m], a->m.name); m++)
				;
			if (m == nn)
				(*names)[nn++] = a->m.name;
		}
		if (!found) {
			warn("No packages available to install matching '%s' have been found in "
				"the repositories", pats[k]);
			bad = 1;
		}
	}
	return bad ? -1 : nn;
}

/*
 * Without -x, the names to install: base, the system, is every package whose name starts
 * with base-, and src, its sources, those with src-, unless a package has the name.
 * -1, having said so, if a set has none.
 */
static int
sets(struct index *ix, struct server *only, char **args, int n, char ***names)
{
	int i, k, m, nn = 0, bad = 0, found;
	size_t len;

	*names = xmalloc((n + ix->n + 1) * sizeof(char *));
	for (k = 0; k < n; k++) {
		if ((strcmp(args[k], "base") && strcmp(args[k], "src")) ||
		    findavail(ix, args[k], only)) {
			(*names)[nn++] = args[k];
			continue;
		}
		len = strlen(args[k]);
		found = 0;
		for (i = 0; i < ix->n; i++) {
			const char *name = ix->a[i].m.name;

			if ((only && ix->a[i].s != only) || strncmp(name, args[k], len) ||
			    name[len] != '-')
				continue;
			found = 1;
			for (m = 0; m < nn && strcmp((*names)[m], name); m++)
				;
			if (m == nn)
				(*names)[nn++] = name;
		}
		if (!found) {
			warn("No packages available to install matching '%s' have been found in "
				"the repositories", args[k]);
			bad = 1;
		}
	}
	return bad ? -1 : nn;
}

static int
cmd_install(char **args, int n)
{
	struct index ix;
	struct server *only;
	struct job *j, *p;
	char **names = args;
	int i, nj = 0, bad = 0, system;

	if (!opt['U'])
		update(0);
	if (loadindex(&ix) < 0 || onlyrepo(&ix, &only) < 0)
		return 1;
	if ((n = opt['x'] ? matching(&ix, only, args, n, &names) :
	    sets(&ix, only, args, n, &names)) < 0)
		return 1;
	j = xmalloc((n + ix.n + ninstalled() + 1) * sizeof(*j));
	for (i = 0; i < n; i++) {
		struct avail *a = choose(&ix, names[i], only);
		struct record r;
		int c;

		if (!a) {
			bad = 1;
			continue;
		}
		if (readhead(a->m.name, &r) < 0) {
			if ((p = addjob(j, &nj, a->m.name, INSTALL)))
				p->a = a;
			continue;
		}
		c = vercmp(a->m.version, r.m.version);
		if ((c || !r.server || strcmp(r.server, a->s->name) || opt['f']) &&
		    (p = addjob(j, &nj, a->m.name, c > 0 ? UPGRADE : c < 0 ? DOWNGRADE :
		    REINSTALL))) {
			p->a = a;
			setold(p, &r);
		}
		freerecord(&r);
	}
	if (bad || needed(&ix, j, &nj) < 0)
		return 1;
	system = unit(&ix, j, &nj, NULL);
	if (needed(&ix, j, &nj) < 0)	/* what unit added may need more */
		return 1;
	order(j, nj, 0);
	if (!nj) {
		say("The most recent versions of packages are already installed\n");
		return 0;
	}
	return run(j, nj, ix.ns > 1, "Proceed with this action?", system);
}

/*
 * pkg upgrades itself before anything else, as the others' new versions may need the new
 * pkg, and then runs the new pkg to do the rest. Not with -r rootdir, where the pkg
 * running isn't the one it upgraded.
 */
static int
upgrade_self(struct job *j, int *n, int self, char **args, int nargs)
{
	char **argv;
	int i, k = 0, r;

	say("New version of pkg detected; it needs to be installed first.\n");
	if ((r = run(&j[self], 1, 0, "Proceed with this action?", 0)))
		return r;
	if (!*root) {
		argv = xmalloc((nargs + 6) * sizeof(char *));
		argv[k++] = SELF;
		argv[k++] = "upgrade";
		argv[k++] = "-U";
		if (opt['y'])
			argv[k++] = "-y";
		if (repo) {
			argv[k++] = "-r";
			argv[k++] = (char *)repo;
		}
		for (i = 0; i < nargs; i++)
			if (strcmp(args[i], SELF))
				argv[k++] = args[i];
		argv[k] = NULL;
		execve(SELFPROG, argv, environ);
		warn("can't run the new pkg, %s: %s; continuing with this one", SELFPROG,
			strerror(errno));
	}
	for (i = self; i < *n - 1; i++)
		j[i] = j[i + 1];
	(*n)--;
	return 0;
}

static int
cmd_upgrade(char **args, int n)
{
	struct index ix;
	struct server *only, *from = NULL;
	struct job *j, *p;
	char **names = args;
	int i, nj = 0, bad = 0, stuck = 0, self = -1, all = n == 0, system;

	if (!opt['U'])
		update(0);
	if (loadindex(&ix) < 0 || onlyrepo(&ix, &only) < 0)
		return 1;
	if (all)
		n = listinstalled(&names);
	j = xmalloc((n + ix.n + ninstalled() + 1) * sizeof(*j));
	for (i = 0; i < n; i++) {
		struct record r;
		struct avail *a;
		int gone = 0;

		if (all ? readhead(names[i], &r) < 0 : installed(names[i], &r, 1) < 0) {
			bad |= !all;
			continue;
		}
		a = only ? findavail(&ix, r.m.name, only) : follows(&ix, &r, &gone);
		if (all && a && !from && BASE(r.m.name))
			from = a->s;
		if (gone) {
			gonewarn(&r);
			bad |= !all;
			stuck = 1;
		} else if (a && vercmp(a->m.version, r.m.version) > 0 &&
		    (p = addjob(j, &nj, a->m.name, UPGRADE))) {
			p->a = a;
			setold(p, &r);
		}
		freerecord(&r);
	}
	if (needed(&ix, j, &nj) < 0)
		return 1;
	system = unit(&ix, j, &nj, from);
	if (needed(&ix, j, &nj) < 0)	/* what unit added may need more */
		return 1;
	order(j, nj, 0);
	for (i = 0; i < nj; i++)
		if (j[i].kind == UPGRADE && !strcmp(j[i].name, SELF))
			self = i;
	/* Without names, the jobs are every package that is out of date. If none of them is
	   a base- package, such as when only source packages have changed, unit has done
	   nothing, but those of the system among them are an upgrade of the system too. */
	for (i = 0; all && i < nj; i++)
		system |= j[i].a && j[i].sys;
	if (!nj) {
		if (!bad && !stuck)
			say("Your packages are up to date.\n");
		return bad;
	}
	if (self >= 0 && nj > 1 && !opt['n'] && (i = upgrade_self(j, &nj, self,
	    all ? NULL : args, all ? 0 : n)))
		return i;
	return run(j, nj, ix.ns > 1, "Proceed with this action?", system) | bad;
}

/*
 * After a delete: names the packages that the deleted ones needed and that no installed
 * package needs now. pkg does not know whether such a package was asked for by name or
 * came with another, so it only says how to remove it.
 */
static void
unneeded(struct job *j, int nj)
{
	struct record r;
	char **names, **v, **c, *list, *cmd, *t;
	int i, k, m, nc = 0, n;

	for (i = n = 0; i < nj; i++)
		for (k = 0; j[i].needs && j[i].needs[k]; k++)
			n++;
	if (!n)
		return;
	c = xmalloc(n * sizeof(*c));
	for (i = 0; i < nj; i++)
		for (k = 0; j[i].needs && j[i].needs[k]; k++) {
			const char *name = j[i].needs[k];

			for (m = 0; m < nc && strcmp(c[m], name); m++)
				;
			if (m < nc || BASE(name) || !strcmp(name, SELF) || readhead(name, &r) < 0)
				continue;
			freerecord(&r);
			c[nc++] = j[i].needs[k];
		}
	n = nc ? listinstalled(&names) : 0;
	for (i = 0; i < n; i++) {
		if (readhead(names[i], &r) == 0) {
			v = metaneeds(&r.m);
			for (k = 0; v[k]; k++)
				for (m = 0; m < nc; m++)
					if (!strcmp(c[m], v[k])) {
						for (nc--; m < nc; m++)
							c[m] = c[m + 1];
						break;
					}
			freev(v);
			freerecord(&r);
		}
		free(names[i]);
	}
	if (n)
		free(names);
	if (nc) {
		list = xstrdup("");
		cmd = xstrdup("");
		for (m = 0; m < nc; m++) {
			t = xsprintf("%s%s%s", list, !m ? "" : m == nc - 1 ? " or " : ", ", c[m]);
			free(list);
			list = t;
			t = xsprintf("%s %s", cmd, c[m]);
			free(cmd);
			cmd = t;
		}
		say("Nothing installed needs %s now.  To remove %s, type%c`pkg delete%s'.\n",
			list, nc > 1 ? "them" : "it", nc > 1 ? '\n' : ' ', cmd);
		free(list);
		free(cmd);
	}
	free(c);
}

static int
cmd_delete(char **args, int n)
{
	struct job *j = xmalloc(n * sizeof(*j)), *p;
	struct record r;
	int i, nj = 0;

	for (i = 0; i < n; i++) {
		if (installed(args[i], &r, 1) < 0)
			return 1;
		if (!strcmp(r.m.name, SELF) && !opt['f']) {
			warn("pkg is needed to install packages; type `pkg delete -f pkg' to remove it");
			return 1;
		}
		if (BASE(r.m.name) && !opt['f']) {
			warn("%s is part of the system; type `pkg delete -f %s' to remove it",
				r.m.name, r.m.name);
			return 1;
		}
		if ((p = addjob(j, &nj, args[i], REMOVE)))
			setold(p, &r);
		freerecord(&r);
	}
	if (!opt['f'] && stillneeded(j, nj))
		return 1;
	order(j, nj, 1);
	i = run(j, nj, 0, "Proceed with deinstalling packages?", 0);
	if (i == 0 && !opt['n'])
		unneeded(j, nj);
	return i;
}

static int
cmd_add(char **args, int n)
{
	int i, bad = 0;

	ignore_needs(opt['f']);
	for (i = 0; i < n; i++)
		bad |= install_file(args[i], args[i], NULL, NULL, "", opt['f']) < 0;
	showmessages();
	return bad;
}

static void
row(const char *label, const char *value)
{
	if (value)
		say("%-15s: %s\n", label, value);
}

/* +PKG's keys that info shows, and how, in its order */
static const char *const fields[] = {
	"origin", "Origin", "abi", "Architecture", "prefix", "Prefix", "licenses", "Licenses",
	"maintainer", "Maintainer", "www", "WWW", "comment", "Comment", "shell", "Shells",
	"needs", "Needs", NULL
};

/* The installed packages that need name, with spaces between them: NULL if none does */
static char *
neededby(const char *name)
{
	struct record r;
	char **names, **v, *out = NULL, *t;
	int i, k, n = listinstalled(&names);

	for (i = 0; i < n; i++) {
		if (strcmp(names[i], name) && readhead(names[i], &r) == 0) {
			v = metaneeds(&r.m);
			for (k = 0; v[k] && strcmp(v[k], name); k++)
				;
			if (v[k]) {
				t = xsprintf("%s%s%s", out ? out : "", out ? " " : "", names[i]);
				free(out);
				out = t;
			}
			freev(v);
			freerecord(&r);
		}
		free(names[i]);
	}
	free(names);
	return out;
}

/* key's lines, under label */
static void
showlines(struct meta *m, const char *key, const char *label)
{
	char **v = metavalues(m, key);
	int k;

	if (v[0])
		say("%-15s:\n", label);
	for (k = 0; v[k]; k++)
		say("%s\n", v[k]);
	freev(v);
}

static void
showmeta(struct meta *m, struct record *r)
{
	char d[21], **v;
	int i, k;

	say("%s-%s\n", m->name, m->version);
	row("Name", m->name);
	row("Version", m->version);
	if (r) {
		datestr(r->installed, d);
		row("Installed on", d);
	}
	for (i = 0; fields[i]; i += 2)
		if (!strcmp(fields[i], "abi"))
			row(fields[i + 1], m->abi);
		else if (!strcmp(fields[i], "comment"))
			row(fields[i + 1], m->comment);
		else {
			v = metavalues(m, fields[i]);
			for (k = 0; v[k]; k++)
				row(k ? "" : fields[i + 1], v[k]);
			freev(v);
		}
	if (r) {
		char *by = neededby(m->name);

		row("Needed by", by);
		free(by);
		row(r->server ? "Repository" : "Installed from", r->server ? r->server : r->from);
	}
	row("Flat size", size_str(m->flatsize));
	showlines(m, "desc", "Description");
	showlines(m, "message", "Message");
}

/*
 * For info of a package that is not installed: what the first repository that has it
 * says of it, from the lists pkg has, and how to install it.
 */
static void
available(const char *name)
{
	static struct index ix;
	static int loaded;
	struct avail *a;
	char *down;

	if (!validname(name))
		return;
	if (!loaded)
		loaded = loadindex(&ix) < 0 ? -1 : 1;
	if (loaded < 0 || !(a = findavail(&ix, name, NULL)))
		return;
	say("%s-%s: %s\n", a->m.name, a->m.version, a->m.comment);
	if (filepath(a->s->url))
		say("The %s repository has it (%s installed).\n", a->s->name,
			size_str(a->m.flatsize));
	else {
		down = xstrdup(size_str(a->size));
		say("The %s repository has it (%s to download, %s installed).\n", a->s->name,
			down, size_str(a->m.flatsize));
		free(down);
	}
	say("To install it, type `pkg install %s'.\n", a->m.name);
}

static int
cmd_info(char **args, int n)
{
	struct record r;
	struct meta m;
	char **names;
	int i, k, bad = 0;

	if (opt['F']) {
		if (package_meta(args[0], &m) < 0)
			return 1;
		showmeta(&m, NULL);
		freemeta(&m);
		return 0;
	}
	if (!n || opt['a']) {
		n = listinstalled(&names);
		for (i = 0; i < n; i++)
			if (readhead(names[i], &r) == 0) {
				listrow(r.m.name, r.m.version, r.m.comment);
				freerecord(&r);
			}
		freev(names);
		return 0;
	}
	for (i = 0; i < n; i++) {
		if (opt['e']) {
			if (validname(args[i]) && readhead(args[i], &r) == 0)
				freerecord(&r);
			else
				bad = 1;
			continue;
		}
		if (installed(args[i], &r, !opt['l']) < 0) {
			bad = 1;
			available(args[i]);
			continue;
		}
		if (opt['l']) {
			say("%s-%s:\n", r.m.name, r.m.version);
			for (k = 0; k < r.n; k++)
				if (r.e[k].type != 'd')
					say("\t/%s\n", r.e[k].path);
		} else
			showmeta(&r.m, &r);
		freerecord(&r);
	}
	return bad;
}

/*
 * The packages with word in their name or comment (with -c, their comment), or without
 * it, all but the system's, which pkg install base and src install. The word may have
 * the ^ $ . and * of match().
 */
static int
cmd_search(const char *word)
{
	struct index ix;
	struct server *only;
	int i, hit, found = 0;

	if (loadindex(&ix) < 0 || onlyrepo(&ix, &only) < 0)
		return 1;
	for (i = 0; i < ix.n; i++) {
		struct avail *a = &ix.a[i];

		if ((only && a->s != only) || findavail(&ix, a->m.name, a->s) != a)
			continue;
		if (word)
			hit = (!opt['c'] && match(word, a->m.name)) || match(word, a->m.comment);
		else
			hit = !BASE(a->m.name) && !SRC(a->m.name);
		if (hit) {
			listrow(a->m.name, a->m.version, a->m.comment);
			found = 1;
		}
	}
	if (!found && word)
		warn("No packages matching '%s'", word);
	else if (!found)
		warn("no package lists; type `pkg update' to get them");
	return !found;
}

static int
cmd_version(void)
{
	struct index ix;
	char **names;
	int i, n;

	if (loadindex(&ix) < 0)
		return 1;
	n = listinstalled(&names);
	for (i = 0; i < n; i++) {
		struct record r;
		struct avail *a;
		char *nv;
		int c = '?', k, gone;

		if (readhead(names[i], &r) < 0)
			continue;
		if ((a = follows(&ix, &r, &gone)))
			c = (k = vercmp(r.m.version, a->m.version)) < 0 ? '<' : k ? '>' : '=';
		nv = xsprintf("%s-%s", r.m.name, r.m.version);
		if (!opt['v'])
			say("%-34s %c\n", nv, c);
		else if (c == '<')
			say("%-34s <   needs updating (remote has %s)\n", nv, a->m.version);
		else if (c == '>')
			say("%-34s >   succeeds remote (remote has %s)\n", nv, a->m.version);
		else if (c == '=')
			say("%-34s =   up-to-date with remote\n", nv);
		else
			say("%-34s ?   orphaned: %s\n", nv, r.m.name);
		free(nv);
		freerecord(&r);
	}
	return 0;
}

/* A path is taken as written, so it has to be whole: from /, without . or .. (which
   pkg can't follow without knowing which directories are symbolic links) */
/* Where the command name is along PATH, under root: NULL if it's nowhere there */
static char *
along(const char *name)
{
	const char *s = getenv("PATH"), *e;
	struct stat st;
	char *p, *full;

	for (; s && *s; s = *e ? e + 1 : e) {
		if (!(e = strchr(s, ':')))
			e = s + strlen(s);
		if (*s != '/')
			continue;
		p = xmalloc((e - s) + strlen(name) + 2);
		memcpy(p, s, e - s);
		p[e - s] = '/';
		strcpy(p + (e - s) + 1, name);
		full = xsprintf("%s%s", root, p);
		if (stat(full, &st) == 0 && S_ISREG(st.st_mode) && (st.st_mode & 0111)) {
			free(full);
			return p;
		}
		free(full);
		free(p);
	}
	return NULL;
}

static int
cmd_which(const char *arg)
{
	struct record r;
	char *path, *p, *who, *found = NULL;
	const char *s, *e;
	int ret = 0;

	if (!strchr(arg, '/')) {
		if (!(found = along(arg))) {
			say("%s was not found along PATH\n", arg);
			return 1;
		}
		arg = found;
	}
	if (*arg != '/')
		return mistake("which: the path must start with /");
	path = p = xmalloc(strlen(arg) + 1);
	for (s = arg; *s; s++)		/* without the first /, and any // */
		if (*s != '/' || (p > path && p[-1] != '/'))
			*p++ = *s;
	if (p > path && p[-1] == '/')
		p--;
	*p = 0;
	for (s = path; *s; s = *e ? e + 1 : e) {
		if (!(e = strchr(s, '/')))
			e = s + strlen(s);
		if ((e - s == 1 && s[0] == '.') || (e - s == 2 && s[0] == '.' && s[1] == '.'))
			return mistake("which: the path must have no . or .. in it");
	}
	if ((who = owner(path, 1)) && readhead(who, &r) == 0) {
		say("/%s was installed by package %s-%s\n", path, r.m.name, r.m.version);
		freerecord(&r);
	} else {
		say("/%s was not found in the database\n", path);
		ret = 1;
	}
	free(who);
	free(path);
	free(found);
	return ret;
}

static int
cmd_check(char **args, int n)
{
	char **names = args, *line;
	struct record r;
	int i, checked = 0, wrong = 0, bad = 0, all = !n || opt['a'];

	if (all)
		n = listinstalled(&names);
	for (i = 0; i < n; i++) {
		line = xsprintf("[%d/%d] Checking %s", i + 1, n, names[i]);
		showstatus(line, 0L, 0L);
		if (all ? readrecord(names[i], &r) < 0 : installed(names[i], &r, 0) < 0)
			bad = 1;
		else {
			checked++;
			wrong += check_package(&r, line) < 0;
			freerecord(&r);
		}
		free(line);
	}
	if (checked && isatty(2)) {
		line = xsprintf(wrong ? "%d package%s checked, %d with problems.\n" :
			"%d package%s checked, no problems found.\n", checked,
			checked == 1 ? "" : "s", wrong);
		clearstatus();
		write(2, line, strlen(line));
		free(line);
	}
	clearstatus();
	checkadvice();
	return bad || wrong;
}

static int
cmd_help(const char *name)
{
	const struct command *c;

	if (!name) {
		usage(1);
		return 0;
	}
	for (c = commands; c < commands + NCOMMANDS; c++)
		if (!strcmp(c->name, name)) {
			say("usage: pkg %s %s\n\n%c%s.\n%s%s", c->name, c->args, c->what[0] - 32,
				c->what + 1, *c->help ? "\n" : "", c->help);
			return 0;
		}
	return mistake("%s: no such command; type `pkg help' for a list", name);
}

int
main(int argc, char **argv)
{
	const struct command *c;
	const char *cmd;
	char **args;
	int i, n, r = 0;

	signal(SIGPIPE, SIG_IGN);
	/* the directories and records pkg makes are 755 and 644, whatever the umask: on
	 * the install diskette's miniroot it is the kernel's, 026 */
	umask(022);
	for (i = 1; i < argc && argv[i][0] == '-'; i++)
		if (!strcmp(argv[i], "-v")) {
			say("%s\n", PKG_VERSION);
			return 0;
		} else if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help")) {
			usage(1);
			return 0;
		} else if (!strcmp(argv[i], "-r") && i + 1 < argc)
			root = argv[++i];
		else if (!strcmp(argv[i], "-r"))
			return mistake("-r needs a directory");
		else
			return mistake("%s: no such option; type `pkg help' for a list", argv[i]);
	if (i == argc) {
		usage(2);
		return 2;
	}
	cmd = argv[i++];
	for (c = commands; c < commands + NCOMMANDS && strcmp(c->name, cmd); c++)
		;
	if (c == commands + NCOMMANDS)
		return mistake("%s: no such command; type `pkg help' for a list", cmd);

	/* the command's options, then its arguments: every mistake is found first */
	for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
		const char *o = argv[i], *p;

		if (!strcmp(o, "--")) {
			i++;
			break;
		}
		while (*++o) {
			if (*o == ':' || !(p = strchr(c->opts, *o)))
				return badusage(c, "pkg %s has no -%c option", c->name, *o);
			opt[*o & 0177] = 1;
			if (p[1] == ':') {
				if (o[1])
					repo = o + 1;
				else if (i + 1 < argc)
					repo = argv[++i];
				else
					return badusage(c, "-%c needs a repository's name", *o);
				break;
			}
		}
	}
	args = argv + i;
	n = argc - i;
	if (n < c->min || (c->max >= 0 && n > c->max) || (opt['F'] && n != 1) ||
	    (opt['e'] && !n))
		return badusage(c, NULL);
	if (*root) {
		char *r2 = xstrdup(root);
		struct stat st;

		while (strlen(r2) > 1 && r2[strlen(r2) - 1] == '/')
			r2[strlen(r2) - 1] = 0;
		if (!strcmp(r2, "/"))
			r2[0] = 0;
		if (*r2 && (stat(r2, &st) < 0 || !S_ISDIR(st.st_mode)))
			return mistake("-r %s: not a directory", r2);
		root = r2;
	}

	if (c->locks) {
		if (lock() < 0)
			return 1;
		catch_signals();
		recover();
	}
	if (!strcmp(cmd, "add"))
		r = cmd_add(args, n);
	else if (!strcmp(cmd, "check"))
		r = cmd_check(args, n);
	else if (!strcmp(cmd, "delete") || !strcmp(cmd, "remove"))
		r = cmd_delete(args, n);
	else if (!strcmp(cmd, "help"))
		r = cmd_help(n ? args[0] : NULL);
	else if (!strcmp(cmd, "info"))
		r = cmd_info(args, n);
	else if (!strcmp(cmd, "install"))
		r = cmd_install(args, n);
	else if (!strcmp(cmd, "search"))
		r = cmd_search(n ? args[0] : NULL);
	else if (!strcmp(cmd, "update"))
		r = update(opt['f']) < 0;
	else if (!strcmp(cmd, "upgrade"))
		r = cmd_upgrade(args, n);
	else if (!strcmp(cmd, "version"))
		r = cmd_version();
	else if (!strcmp(cmd, "which"))
		r = cmd_which(args[0]);
	if (c->locks)
		unlock();
	return r;
}

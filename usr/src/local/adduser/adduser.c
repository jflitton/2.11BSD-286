/*
 * adduser [name]: add a user to the system, asking for what it needs.
 *
 * This port's own program (README.286).  2.11BSD has adduser(8)
 * only as a manual page that says how to add a user by hand.  This
 * program does those steps with upstream's tools.  It asks for the
 * login name (unless given), the full name, the group, other groups,
 * the shell, the home directory and the uid.  For each it offers what
 * most users would have: staff, no other groups, tcsh, /home/name, and
 * the lowest unused uid from 100 up.  Then it runs chpass -a to add the
 * entry, so that the password file is locked and its database rebuilt
 * as vipw and passwd do.  It adds the user to the other groups' lists
 * of members in /etc/group; su lets only the members of group 0, wheel,
 * become root, and /etc/sudoers lets them use sudo.  adduser says so
 * before it asks for the other groups.  It makes the home directory,
 * with copies of the files in /usr/skel, all owned by the new user.
 * Last it runs passwd to set the password.  The entry is added with the
 * password "*", which nothing matches, so the account cannot be used
 * until passwd gives it a password.
 */
#include <sys/param.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <sys/dir.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <unistd.h>
#include <pwd.h>
#include <grp.h>
#include <utmp.h>

#define	SKEL		"/usr/skel"
#define	CHPASS		"/bin/chpass"
#define	PASSWD		"/bin/passwd"
#define	GROUP		"/etc/group"
#define	GROUPTMP	"/etc/group.tmp"
#define	FIRSTUID	100

static char	*ask(char *, char *);
static int	 badname(char *);
static int	 groupnames(char *, char **);
static int	 addgroups(char *, char **, int);
static int	 knownshell(char *);
static int	 makedirs(char *);
static int	 copyskel(char *, int, int);
static int	 run(char *, char *, char *, char *);

int
main(int argc, char **argv)
{
	struct group *gr;
	struct stat st;
	char *name, *gecos, *group, *shell, *home, *p;
	char *others[NGROUPS];
	char line[400], dflt[MAXPATHLEN];
	int uid, gid, i, nothers, bad = 0;

	if (getuid() != 0) {
		fprintf(stderr, "adduser: only root can add users\n");
		exit(1);
	}
	if (argc > 2) {
		fprintf(stderr, "usage: adduser [name]\n");
		exit(1);
	}
	(void)umask(022);

	printf("Press Enter to take the answer in brackets.\n");
	for (name = argc == 2 ? argv[1] : NULL;; name = NULL) {
		if (name == NULL)
			name = ask("Login name", NULL);
		if (badname(name))
			fprintf(stderr, "Please use 1 to %d lower-case letters, "
			    "digits, _ and -, with a letter first.\n",
			    UT_NAMESIZE);
		else if (getpwnam(name) != NULL)
			fprintf(stderr, "adduser: %s: already a user\n", name);
		else
			break;
	}
	for (;;) {
		gecos = ask("Full name", "");
		if (strpbrk(gecos, ":,") == NULL)
			break;
		fprintf(stderr, "Please leave : and , out of the full name.\n");
	}
	for (;;) {
		group = ask("Group", "staff");
		gr = isdigit(*group) ? getgrgid(atoi(group)) : getgrnam(group);
		if (gr != NULL)
			break;
		fprintf(stderr, "adduser: %s: no such group\n", group);
	}
	gid = gr->gr_gid;
	printf("Members of group wheel can run commands as root "
	    "with su or sudo.\n");
	while ((nothers = groupnames(ask("Other groups", ""), others)) < 0)
		;
	for (;;) {
		shell = ask("Shell", "/bin/tcsh");
		if (knownshell(shell))
			break;
		fprintf(stderr, "adduser: %s: not in /etc/shells\n", shell);
	}
	(void)sprintf(dflt, "/home/%s", name);
	for (;;) {
		home = ask("Home directory", dflt);
		if (*home != '/' || strchr(home, ':') != NULL)
			fprintf(stderr, "Please type a full path name, such as "
			    "%s, with no : in it.\n", dflt);
		else if (stat(home, &st) == 0)
			fprintf(stderr, "adduser: %s: already exists\n", home);
		else
			break;
	}
	for (uid = FIRSTUID; getpwuid(uid) != NULL; uid++)
		;
	(void)sprintf(dflt, "%d", uid);
	for (;;) {
		p = ask("Uid", dflt);
		for (i = 0; isdigit(p[i]); i++)
			;
		uid = atoi(p);
		if (i == 0 || p[i] != '\0' || i > 5 || atol(p) > 32767)
			fprintf(stderr, "Please type a number from 0 to "
			    "32767.\n");
		else if (getpwuid(uid) != NULL)
			fprintf(stderr, "adduser: uid %d already belongs to %s\n", uid,
			    getpwuid(uid)->pw_name);
		else
			break;
	}

	(void)sprintf(line, "%s:*:%d:%d::0:0:%s:%s:%s", name, uid, gid,
	    gecos, home, shell);
	printf("\nPassword file entry:\n%s\n", line);
	if (nothers > 0) {
		printf("Also in groups:");
		for (i = 0; i < nothers; i++)
			printf(" %s", others[i]);
		printf("\n");
	}
	p = ask("Add this user", "y");
	if (*p != 'y' && *p != 'Y') {
		printf("Not added.\n");
		exit(1);
	}

	/*
	 * chpass, like vipw and passwd, returns once it has written the
	 * new master.passwd.  It leaves a process of its own to rebuild
	 * the database.  The user is in the database when that is done.
	 */
	if (run(CHPASS, "chpass", "-a", line) != 0) {
		fprintf(stderr, "adduser: chpass failed, %s not added\n", name);
		exit(1);
	}
	for (i = 0; getpwnam(name) == NULL; i++) {
		if (i == 30) {
			fprintf(stderr, "adduser: %s: not in the password "
			    "database\n", name);
			exit(1);
		}
		sleep(1);
	}
	if (nothers > 0 && addgroups(name, others, nothers) != 0) {
		fprintf(stderr, "adduser: %s not added to the other groups; "
		    "edit %s to do it\n", name, GROUP);
		bad = 1;
	}

	if (makedirs(home) || chown(home, uid, gid) < 0) {
		fprintf(stderr, "adduser: %s: %s\n", home, strerror(errno));
		exit(1);
	}
	if (copyskel(home, uid, gid))
		exit(1);
	printf("Added %s, uid %d, in %s.\n", name, uid, home);

	if (run(PASSWD, "passwd", name, NULL) != 0) {
		fprintf(stderr, "adduser: %s has no password; type `passwd "
		    "%s' to set one\n", name, name);
		exit(1);
	}
	exit(bad);
}

/*
 * Ask for a value.  Offer DFLT, if there is one; an empty answer takes
 * it.  Return the answer in a newly allocated buffer.
 */
static char *
ask(char *prompt, char *dflt)
{
	char buf[200], *p;

	for (;;) {
		if (dflt != NULL && *dflt != '\0')
			printf("%s [%s]: ", prompt, dflt);
		else
			printf("%s: ", prompt);
		(void)fflush(stdout);
		if (fgets(buf, sizeof buf, stdin) == NULL) {
			printf("\n");
			exit(1);
		}
		if ((p = strchr(buf, '\n')) != NULL)
			*p = '\0';
		if (buf[0] == '\0' && dflt != NULL)
			p = strdup(dflt);
		else if (buf[0] == '\0')
			continue;
		else
			p = strdup(buf);
		if (p == NULL) {
			fprintf(stderr, "adduser: out of memory\n");
			exit(1);
		}
		return (p);
	}
}

static int
badname(char *name)
{
	char *p;

	if (strlen(name) > UT_NAMESIZE || !islower(*name))
		return (1);
	for (p = name; *p; p++)
		if (!islower(*p) && !isdigit(*p) && *p != '_' && *p != '-')
			return (1);
	return (0);
}

/*
 * Put in NAMES the groups in LIST, names or numbers separated by spaces
 * or commas, each once, by its name in /etc/group.  Return how many, or
 * -1, having said why, if one is not a group or there are too many for
 * login to give a user with its own group.
 */
static int
groupnames(char *list, char **names)
{
	struct group *gr;
	char *p;
	int n = 0, i;

	for (p = strtok(list, " ,\t"); p != NULL; p = strtok(NULL, " ,\t")) {
		gr = isdigit(*p) ? getgrgid(atoi(p)) : getgrnam(p);
		if (gr == NULL) {
			fprintf(stderr, "adduser: %s: no such group\n", p);
			return (-1);
		}
		for (i = 0; i < n; i++)
			if (strcmp(names[i], gr->gr_name) == 0)
				break;
		if (i < n)
			continue;
		if (n == NGROUPS - 1) {
			fprintf(stderr, "adduser: too many groups (%d at most)\n",
			    NGROUPS - 1);
			return (-1);
		}
		if ((names[n++] = strdup(gr->gr_name)) == NULL) {
			fprintf(stderr, "adduser: out of memory\n");
			exit(1);
		}
	}
	return (n);
}

/*
 * Add NAME to the members of the N groups in GROUPS.  /etc/group is
 * written anew as /etc/group.tmp, which is then renamed.  The new file
 * is made only if it is not there already, so that two of these do not
 * change /etc/group at once.  Return 0, or -1 having said why.
 */
static int
addgroups(char *name, char **groups, int n)
{
	FILE *in, *out;
	char buf[1024], *p;
	int fd, i, len, colons, done = 0;

	if ((fd = open(GROUPTMP, O_WRONLY|O_CREAT|O_EXCL, 0644)) < 0) {
		fprintf(stderr, "adduser: %s: %s\n", GROUPTMP, strerror(errno));
		return (-1);
	}
	if ((out = fdopen(fd, "w")) == NULL) {
		fprintf(stderr, "adduser: %s: %s\n", GROUPTMP, strerror(errno));
		(void)close(fd);
		(void)unlink(GROUPTMP);
		return (-1);
	}
	if ((in = fopen(GROUP, "r")) == NULL) {
		fprintf(stderr, "adduser: %s: %s\n", GROUP, strerror(errno));
		(void)fclose(out);
		(void)unlink(GROUPTMP);
		return (-1);
	}
	while (fgets(buf, sizeof buf, in) != NULL) {
		if ((p = strchr(buf, '\n')) == NULL) {
			fprintf(stderr, "adduser: %s: line too long\n",
			    GROUP);
			goto fail;
		}
		*p = '\0';
		for (colons = 0, p = buf; *p; p++)
			if (*p == ':')
				colons++;
		for (i = 0; i < n; i++) {
			len = strlen(groups[i]);
			if (strncmp(buf, groups[i], len) == 0 && buf[len] == ':')
				break;
		}
		/* name:password:gid:members, the members separated by commas */
		if (i < n && colons == 3) {
			fprintf(out, "%s%s%s\n", buf, p[-1] == ':' ? "" : ",",
			    name);
			done++;
		} else
			fprintf(out, "%s\n", buf);
	}
	if (ferror(in) || ferror(out)) {
		fprintf(stderr, "adduser: %s: %s\n", GROUP, strerror(errno));
		goto fail;
	}
	if (done < n) {
		fprintf(stderr, "adduser: %s: bad group line (not "
		    "name:password:gid:members)\n", GROUP);
		goto fail;
	}
	(void)fclose(in);
	if (fclose(out) == EOF || rename(GROUPTMP, GROUP) < 0) {
		fprintf(stderr, "adduser: %s: %s\n", GROUP, strerror(errno));
		(void)unlink(GROUPTMP);
		return (-1);
	}
	return (0);
fail:
	(void)fclose(in);
	(void)fclose(out);
	(void)unlink(GROUPTMP);
	return (-1);
}

/* Is SHELL listed in /etc/shells, which chsh and ftpd check? */
static int
knownshell(char *shell)
{
	char *p;

	setusershell();
	while ((p = getusershell()) != NULL)
		if (strcmp(p, shell) == 0)
			break;
	endusershell();
	return (p != NULL);
}

/* Make the directory PATH, and any missing directories above it. */
static int
makedirs(char *path)
{
	char *p;

	for (p = path + 1; (p = strchr(p, '/')) != NULL; p++) {
		*p = '\0';
		if (mkdir(path, 0755) < 0 && errno != EEXIST) {
			*p = '/';
			return (-1);
		}
		*p = '/';
	}
	return (mkdir(path, 0755));
}

/* Copy each file in /usr/skel to HOME, owned by the user. */
static int
copyskel(char *home, int uid, int gid)
{
	DIR *dirp;
	struct direct *dp;
	char from[MAXPATHLEN], to[MAXPATHLEN], buf[512];
	int in, out, n;

	if ((dirp = opendir(SKEL)) == NULL)
		return (0);
	while ((dp = readdir(dirp)) != NULL) {
		if (strcmp(dp->d_name, ".") == 0 || strcmp(dp->d_name, "..") == 0)
			continue;
		(void)sprintf(from, "%s/%s", SKEL, dp->d_name);
		(void)sprintf(to, "%s/%s", home, dp->d_name);
		if ((in = open(from, O_RDONLY)) < 0)
			continue;
		if ((out = open(to, O_WRONLY|O_CREAT|O_EXCL, 0644)) < 0) {
			fprintf(stderr, "adduser: %s: %s\n", to, strerror(errno));
			(void)close(in);
			continue;
		}
		while ((n = read(in, buf, sizeof buf)) > 0)
			if (write(out, buf, n) != n) {
				fprintf(stderr, "adduser: %s: %s\n", to,
				    strerror(errno));
				break;
			}
		(void)close(in);
		(void)close(out);
		(void)chown(to, uid, gid);
	}
	closedir(dirp);
	return (0);
}

/* Run PATH with up to two arguments.  Return its exit status, or -1. */
static int
run(char *path, char *arg0, char *arg1, char *arg2)
{
	int pid, w, status;

	(void)fflush(stdout);
	if ((pid = fork()) < 0) {
		fprintf(stderr, "adduser: fork: %s\n", strerror(errno));
		return (-1);
	}
	if (pid == 0) {
		execl(path, arg0, arg1, arg2, (char *)NULL);
		fprintf(stderr, "adduser: %s: %s\n", path, strerror(errno));
		_exit(127);
	}
	while ((w = wait(&status)) != pid && w != -1)
		;
	if (w == -1 || (status & 0377) != 0)
		return (-1);
	return (status >> 8 & 0377);
}

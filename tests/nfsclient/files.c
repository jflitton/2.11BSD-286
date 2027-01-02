/*
 * files: do things with files in the directory given, and print what came
 * of each.  The suite runs this in a directory on the disk and in one that
 * is mounted from an NFS server, and the output must be the same.
 */
#include <sys/param.h>
#include <sys/dir.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>

extern	int errno;
char	*malloc();
long	lseek(), random(), atol();

char	buf[4096], want[4096];

/* Print what a system call returned, and errno if that is -1. */
say(what, r)
	char *what;
	int r;
{
	if (r == -1)
		printf("%s: %s\n", what, strerror(errno));
	else
		printf("%s: %d\n", what, r);
	fflush(stdout);
	return (r);
}

/* Print a file's attributes, without those that differ by nature. */
look(name)
	char *name;
{
	struct stat st;
	char what[80];

	sprintf(what, "lstat %.60s", name);
	if (lstat(name, &st) < 0) {
		say(what, -1);
		return;
	}
	if ((st.st_mode & S_IFMT) == S_IFLNK)
		st.st_mode |= 0777;	/* nobody looks at these */
	printf("%s: mode %o links %d uid %d gid %d size %ld\n", what,
	    st.st_mode, st.st_nlink, st.st_uid, st.st_gid,
	    (st.st_mode & S_IFMT) == S_IFDIR ? 0L : st.st_size);
}

put(name, text)
	char *name, *text;
{
	int fd;

	if ((fd = open(name, O_WRONLY|O_CREAT|O_TRUNC, 0644)) < 0)
		return (say(name, -1));
	if (write(fd, text, strlen(text)) != strlen(text))
		say("write", -1);
	if (close(fd))
		say("close", -1);
	return (0);
}

get(name)
	char *name;
{
	int fd, n;

	if ((fd = open(name, O_RDONLY, 0)) < 0) {
		say(name, -1);
		return;
	}
	n = read(fd, buf, 200);
	if (n < 0)
		say("read", -1);
	else
		printf("%s has %d: %.*s\n", name, n, n, buf);
	close(fd);
}

/* The names in a directory, sorted */
cmp(a, b)
	char **a, **b;
{
	return (strcmp(*a, *b));
}

list(name)
	char *name;
{
	static char *names[40];
	DIR *d;
	struct direct *e;
	int n = 0, i;

	if ((d = opendir(name)) == NULL) {
		say(name, -1);
		return;
	}
	while (e = readdir(d))
		if (n < 40)
			names[n++] = strcpy(malloc(e->d_namlen + 1), e->d_name);
	closedir(d);
	qsort(names, n, sizeof (names[0]), cmp);
	printf("%s:", name);
	for (i = 0; i < n; i++) {
		printf(" %s", names[i]);
		free(names[i]);
	}
	printf("\n");
}

basics()
{
	int fd;
	struct stat st, st2;
	struct timeval tv[2];

	put("a", "the first file\n");
	get("a");
	look("a");
	say("open missing", open("none", O_RDONLY, 0));
	say("open missing/x", open("none/x", O_RDONLY, 0));
	say("open a/x", open("a/x", O_RDONLY, 0));
	say("open O_EXCL", open("a", O_RDWR|O_CREAT|O_EXCL, 0600));
	say("mkdir over a", mkdir("a", 0755));
	umask(027);
	say("close", close(open("masked", O_WRONLY|O_CREAT, 0666)));
	look("masked");
	umask(022);
	say("chmod", chmod("a", 04751));
	look("a");
	say("chown", chown("a", 100, 31));
	look("a");
	say("chmod", chmod("a", 0644));
	tv[0].tv_sec = 100000000L;
	tv[1].tv_sec = 200000000L;
	tv[0].tv_usec = tv[1].tv_usec = 0;
	say("utimes", utimes("a", tv));
	stat("a", &st);
	printf("times %ld %ld\n", st.st_atime, st.st_mtime);
	say("truncate", truncate("a", 9L));
	get("a");
	look("a");
	say("truncate", truncate("a", 12L));
	look("a");
	fd = open("a", O_RDWR, 0);
	lseek(fd, 9L, 0);
	printf("read %d:", read(fd, buf, 10));
	printf(" %d %d %d\n", buf[0], buf[1], buf[2]);
	close(fd);
	stat("a", &st);
	stat(".", &st2);
	printf("same device %d, another number %d\n", st.st_dev == st2.st_dev,
	    st.st_ino != st2.st_ino);
	say("read a directory for writing", open(".", O_RDWR, 0));
	say("unlink", unlink("masked"));
	say("unlink again", unlink("masked"));
	list(".");
}

names()
{
	char name[80], path[200];
	struct stat st, st2;
	int i;

	for (i = 0; i < 64; i++)
		name[i] = 'a' + i % 26;
	name[63] = '\0';
	put(name, "63 characters\n");
	get(name);
	name[63] = 'z';
	name[64] = '\0';
	say("64 characters", open(name, O_WRONLY|O_CREAT, 0644));
	name[63] = '\0';
	say("unlink", unlink(name));

	say("link", link("a", "b"));
	look("b");
	stat("a", &st);
	stat("b", &st2);
	printf("one file %d\n", st.st_ino == st2.st_ino);
	say("link over", link("a", "b"));
	say("rename to its own link", rename("a", "b"));
	list(".");
	say("rename", rename("b", "c"));
	list(".");
	look("c");
	put("d", "d's text\n");
	say("rename over", rename("d", "c"));
	get("c");
	look("a");
	say("rename missing", rename("none", "c"));
	say("rename onto itself", rename("c", "c"));
	get("c");

	say("symlink", symlink("c", "s"));
	look("s");
	get("s");
	i = readlink("s", path, sizeof (path));
	printf("readlink %d %.*s\n", i, i, path);
	say("symlink", symlink("nowhere/at/all", "s2"));
	get("s2");
	say("open O_CREAT through it", open("s2", O_WRONLY|O_CREAT, 0644));
	say("symlink", symlink("loop", "loop"));
	get("loop");
	say("readlink a", readlink("a", path, sizeof (path)));
	/* the longest that a link on a server can name */
	memset(buf, 'x', sizeof (buf));
	buf[255] = '\0';
	say("symlink to 255 characters", symlink(buf, "long"));
	say("readlink", readlink("long", want, sizeof (want)));
	unlink("long");
	unlink("s");
	unlink("s2");
	unlink("loop");
}

dirs()
{
	char cwd[200], cwd2[200];
	struct stat st;

	say("mkdir", mkdir("dir", 0775));
	look("dir");
	say("mkdir", mkdir("dir/sub", 0700));
	look("dir");
	put("dir/f", "in dir\n");
	say("symlink", symlink("../a", "dir/up"));
	get("dir/up");
	get("dir/../c");
	get("dir/sub/../f");
	list("dir");
	say("rmdir not empty", rmdir("dir"));
	say("rmdir a file", rmdir("dir/f"));
	say("rename over a directory", rename("a", "dir"));
	say("rename a directory over a file", rename("dir", "a"));
	say("rename into itself", rename("dir", "dir/sub/x"));
	say("mkdir", mkdir("dir2", 0755));
	say("rename", rename("dir/sub", "dir2/sub"));
	list("dir");
	list("dir2");
	look("dir");
	look("dir2");
	getwd(cwd);
	say("chdir", chdir("dir2/sub"));
	getwd(cwd2);
	printf("getwd ends in %s\n", cwd2 + strlen(cwd));
	list("..");
	list("../../dir");
	say("rmdir . ", rmdir("."));
	say("chdir", chdir("../.."));
	getwd(cwd2);
	printf("back %d\n", strcmp(cwd, cwd2));
	say("rename", rename("dir/f", "dir2/g"));
	get("dir2/g");
	say("unlink", unlink("dir2/g"));
	say("rmdir", rmdir("dir2/sub"));
	say("rmdir", rmdir("dir2"));
	say("unlink", unlink("dir/up"));
	say("rmdir", rmdir("dir"));
	stat(".", &st);
	printf("links %d\n", st.st_nlink);
	list(".");
}

/* Write and read at random, and keep what should be there on the disk. */
data(shadow)
	char *shadow;
{
	int fd, fs, i, n, bad = 0;
	long off, size = 0;
	struct stat st;

	srandom(1);
	fd = open("data", O_RDWR|O_CREAT|O_TRUNC, 0644);
	fs = open(shadow, O_RDWR|O_CREAT|O_TRUNC, 0600);
	for (i = 0; i < 400; i++) {
		off = random() % 60000L;
		n = random() % sizeof (buf) + 1;
		if (random() % 3)
			n = n % 200 + 1;
		lseek(fd, off, 0);
		lseek(fs, off, 0);
		if (random() & 1) {
			memset(buf, 'a' + i % 26, n);
			if (write(fd, buf, n) != n || write(fs, buf, n) != n)
				say("write", -1);
			if (off + n > size)
				size = off + n;
		} else {
			n = read(fd, buf, n);
			if (read(fs, want, n < 0 ? 0 : n) != n ||
			    bcmp(buf, want, n)) {
				if (bad++ < 5)
					printf("%d: %d at %ld differ\n", i, n,
					    off);
			}
		}
		if (i % 50 == 49) {
			fstat(fd, &st);
			if (st.st_size != size)
				printf("%d: size %ld, not %ld\n", i,
				    st.st_size, size);
		}
		if (i == 200) {
			say("ftruncate", ftruncate(fd, 30000L));
			ftruncate(fs, 30000L);
			size = 30000;
		}
	}
	say("fsync", fsync(fd));
	say("close", close(fd));
	fd = open("data", O_RDONLY, 0);
	lseek(fs, 0L, 0);
	off = 0;
	while ((n = read(fd, buf, 1000)) > 0) {
		if (read(fs, want, 1000) != n || bcmp(buf, want, n))
			printf("differ at %ld\n", off);
		off += n;
	}
	printf("%ld bytes, %d differed\n", off, bad);
	close(fd);
	close(fs);
	unlink(shadow);

	/* append, from two places */
	put("log", "");
	fd = open("log", O_WRONLY|O_APPEND, 0);
	fs = open("log", O_WRONLY|O_APPEND, 0);
	for (i = 0; i < 5; i++) {
		sprintf(buf, "one %d\n", i);
		write(fd, buf, strlen(buf));
		sprintf(buf, "two %d\n", i);
		write(fs, buf, strlen(buf));
	}
	close(fd);
	close(fs);
	get("log");

	/* a hole */
	fd = open("hole", O_RDWR|O_CREAT, 0644);
	lseek(fd, 20000L, 0);
	write(fd, "end", 3);
	lseek(fd, 5000L, 0);
	n = read(fd, buf, sizeof (buf));
	for (i = 0; i < n && buf[i] == 0; i++)
		;
	printf("hole: read %d, %d of them 0\n", n, i);
	lseek(fd, 10000L, 0);
	write(fd, "middle", 6);
	lseek(fd, 9998L, 0);
	n = read(fd, buf, 10);
	printf("%d: %d %d %.6s %d %d\n", n, buf[0], buf[1], buf + 2, buf[8],
	    buf[9]);
	close(fd);
	look("hole");

	/* the longest file */
	fd = open("long", O_RDWR|O_CREAT, 0644);
	lseek(fd, 0x7ffffffeL, 0);
	say("write the last byte there is", write(fd, "x", 1));
	say("write after that", write(fd, "x", 1));
	close(fd);
	fd = open("long", O_RDWR|O_APPEND, 0);
	say("append", write(fd, "x", 1));
	look("long");
	lseek(fd, 0x7ffffffaL, 0);
	say("read its end", read(fd, buf, 10));
	say("read after that", read(fd, buf, 10));
	close(fd);
	say("unlink", unlink("long"));
}

/* A file of 3 GB, which only another machine can have (liar.py) */
big()
{
	int fd;

	look("big");
	fd = open("big", O_WRONLY|O_APPEND, 0);
	say("append", write(fd, "x", 1));
	close(fd);
	fd = open("big", O_RDWR, 0);
	say("read", read(fd, buf, 10));
	lseek(fd, 1000L, 0);
	say("write", write(fd, "x", 1));
	say("fsync", fsync(fd));
	lseek(fd, 0x7fffdffaL, 0);
	say("read up to 2 GB", read(fd, buf, 6));
	say("read", read(fd, buf, 10));
	lseek(fd, 0x7fffffffL, 0);
	say("read", read(fd, buf, 10));
	close(fd);
	/* more than a request to the server has room for */
	memset(buf, 'x', sizeof (buf));
	buf[1030] = '\0';
	say("symlink to 1030 characters", symlink(buf, "long"));
}

/* A file that is removed, or renamed over, while it is open */
removed()
{
	int fd, fd2, n;
	struct stat st;

	put("open", "still here\n");
	fd = open("open", O_RDWR, 0);
	say("unlink", unlink("open"));
	say("open", open("open", O_RDONLY, 0));
	n = read(fd, buf, 100);
	printf("%d: %.*s", n, n, buf);
	lseek(fd, 0L, 2);
	say("write", write(fd, "and more\n", 9));
	lseek(fd, 0L, 0);
	n = read(fd, buf, 100);
	printf("%d: %.*s", n, n, buf);
	put("open", "another\n");
	get("open");
	lseek(fd, 0L, 0);
	n = read(fd, buf, 100);
	printf("%d: %.*s", n, n, buf);

	fd2 = open("open", O_RDWR, 0);
	put("new", "renamed over it\n");
	say("rename over", rename("new", "open"));
	get("open");
	n = read(fd2, buf, 100);
	printf("%d: %.*s", n, n, buf);
	fstat(fd2, &st);
	printf("size %ld\n", st.st_size);
	close(fd);
	close(fd2);
	list(".");
	say("unlink", unlink("open"));
}

many()
{
	char name[40];
	int i, n, removed, late;
	DIR *d;
	struct direct *e;
	static char seen[300];
	long where = 0;

	say("mkdir", mkdir("many", 0755));
	for (i = 0; i < 300; i++) {
		sprintf(name, "many/file.number.%d", i);
		if ((n = open(name, O_WRONLY|O_CREAT, 0644)) < 0)
			say(name, -1);
		close(n);
	}
	d = opendir("many");
	n = 0;
	while (e = readdir(d)) {
		if (sscanf(e->d_name, "file.number.%d", &i) == 1)
			seen[i]++;
		if (++n == 150)
			where = telldir(d);
	}
	late = 0;
	seekdir(d, where);
	while (readdir(d))
		late++;
	closedir(d);
	for (i = 0; i < 300 && seen[i] == 1; i++)
		;
	printf("%d names, each once: %d, %d after the 150th\n", n, i, late);

	/* remove them while reading the directory, as rm -r does */
	d = opendir("many");
	removed = 0;
	while (e = readdir(d)) {
		if (e->d_name[0] == '.')
			continue;
		sprintf(name, "many/%s", e->d_name);
		if (unlink(name) == 0)
			removed++;
	}
	closedir(d);
	printf("removed %d\n", removed);
	list("many");
	say("rmdir", rmdir("many"));
}

/* What another user may do.  Root made all this. */
other()
{
	static int groups[1] = { 31 }, wheel[1] = { 0 }, group8[1] = { 8 };
	int pid;
	union wait w;

	put("private", "root's\n");
	chmod("private", 0600);
	put("grp", "for group 31\n");
	chown("grp", 0, 31);
	chmod("grp", 0640);
	mkdir("closed", 0700);
	put("closed/x", "x\n");
	mkdir("drop", 0777);
	chmod("drop", 0777);
	mkdir("sticky", 0777);
	chmod("sticky", 01777);
	put("sticky/roots", "r\n");
	put("script", "#!/bin/sh\necho ran with $1\n");
	chmod("script", 0755);
	fflush(stdout);
	/* what root may do with a directory must not be remembered for others */
	if ((pid = fork()) == 0) {
		setgroups(1, wheel);
		setgid(0);
		say("access by root", access("closed/x", R_OK));
		say("again", access("closed/x", R_OK));
		if (fork() == 0) {
			setgroups(1, group8);
			setgid(8);
			setuid(1);
			say("access by user 1 of group 8",
			    access("closed/x", F_OK));
			_exit(0);
		}
		wait((union wait *)0);
		_exit(0);
	}
	while (wait(&w) != pid)
		;
	if ((pid = fork()) == 0) {
		setgroups(1, groups);
		setgid(31);
		setuid(100);
		get("private");
		get("grp");
		say("write to grp", open("grp", O_WRONLY, 0));
		get("closed/x");
		say("chdir closed", chdir("closed"));
		say("create", open("mine", O_WRONLY|O_CREAT, 0644));
		put("drop/mine", "mine\n");
		look("drop/mine");
		say("chmod", chmod("drop/mine", 0600));
		say("chmod root's", chmod("grp", 0666));
		say("chown", chown("drop/mine", 0, 0));
		say("unlink root's", unlink("grp"));
		say("unlink in a sticky directory", unlink("sticky/roots"));
		say("access r", access("grp", R_OK));
		say("access w", access("grp", W_OK));
		say("access x", access("script", X_OK));
		say("access x", access("grp", X_OK));
		say("utimes of root's", utimes("grp", (struct timeval *)0));
		fflush(stdout);
		_exit(0);
	}
	while (wait(&w) != pid)
		;
	look("drop/mine");
	if ((pid = fork()) == 0) {
		execl("./script", "script", "one", (char *)0);
		say("exec", -1);
		_exit(1);
	}
	while (wait(&w) != pid)
		;
	printf("status %d\n", w.w_retcode);
	fflush(stdout);
	system("rm -rf private grp closed drop sticky script");
	list(".");
}

/* Programs, core files, and sockets */
misc()
{
	int fd, pid, s, s2;
	union wait w;
	struct sockaddr_un un;
	struct stat st;

	system("cp /bin/echo ./echo; chmod 755 echo; ./echo a program");
	fflush(stdout);
	if ((pid = fork()) == 0) {
		if (fork() == 0) {
			execl("./echo", "echo", "a second", (char *)0);
			_exit(1);
		}
		wait((union wait *)0);
		execl("./echo", "echo", "a third", (char *)0);
		_exit(1);
	}
	while (wait(&w) != pid)
		;
	say("unlink", unlink("echo"));

	if ((pid = fork()) == 0) {
		signal(SIGQUIT, SIG_DFL);
		kill(getpid(), SIGQUIT);
		_exit(0);
	}
	while (wait(&w) != pid)
		;
	printf("signal %d core %d\n", w.w_termsig, w.w_coredump);
	if (stat("files.core", &st) == 0)
		printf("core is there: %d\n", st.st_size > 10000);
	say("unlink", unlink("files.core"));

	s = socket(AF_UNIX, SOCK_STREAM, 0);
	bzero(&un, sizeof (un));
	un.sun_family = AF_UNIX;
	strcpy(un.sun_path, "sock");
	say("bind", bind(s, (struct sockaddr *)&un, sizeof (un)));
	look("sock");
	listen(s, 1);
	s2 = socket(AF_UNIX, SOCK_STREAM, 0);
	say("connect", connect(s2, (struct sockaddr *)&un, sizeof (un)));
	close(s);
	close(s2);
	say("unlink", unlink("sock"));

	fd = open("lock", O_RDWR|O_CREAT, 0644);
	say("flock", flock(fd, LOCK_EX|LOCK_NB));
	s = open("lock", O_RDWR, 0);
	say("flock again", flock(s, LOCK_EX|LOCK_NB));
	close(s);
	close(fd);
	unlink("lock");
}

struct test {
	char	*name;
	int	(*func)();
} tests[] = {
	"big",		big,
	"basics",	basics,
	"names",	names,
	"dirs",		dirs,
	"data",		data,
	"removed",	removed,
	"many",		many,
	"other",	other,
	"misc",		misc,
	0
};

main(argc, argv)
	int argc;
	char **argv;
{
	register struct test *t;

	if (argc < 3 || chdir(argv[1]) < 0) {
		fprintf(stderr, "usage: files directory scratch-file [test]\n");
		exit(1);
	}
	umask(022);
	for (t = tests; t->name; t++) {
		if (argv[3] ? strcmp(argv[3], t->name) : t->func == big)
			continue;
		printf("-- %s\n", t->name);
		fflush(stdout);
		(*t->func)(argv[2]);
		fflush(stdout);
	}
	exit(0);
}

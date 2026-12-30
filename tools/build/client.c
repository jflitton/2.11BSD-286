/*
 * One of the build's commands that is a Python script, for
 * tools/build/build.sh.  commands.sh compiles this program, puts it in
 * OUT/bin under the name of each such command, and writes the script and
 * its first arguments in OUT/commands/NAME, one to a line.
 *
 * It asks server.py, at the socket BUILD_SERVER names, to run the script,
 * and ends as the script does.  server.py describes the messages.  If
 * there is no server, it starts Python and runs the script itself.
 */
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define FILES	64		/* server.py's FILES */
#define WORDS	16		/* the most lines OUT/commands/NAME may have */

extern char **environ;

static char *name;
static char *message;
static size_t length, room;
static int server;
static volatile sig_atomic_t caught, started;

static void
fail(const char *what)
{
	fprintf(stderr, "%s: %s: %s\n", name, what, strerror(errno));
	exit(127);
}

static void
add(const char *s)
{
	size_t n = strlen(s) + 1;

	if (length + n > room) {
		room = 2 * room + n + 8192;
		if ((message = realloc(message, room)) == NULL)
			fail("memory");
	}
	memcpy(message + length, s, n);
	length += n;
}

static void
number(int n)
{
	char s[16];

	snprintf(s, sizeof s, "%d", n);
	add(s);
}

/*
 * A signal from the terminal goes to the script too, because it is in the
 * same process group.  Wait for the script to end, so that nothing it is
 * writing appears after this process is gone: make removes the file that
 * an interrupted command was making.  Pass on a SIGTERM, which make sends
 * to this process alone, and any signal that came before the script's
 * process was there to get it.
 */
static void
signalled(int sig)
{
	char c = sig;

	caught = sig;
	if (sig == SIGTERM || !started)
		(void)!write(server, &c, 1);
}

static void
die(int sig)
{
	signal(sig, SIG_DFL);
	kill(getpid(), sig);
	_exit(128 + sig);
}

/* The script and its first arguments, from OUT/commands/NAME. */
static int
command(char **words)
{
	static char text[8192];
	char path[4096], *p, *end;
	int f, n;
	ssize_t got;

	snprintf(path, sizeof path, "%s/%s", COMMANDS, name);
	if ((f = open(path, O_RDONLY)) < 0 ||
	    (got = read(f, text, sizeof text - 1)) < 0)
		fail(path);
	close(f);
	n = 0;
	for (p = text; (end = strchr(p, '\n')) != NULL && n < WORDS; p = end + 1) {
		*end = '\0';
		words[n++] = p;
	}
	return n;
}

static int
reach(void)
{
	struct sockaddr_un a;
	char *path = getenv("BUILD_SERVER");
	int s;

	if (path == NULL || strlen(path) >= sizeof a.sun_path)
		return -1;
	memset(&a, 0, sizeof a);
	a.sun_family = AF_UNIX;
	strcpy(a.sun_path, path);
	/* Not one of the files that the script gets. */
	if ((s = socket(AF_UNIX, SOCK_STREAM, 0)) < 0 ||
	    (server = fcntl(s, F_DUPFD, FILES)) < 0)
		fail("socket");
	close(s);
	while (connect(server, (struct sockaddr *)&a, sizeof a) < 0)
		if (errno != EINTR) {
			close(server);
			return -1;
		}
	return server;
}

static void
ask(int argc, char **argv, char **words, int n)
{
	static int sigs[] = { SIGHUP, SIGINT, SIGQUIT, SIGTERM };
	int files[FILES], nfiles, i;
	char list[FILES * 4], dir[4096];
	mode_t mask;
	unsigned size;
	size_t at;
	ssize_t did;
	struct sigaction sa;
	sigset_t held, before;
	struct msghdr m;
	struct iovec v;
	union {
		struct cmsghdr head;
		char room[CMSG_SPACE(sizeof files)];
	} u;

	list[0] = '\0';
	for (nfiles = i = 0; i < FILES; i++)
		if (fcntl(i, F_GETFD) >= 0) {
			files[nfiles++] = i;
			snprintf(strchr(list, '\0'), 5, "%d ", i);
		}
	add(list);
	/* Hold signals until the message is sent, since one that is passed
	   on would end up in the middle of it. */
	sigemptyset(&held);
	for (i = 0; i < 4; i++)
		sigaddset(&held, sigs[i]);
	sigprocmask(SIG_BLOCK, &held, &before);
	list[0] = '\0';
	for (i = 0; i < 4; i++) {
		sigaction(sigs[i], NULL, &sa);
		if (sa.sa_handler == SIG_IGN) {
			snprintf(strchr(list, '\0'), 5, "%d ", sigs[i]);
			continue;
		}
		memset(&sa, 0, sizeof sa);
		sa.sa_handler = signalled;
		sigaction(sigs[i], &sa, NULL);
	}
	add(list);
	umask(mask = umask(0));
	number(mask);
	if (getcwd(dir, sizeof dir) == NULL)
		fail("the current directory");
	add(dir);
	number(n + argc - 1);
	for (i = 0; i < n; i++)
		add(words[i]);
	for (i = 1; i < argc; i++)
		add(argv[i]);
	for (i = 0; environ[i] != NULL; i++)
		add(environ[i]);

	size = length;
	v.iov_base = &size;
	v.iov_len = sizeof size;
	memset(&m, 0, sizeof m);
	m.msg_iov = &v;
	m.msg_iovlen = 1;
	if (nfiles > 0) {
		memset(&u, 0, sizeof u);
		u.head.cmsg_level = SOL_SOCKET;
		u.head.cmsg_type = SCM_RIGHTS;
		u.head.cmsg_len = CMSG_LEN(nfiles * sizeof(int));
		memcpy(CMSG_DATA(&u.head), files, nfiles * sizeof(int));
		m.msg_control = &u;
		m.msg_controllen = CMSG_SPACE(nfiles * sizeof(int));
	}
	while ((did = sendmsg(server, &m, 0)) < 0 && errno == EINTR)
		continue;
	if (did != sizeof size)
		fail("the build's server");
	for (at = 0; at < length; at += did)
		if ((did = write(server, message + at, length - at)) < 0) {
			if (errno != EINTR)
				fail("the build's server");
			did = 0;
		}
	sigprocmask(SIG_SETMASK, &before, NULL);
}

/* The next N bytes from the server.  The first is that the script has
   started, and the rest are its status. */
static void
answer(void *to, size_t n)
{
	ssize_t did;

	for (; n > 0; n -= did, to = (char *)to + did)
		if ((did = read(server, to, n)) < 0 && errno == EINTR)
			did = 0;
		else if (did <= 0) {
			if (caught)
				die(caught);
			fprintf(stderr, "%s: the build's server is gone\n", name);
			exit(127);
		}
}

int
main(int argc, char **argv)
{
	char *words[WORDS + 1], **args;
	int n, i, status;
	char c;

	name = strrchr(argv[0], '/');
	name = name != NULL ? name + 1 : argv[0];
	n = command(words);
	if (reach() < 0) {
		if ((args = calloc(n + argc + 2, sizeof *args)) == NULL)
			fail("memory");
		args[0] = "python3";
		args[1] = "-I";
		for (i = 0; i < n; i++)
			args[2 + i] = words[i];
		for (i = 1; i < argc; i++)
			args[1 + n + i] = argv[i];
		execvp(args[0], args);
		fail("python3");
	}
	ask(argc, argv, words, n);
	answer(&c, 1);
	started = 1;
	answer(&status, sizeof status);
	if (WIFSIGNALED(status))
		die(WTERMSIG(status));
	return WEXITSTATUS(status);
}

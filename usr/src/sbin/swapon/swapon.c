/*
 * swapon: swap on more partitions (swapon(2)), as 4.3BSD's.  -a swaps on
 * each one /etc/fstab marks "sw" but those swapped on already.
 *
 * It reads /etc/fstab itself and writes with write(2): getfsent and
 * stdio would make it four times the size, too big for the install
 * diskette, which has it.
 */
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>

#define	FSTABMAX	4096	/* the most of /etc/fstab -a reads */

static void
say(const char *s)
{
	write(2, s, strlen(s));
}

static int
add(char *name, int all)
{
	if (swapon(name) == 0 || (all && errno == EBUSY))
		return 0;
	say("swapon: ");
	say(name);
	say(": ");
	say(errno == EINVAL ? "not a swap partition" : strerror(errno));
	say("\n");
	return 1;
}

/* The next of the fields at *pp, which blanks part */
static char *
field(char **pp)
{
	char *p = *pp, *f;

	while (*p == ' ' || *p == '\t')
		p++;
	if (!*p)
		return NULL;
	f = p;
	while (*p && *p != ' ' && *p != '\t')
		p++;
	if (*p)
		*p++ = 0;
	*pp = p;
	return f;
}

/* Whether the options opts, which commas part, have sw */
static int
hassw(char *opts)
{
	char *c;

	for (;;) {
		if ((c = strchr(opts, ',')) != NULL)
			*c = 0;
		if (strcmp(opts, "sw") == 0)
			return 1;
		if (c == NULL)
			return 0;
		opts = c + 1;
	}
}

/* -a: each partition whose line in /etc/fstab has sw in its options, the fourth field */
static int
addall(void)
{
	static char buf[FSTABMAX + 1];
	char *line, *next, *p, *spec, *opts;
	int fd, n, ret = 0;

	if ((fd = open("/etc/fstab", O_RDONLY)) < 0) {
		say("swapon: /etc/fstab: ");
		say(strerror(errno));
		say("\n");
		return 1;
	}
	n = read(fd, buf, FSTABMAX);
	close(fd);
	buf[n > 0 ? n : 0] = 0;
	for (line = buf; *line; line = next) {
		if ((next = strchr(line, '\n')) != NULL)
			*next++ = 0;
		else
			next = line + strlen(line);
		if (*line == '#')
			continue;
		p = line;
		spec = field(&p);
		(void)field(&p);
		(void)field(&p);
		opts = field(&p);
		if (spec && opts && hassw(opts))
			ret |= add(spec, 1);
	}
	return ret;
}

int
main(int argc, char **argv)
{
	int ret = 0;

	if (argc > 1 && strcmp(argv[1], "-a") == 0) {
		ret = addall();
		argc--;
		argv++;
	} else if (argc < 2) {
		say("usage: swapon -a | swapon special ...\n");
		return 1;
	}
	while (--argc > 0)
		ret |= add(*++argv, 0);
	return ret;
}

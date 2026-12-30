/*
 * Replacements for what ve gets from the 286 system and from its own
 * assembly code, for ve built on the test host (tests/ve/run.sh):
 * segments, copying between them, and the terminal settings.
 */
#include <sys/ioctl.h>
#include <stdlib.h>
#include <string.h>

void *
segalloc(long size)
{
	return (size > 65536L ? 0 : calloc(1, 65536L));
}

int
segsize(void *seg, long size)
{
	return (size > 65536L ? -1 : 0);
}

int
segfree(void *seg)
{
	free(seg);
	return (0);
}

void
fcopy(char *from, char *to, unsigned n)
{
	memcpy(to, from, n);
}

void
fmove(char *from, char *to, unsigned n)
{
	memmove(to, from, n);
}

unsigned
fscan(char *p, int c, unsigned n)
{
	char *q = memchr(p, c, n);

	return (q ? q - p : n);
}

/*
 * The window is as big as VEROWS and VECOLS say, or 24 by 80.
 */
int
ve_ioctl(int fd, long what, char *arg)
{
	struct winsize *ws = (struct winsize *)arg;
	char *s;

	if (what != (long)TIOCGWINSZ) {
		if (what == -1L || what == -3L || what == -5L || what == -7L)
			memset(arg, 0, what == -7L ? sizeof (int) : 6);
		return (0);
	}
	ws->ws_row = (s = getenv("VEROWS")) != 0 ? atoi(s) : 24;
	ws->ws_col = (s = getenv("VECOLS")) != 0 ? atoi(s) : 80;
	return (0);
}

/*
 * Reading the keys.  ve reads as many as have been typed, and does not
 * draw the screen between keys that it read together.  A check's keys
 * are all in the pipe from the start.  They are given to ve one at a
 * time, so that ve draws the screen after each, as it does when they
 * are typed.  With VEAHEAD in the environment ve gets them as they
 * are, together, as when text is pasted.
 */
#include <unistd.h>

ssize_t
ve_read(int fd, void *p, size_t n)
{
	return (read(fd, p, n > 1 && getenv("VEAHEAD") == 0 ? 1 : n));
}

/*
 * Reading and writing ve's file of blocks.  With VEFULL in the
 * environment, the file has room for that many bytes and no more.
 */
#include <errno.h>
#include <unistd.h>

int
fin(int fd, char *p, unsigned n)
{
	return (read(fd, p, n));
}

int
fout(int fd, char *p, unsigned n)
{
	char *s = getenv("VEFULL");

	if (s && lseek(fd, 0L, SEEK_CUR) + n > atol(s)) {
		errno = ENOSPC;
		return (-1);
	}
	return (write(fd, p, n));
}

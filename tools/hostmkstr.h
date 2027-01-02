/*
 * Included ahead of mkstr.c when the build makes a mkstr for the build
 * host (tools/build/commands.sh).  mkstr reads its input with the
 * system's fgetln, which Linux's C library does not have.  This fgetln
 * uses getline, which every host has.  As with the system's, the line
 * it returns is good until the next call.
 */
#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>

static char *
host_fgetln(FILE *f, size_t *len)
{
	static char	*line;
	static size_t	size;
	ssize_t		n = getline(&line, &size, f);

	if (n < 0)
		return NULL;
	*len = n;
	return line;
}

#define	fgetln	host_fgetln

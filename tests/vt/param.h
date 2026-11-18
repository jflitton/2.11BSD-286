/*
 * The parts of the kernel's param.h that the console's terminal
 * emulator, usr/src/sys/i286at/vt.c, needs when it is checked on the
 * build host: the types, bcopy, and no far pointers.
 */
#include <sys/types.h>
#include <strings.h>

#define	__far

int	vtbell(), vtreply();

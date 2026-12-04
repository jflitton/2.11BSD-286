/*
 * Copyright (c) 1985 Regents of the University of California.
 * All rights reserved.  The Berkeley software License Agreement
 * specifies the terms and conditions for redistribution.
 */

/*
 * Sys5 compat routine
 */

#if defined(LIBC_SCCS) && !defined(lint)
static char sccsid[] = "@(#)memcmp.c	5.2 (Berkeley) 86/03/09";
#endif

/*
 * 80286: n is unsigned, as size_t is.  A count over 32767 was taken for
 * a negative number, and nothing was done.
 */
memcmp(s1, s2, n)
	register char *s1, *s2;
	register unsigned n;
{
	while (n-- != 0)
		if (*s1++ != *s2++)
			return (*--s1 - *--s2);
	return (0);
}

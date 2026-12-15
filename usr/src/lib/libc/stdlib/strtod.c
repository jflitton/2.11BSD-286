/*
 * strtod, which stdlib.h declares and upstream's library left out.
 * This file is the 2.11BSD-286 port's own.
 *
 * atof does the conversion.  strtod finds where the number ends, for
 * endp: leading white space, a sign, digits with an optional point,
 * then an optional exponent.  With no digits there is no number:
 * strtod returns 0 and sets endp to the string itself.  An exponent
 * with no digits after it is not part of the number.  A value out of
 * a double's range is not reported with ERANGE, since atof does not
 * report it.
 */

#if defined(LIBC_SCCS) && !defined(lint)
static char sccsid[] = "@(#)strtod.c	1.0 (2.11BSD) 2026/12/15";
#endif

#include <ctype.h>
#include <stdlib.h>

double
strtod(nptr, endp)
	const char *nptr;
	char **endp;
{
	register const char *p, *e;
	const char *start;
	int digits = 0;

	for (p = nptr; isspace(*p); p++)
		;
	start = p;
	if (*p == '+' || *p == '-')
		p++;
	for (; isdigit(*p); p++)
		digits++;
	if (*p == '.')
		for (p++; isdigit(*p); p++)
			digits++;
	if (digits == 0) {
		if (endp)
			*endp = (char *)nptr;
		return (0.0);
	}
	if (*p == 'e' || *p == 'E') {
		e = p + 1;
		if (*e == '+' || *e == '-')
			e++;
		if (isdigit(*e)) {
			while (isdigit(*e))
				e++;
			p = e;
		}
	}
	if (endp)
		*endp = (char *)p;
	return (atof(start));
}

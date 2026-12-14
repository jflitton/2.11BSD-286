/*
 * time(), for the programs a build runs on the host that write the
 * time into what they make: pi's version, and the Fortran libraries'
 * mkvers (tools/build/sh.py), and nroff (tools/build/host.mk).  The
 * time returned is SOURCE_DATE_EPOCH if that is set, as reproducible
 * builds have it, and the time now if not.  sh.py sets
 * SOURCE_DATE_EPOCH to when the program's directory last changed in
 * git, and nroff.py to when the page did, so the same sources build
 * the same pi, libraries and manual pages.
 */
#include <stdlib.h>
#include <sys/time.h>
#include <time.h>

time_t
time(time_t *t)
{
	const char *e = getenv("SOURCE_DATE_EPOCH");
	struct timeval tv;
	time_t now;

	if (e && *e)
		now = (time_t)strtoll(e, NULL, 10);
	else {
		gettimeofday(&tv, NULL);
		now = tv.tv_sec;
	}
	if (t)
		*t = now;
	return now;
}

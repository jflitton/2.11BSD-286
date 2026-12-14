/*
 * Included ahead of zic.c when the build makes the zone files with a
 * zic built for the build host (tools/build/host.mk).  On the host,
 * time_t is 64 bits.  zic works out from time_t which years a file
 * covers, so it would write each rule's changes up to the year 292
 * billion.  The system's time_t is a long, 32 bits, as the PDP-11's
 * is.  With a 32-bit time_t the files run from 1901 to 2038, and match
 * byte for byte the ones the system's own zic makes (tests/programs).
 */
#include <sys/types.h>
#include <time.h>
#include <stdint.h>

static struct tm *
zic_gmtime(const int32_t *t)
{
	time_t	t64 = *t;

	return gmtime(&t64);
}

#define	time_t	int32_t
#define	gmtime	zic_gmtime

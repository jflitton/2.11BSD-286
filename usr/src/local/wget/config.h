/*
 * 80286: wget's configuration for 2.11BSD on the 286, written by hand
 * from config.h.in, for what configure would have found on this system.
 */
#ifndef CONFIG_H
#define CONFIG_H

/* alloca is the compiler's own, declared in stdlib.h. */
#include <stdlib.h>

#define STDC_HEADERS 1
#define RETSIGTYPE void
#define PROTOTYPES 1
#define OS_TYPE "2.11BSD"

#define SIZEOF_LONG 4
#define SIZEOF_LONG_LONG 0

/* HTTP digest authentication, and -d, as wget's configure has them */
#define USE_DIGEST 1
#define DEBUG 1

/* md5.h finds its 32-bit type in limits.h, or takes int without it */
#define HAVE_LIMITS_H 1

#define HAVE_SYS_TIME_H 1
#define TIME_WITH_SYS_TIME 1
#define HAVE_UNAME 1
#define HAVE_SYS_UTSNAME_H 1
#define HAVE_GETHOSTNAME 1
#define HAVE_SELECT 1
#define HAVE_SYS_SELECT_H 1
#define HAVE_GETTIMEOFDAY 1
#define HAVE_STRDUP 1
#define HAVE_STRERROR 1
#define HAVE_SNPRINTF 1
#define HAVE_VSNPRINTF 1
#define HAVE_STRSTR 1
#define HAVE_STRCASECMP 1
#define HAVE_STRNCASECMP 1
#define HAVE_SYMLINK 1
#define HAVE_ACCESS 1
#define HAVE_ISATTY 1
#define HAVE_SIGNAL 1
#define HAVE_STRING_H 1
#define HAVE_STDARG_H 1
#define HAVE_UNISTD_H 1
#define HAVE_PWD_H 1
#define HAVE_SIGNAL_H 1

/*
 * Not here: strptime and mktime, which cmpt.c supplies; utime.h and
 * struct utimbuf, so touch() passes utime two time_t; gettext.
 */

#endif /* CONFIG_H */

/*
 * 80286: what unfs3's configure script writes, for 2.11BSD, and the include
 * files that all of its sources need.
 */

#ifndef UNFS3_CONFIG_H
#define UNFS3_CONFIG_H

#include <rpc/rpc.h>
#include <sys/param.h>
#include <sys/stat.h>
#include <sys/file.h>

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <syslog.h>
#include <unistd.h>

#define PACKAGE_VERSION "0.11.0"

#ifndef S_ISLNK
#define S_ISLNK(m) (((m) & 0170000) == 0120000)
#endif
#ifndef S_ISSOCK
#define S_ISSOCK(m) (((m) & 0170000) == 0140000)
#endif

#endif

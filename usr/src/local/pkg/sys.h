/*
 * What pkg needs from the system: 2.11BSD's headers, or a modern system's, where pkg is
 * built to be tested on the build host. pkg's code uses only what both provide, plus
 * listdir() below.
 */
#ifndef SYS_H
#define SYS_H

#include <sys/types.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifdef BSD2_11
#include <sys/dir.h>
#define dirent		direct
typedef int		socklen_t;
#else
#include <dirent.h>
#include <sys/select.h>
#endif

#ifndef S_ISLNK
#define S_ISLNK(m)	(((m) & S_IFMT) == S_IFLNK)
#endif

extern char **environ;

/* Calls fn(name, arg) for each entry of directory path but . and ..; stops at the first
   nonzero return and returns it. -1 if the directory can't be read. */
int listdir(const char *path, int (*fn)(const char *name, void *arg), void *arg);

#endif

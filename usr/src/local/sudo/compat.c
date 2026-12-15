/*
 * What sudo needs and 2.11BSD lacks, called through missing.h.  This
 * file is the 2.11BSD-286 port's own.
 *
 * tcgetpgrp and tcsetpgrp use 4.3BSD's ioctls, TIOCGPGRP and
 * TIOCSPGRP, which take an int.
 *
 * getgroups_count is the number of groups the process is in.  POSIX's
 * getgroups returns this when its size is 0.  2.11BSD's fails with
 * EINVAL when its size is less than the number, so this asks for all
 * NGROUPS.
 */

#include <sys/types.h>
#include <sys/param.h>
#include <sys/ioctl.h>
#include <unistd.h>

int
tcgetpgrp(fd)
	int fd;
{
	int pgrp;

	if (ioctl(fd, TIOCGPGRP, &pgrp) < 0)
		return (-1);
	return (pgrp);
}

int
tcsetpgrp(fd, pgrp)
	int fd;
	pid_t pgrp;
{
	int p = pgrp;

	return (ioctl(fd, TIOCSPGRP, &p));
}

int
getgroups_count()
{
	gid_t groups[NGROUPS];

	return (getgroups(NGROUPS, groups));
}

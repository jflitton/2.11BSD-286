/*
 * For tests/serial: make the kernel print on COM1 while this program's
 * own output is going out of the same port through the terminal driver.
 *
 * The kernel prints each system call that fails when its variable
 * sctrace is 1 (usr/src/sys/i286/trap.c).  This program sets sctrace
 * through /dev/kmem, then makes a call that fails and writes a line to
 * its terminal, LINES times, and sets sctrace back to 0.  Each line is
 * the capital letters, which no message of the kernel's has, so the
 * test can take the two apart again.
 */
#include <stdio.h>
#include <sys/types.h>
#include <sys/file.h>
#include <nlist.h>

#define	LINES	150

struct nlist nl[] = {
	{ "_sctrace" },
	{ 0 }
};
int	kmem;
off_t	lseek();

set(on)
	int on;
{
	if (lseek(kmem, (long)nl[0].n_value, L_SET) < 0 ||
	    write(kmem, (char *)&on, sizeof (on)) != sizeof (on)) {
		perror("/dev/kmem");
		exit(1);
	}
}

main()
{
	static char line[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ\n";
	register int i;

	if (nlist("/unix", nl) != 0 || nl[0].n_value == 0) {
		fprintf(stderr, "kmsg: /unix has no sctrace\n");
		exit(1);
	}
	if ((kmem = open("/dev/kmem", O_RDWR)) < 0) {
		perror("/dev/kmem");
		exit(1);
	}
	set(1);
	for (i = 0; i < LINES; i++) {
		close(-1);		/* fails: the kernel says so */
		write(1, line, sizeof (line) - 1);
	}
	set(0);
	exit(0);
}

/*
 * A program for init's processes that execute under the swapper
 * (execload, init.c).  Each of those processes runs this program twice
 * in a row, as a shell's `gzip -dc` runs gzip, which at once runs
 * gunzip.  The second run is the file /bin/expand, which is this
 * program with more memory (expand.c):
 *
 *	relay -dc N TEXT FILE
 *		Check these arguments, and at once execute FILE as
 *		"expand -c N TEXT".  As in gzip, the new list is in
 *		memory taken for it, the name is a string of this
 *		program's, and -c is what is left of -dc, where -dc lay.
 *	expand -c N TEXT
 *		Check these arguments.  Then take more memory, mark all
 *		the program's memory with the number N, keep the
 *		processor for a second or two, and check the marks and
 *		the arguments again.
 *
 * The exit status is 0 if everything was as expected.  If not, the
 * program prints what it found, and the status says what was wrong:
 *
 *	2	FILE could not be executed
 *	3	the arguments at the start of the first run
 *	4	the arguments at the start of the second run
 *	5	the marks
 *	6	the arguments at the end of the second run
 *	7	there was no more memory to take
 *
 * The count of arguments is on the stack, and the arguments are at the
 * other end of the data segment, so the count tells the two runs apart
 * even when the arguments are wrong.
 */
#include "lib.h"

#ifndef ROOM
#define	ROOM	512		/* memory the program has from the start */
#endif
#define	MORE	30000		/* memory the second run takes */

char	room[ROOM];
char	text[] = "an argument with spaces, longer than the others by a good way";

/*
 * Whether the n arguments and the environment are not what the run
 * named name was started with.
 */
wrong(argc, argv, envp, name, flag, n)
	int argc, n;
	char **argv, **envp, *name, *flag;
{
	register char *p;

	if (argc != n || argv[n] != 0)
		return (1);
	if (strcmp(argv[0], name) || strcmp(argv[1], flag) ||
	    strcmp(argv[3], text))
		return (1);
	for (p = argv[2]; *p >= '0' && *p <= '9'; p++)
		;
	if (p == argv[2] || *p)
		return (1);
	if (n == 5 && argv[4][0] != '/')
		return (1);
	if (envp[0] == 0 || strcmp(envp[0], "HOME=/") || envp[1] == 0 ||
	    strcmp(envp[1], "TERM=console") || envp[2] != 0)
		return (1);
	return (0);
}

/*
 * Print the arguments, the first 40 characters of each.
 */
tell(when, argc, argv)
	char *when;
	int argc;
	char **argv;
{
	register char *p;
	int i, k;

	printf("relay: process %d %s with %d arguments:", getpid(), when,
	    argc);
	for (i = 0; i < argc && i < 6; i++) {
		printf(" \"");
		for (p = argv[i], k = 0; *p && k < 40; p++, k++)
			printf("%c", *p >= ' ' && *p < 0177 ? *p : '?');
		printf("\"");
	}
	printf("\n");
}

main(argc, argv, envp)
	int argc;
	char **argv, **envp;
{
	long now[2], then;
	char **nv, *more, *s, *t;
	unsigned k;
	int g;

	if (argc == 5) {
		if (wrong(argc, argv, envp, "relay", "-dc", 5)) {
			tell("started", argc, argv);
			exit(3);
		}
		nv = (char **)sbrk(5 * sizeof (char *));
		nv[0] = "expand";
		for (s = t = argv[1] + 1; *s; s++)
			if (*s != 'd')
				*t++ = *s;
		*t = '\0';
		nv[1] = argv[1];
		nv[2] = argv[2];
		nv[3] = argv[3];
		nv[4] = 0;
		execve(argv[4], nv, envp);
		printf("relay: process %d cannot execute %s: error %d\n",
		    getpid(), argv[4], errno);
		exit(2);
	}

	if (wrong(argc, argv, envp, "expand", "-c", 4)) {
		tell("started the second time", argc, argv);
		exit(4);
	}
	for (g = 0, s = argv[2]; *s; s++)
		g = g * 10 + *s - '0';
	more = sbrk(MORE);
	if (more == (char *)-1)
		exit(7);
	for (k = 0; k < ROOM; k += 512)
		room[k] = g;
	for (k = 0; k < MORE; k += 512)
		more[k] = g;
	gettimeofday(now, (char *)0);
	then = now[0] + 1;
	while (now[0] <= then)
		gettimeofday(now, (char *)0);
	for (k = 0; k < ROOM; k += 512)
		if (room[k] != (char)g) {
			printf("relay: process %d, number %d: the byte at %u of its memory is %d\n",
			    getpid(), g, k, room[k]);
			exit(5);
		}
	for (k = 0; k < MORE; k += 512)
		if (more[k] != (char)g) {
			printf("relay: process %d, number %d: the byte at %u of its new memory is %d\n",
			    getpid(), g, k, more[k]);
			exit(5);
		}
	if (wrong(argc, argv, envp, "expand", "-c", 4)) {
		tell("ended", argc, argv);
		exit(6);
	}
	exit(0);
}

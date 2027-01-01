/*
 * The C library's test, run by the kernel as /etc/init from a RAM disk
 * (tests/libc/run.sh).  It calls into each part of the library, checks
 * what comes back, and reports on the console.
 *
 * The test is built for the small model, for the medium model, whose
 * code is in several segments, and for the large model, whose data is
 * in several segments too and whose pointers are all far.  The
 * small-model build is /etc/init.  It runs its checks, then runs the
 * medium-model build as /bin/libc-m and the large-model build as
 * /bin/libc-l.  The exit status of each of those two is its count of
 * failures, which the small-model build adds to its own.
 * The line "@exit NN" at the end is for tests/harness/runtest.py.
 */
#include <sys/param.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/time.h>
#include <sys/uio.h>
#include <sys/reboot.h>
#include <sys/dir.h>
#include <sys/socket.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <setjmp.h>
#include <errno.h>
#include <pwd.h>
#include <grp.h>
#include <time.h>

#ifdef __LARGE__
#include <segment.h>
#define	MODEL		"large"
#define	ECHOARGS	"/bin/echoargs-l"
#else
#ifdef __MEDIUM__
#define	MODEL		"medium"
#define	ECHOARGS	"/bin/echoargs-m"
#else
#define	MODEL		"small"
#define	ECHOARGS	"/bin/echoargs"
#endif
#endif

double	modf(), ldexp(), frexp(), atof(), strtod();
char	*sbrk(), *brk();
char	*ctime();

int	checks, failed;

check(ok, what)
	int ok;
	char *what;
{
	checks++;
	if (!ok) {
		failed++;
		printf("FAILED: %s\n", what);
	}
}

/* sprintf into a buffer and compare */
char	sbuf[256];
#define	fmt(want, args)	(sprintf args, strcmp(sbuf, want) == 0 ? 1 : \
	(printf("  got \"%s\", wanted \"%s\"\n", sbuf, want), 0))

/* offset of line N of /tmp/stdio, whose lines are "line N of the file\n" */
long
lineat(n)
	int n;
{
	if (n < 10)
		return (19L * n);
	if (n < 100)
		return (190L + 20L * (n - 10));
	return (1990L + 21L * (n - 100));
}

/* whether the next line read is line N */
isline(f, n)
	FILE *f;
	int n;
{
	char got[40], want[40];

	sprintf(want, "line %d of the file\n", n);
	return (fgets(got, sizeof got, f) != NULL && strcmp(got, want) == 0);
}

stdio()
{
	FILE *f;
	char line[80], big[1500];
	int n, a, b, sv[2];
	long l;
	char word[20];
	double d;

	check(fmt("42 -7 00042 42   |", (sbuf, "%d %d %05d %-5d|", 42, -7, 42, 42)),
	    "printf: integers");
	check(fmt("123456789 -2147483648 4294967295",
	    (sbuf, "%ld %ld %lu", 123456789L, (long)-2147483647L - 1, 0xffffffffL)),
	    "printf: longs");
	check(fmt("0 -32768 10000 abcdef01 ABCDEF01 200000",
	    (sbuf, "%d %d %lx %lx %lX %lo", 0, -32767 - 1, 0x10000L,
	    0xabcdef01L, 0xabcdef01L, 65536L)), "printf: longs past 16 bits");
	check(fmt("ff FF 0xff 377 65535", (sbuf, "%x %X %#x %o %u", 255, 255, 255, 255, -1)),
	    "printf: other bases");
	check(fmt("x abc   ab|%", (sbuf, "%c %-5s %.2s|%%", 'x', "abc", "abc")),
	    "printf: characters and strings");
	check(fmt("  abc|abcdefghi|ab|", (sbuf, "%5s|%-9.9s|%s%s%s|", "abc",
	    "abcdefghijk", "", "ab", "")), "printf: strings in fields");
	check(snprintf(sbuf, 6, "%s|%d", "abcdef", 42) == 9 &&
	    strcmp(sbuf, "abcde") == 0, "snprintf stops at the end of its buffer");
	check(fmt("3.250000 3.25 -0.50 1.500000e+10 0.0001 1e+20",
	    (sbuf, "%f %.2f %.2f %e %g %g", 3.25, 3.25, -0.5, 1.5e10, 0.0001, 1e20)),
	    "printf: floating point");
	check(fmt("   3.14", (sbuf, "%7.2f", 3.14159)), "printf: width and precision");

	f = fopen("/tmp/stdio", "w");
	check(f != NULL, "fopen for writing");
	if (f == NULL)
		return;
	for (n = 0; n < 200; n++)
		if (n & 1) {
			sprintf(line, "line %d of %s\n", n, "the file");
			fputs(line, f);
		} else
			fprintf(f, "line %d of %s\n", n, "the file");
	check(fclose(f) == 0, "fclose");
	f = fopen("/tmp/stdio", "r");
	check(f != NULL, "fopen for reading");
	if (f == NULL)
		return;
	n = 0;
	while (fgets(line, sizeof line, f))
		n++;
	check(n == 200, "fgets reads back every line");
	check(feof(f), "and then end of file");
	check(fseek(f, 0L, 0) == 0 && fscanf(f, "line %d of %s", &a, word) == 2 &&
	    a == 0 && strcmp(word, "the") == 0, "fseek and fscanf");
	l = ftell(f);
	check(l == 13, "ftell");
	n = getc(f);
	check(n == ' ' && ungetc(n, f) == n && getc(f) == ' ', "getc and ungetc");
	/*
	 * fseek within the buffered block and beyond it, in each
	 * direction, from the current position and from the end, and past
	 * what ungetc pushed back.
	 */
	check(fseek(f, lineat(5), 0) == 0 && isline(f, 5) &&
	    fseek(f, lineat(2), 0) == 0 && isline(f, 2), "fseek within the buffer");
	check(fseek(f, lineat(150), 0) == 0 && ftell(f) == lineat(150) &&
	    isline(f, 150) && fseek(f, lineat(1), 0) == 0 && isline(f, 1),
	    "fseek beyond it");
	check(ftell(f) == lineat(2) && fseek(f, lineat(120) - lineat(2), 1) == 0 &&
	    isline(f, 120) && fseek(f, lineat(3) - lineat(121), 1) == 0 &&
	    isline(f, 3), "fseek from where it is");
	check(fseek(f, -21L, 2) == 0 && isline(f, 199) && getc(f) == EOF &&
	    feof(f) && fseek(f, lineat(4), 0) == 0 && !feof(f) && isline(f, 4),
	    "fseek from the end");
	n = getc(f);
	check(ungetc('X', f) == 'X' && fseek(f, lineat(9), 0) == 0 &&
	    isline(f, 9), "fseek past ungetc's");
	n = getc(f);
	check(ungetc('Y', f) == 'Y' && ftell(f) == lineat(10) &&
	    fseek(f, 0L, 1) == 0 && isline(f, 10), "fseek from where ungetc left it");
	fclose(f);
	check(sscanf("17 0x1f -3.5e2", "%d %x %lf", &a, &b, &d) == 3 &&
	    a == 17 && b == 31 && d == -350.0, "sscanf");
	/* fputs of more than the buffer holds, between short strings */
	memset(big, 'b', sizeof big - 1);
	big[sizeof big - 1] = 0;
	f = fopen("/tmp/stdio", "w");
	if (f != NULL) {
		fputs("a", f);
		fputs(big, f);
		fputs("c\n", f);
		fclose(f);
	}
	f = fopen("/tmp/stdio", "r");
	if (f != NULL) {
		for (n = 0; (a = getc(f)) == (n == 0 ? 'a' : 'b'); n++)
			;
		check(n == sizeof big && a == 'c' && getc(f) == '\n' &&
		    getc(f) == EOF, "fputs of more than the buffer holds");
		fclose(f);
	} else
		check(0, "fputs of more than the buffer holds");
	check(unlink("/tmp/stdio") == 0, "unlink the file");
	/*
	 * printf to an unbuffered stream, such as stderr, makes a single
	 * write.  A datagram socket keeps each write separate.
	 */
	if (socketpair(AF_UNIX, SOCK_DGRAM, 0, sv) < 0 ||
	    (f = fdopen(sv[0], "w")) == NULL) {
		check(0, "socketpair and fdopen");
		return;
	}
	setbuf(f, (char *)NULL);
	fprintf(f, "%s %d:", "Password", 2);
	n = recv(sv[1], line, sizeof line, 0);
	check(n == 11 && strncmp(line, "Password 2:", 11) == 0,
	    "printf to an unbuffered stream writes once");
	fclose(f);
	close(sv[1]);
}

strings()
{
	char a[64], *p;

	strcpy(a, "hello");
	strcat(a, ", world");
	check(strlen(a) == 12 && strcmp(a, "hello, world") == 0, "strcpy, strcat, strlen");
	check(strcmp("abc", "abd") < 0 && strcmp("b", "a") > 0 &&
	    strncmp("abcx", "abcy", 3) == 0, "strcmp and strncmp");
	check(index(a, 'o') == a + 4 && rindex(a, 'o') == a + 8 &&
	    strchr(a, 'w') == a + 7 && strrchr(a, 'z') == NULL,
	    "index, rindex, strchr, strrchr");
	check(strstr(a, "wor") == a + 7 && strpbrk(a, ",") == a + 5 &&
	    strspn(a, "hel") == 4, "strstr, strpbrk, strspn");
	bcopy(a, a + 2, 6);
	check(strncmp(a, "hehello,", 8) == 0, "bcopy that overlaps");
	memset(a, 'x', 10);
	a[10] = 0;
	check(strcmp(a, "xxxxxxxxxx") == 0 && memcmp(a, "xxxy", 4) < 0, "memset, memcmp");
	bzero(a, sizeof a);
	check(a[0] == 0 && a[63] == 0, "bzero");
	strcpy(a, "one two  three");
	p = strtok(a, " ");
	check(p && strcmp(p, "one") == 0 && strcmp(strtok(NULL, " "), "two") == 0 &&
	    strcmp(strtok(NULL, " "), "three") == 0 && strtok(NULL, " ") == NULL,
	    "strtok");
	p = strdup("copy");
	check(p && strcmp(p, "copy") == 0, "strdup");
	/* the edge cases of the string routines written in assembly
	   (usr/src/lib/libc/i286/gen) */
	check(strcmp("", "") == 0 && strcmp("ab", "abc") < 0 &&
	    strcmp("abc", "ab") > 0 && strcmp("\200", "a") < 0 &&
	    strncmp("ab", "ab", 5) == 0 && strncmp("abc", "abd", 3) < 0 &&
	    strncmp("a", "b", 0) == 0, "strcmp and strncmp at their ends");
	check(strcpy(a, "") == a && strlen(a) == 0 && strcpy(a, "abc") == a &&
	    index(a, 0) == a + 3 && index(a, 'z') == NULL,
	    "strcpy, strlen and index at their ends");
	check(memcpy(a, "abcdefg", 7) == a && strncmp(a, "abcdefg", 7) == 0 &&
	    memcpy(a + 1, "xyz", 0) == a + 1 && a[1] == 'b', "memcpy");
	strcpy(a, "ab\377cd");
	check(memchr(a, 0377, 5) == a + 2 && memchr(a, 'd', 5) == a + 4 &&
	    memchr(a, 'd', 4) == NULL && memchr(a, 'a', 0) == NULL,
	    "memchr, of a byte over 127 too");
}

int
cmp(const void *a, const void *b)
{
	return (*(int *)a - *(int *)b);
}

/*
 * Records of three words, and of three bytes, which are not whole
 * words.  Each carries its key in its other members too, so that a
 * record broken up by the sort shows.  ncmp counts the comparisons.
 * The records are on the stack: the small model's data segment has
 * just room for memory()'s blocks.
 */
struct	wrec {
	int	key, x, y;
};
int	ncmp;

int
wcmp(const void *a, const void *b)
{
	ncmp++;
	return (((struct wrec *)a)->key - ((struct wrec *)b)->key);
}

int
bcmp3(const void *a, const void *b)
{
	ncmp++;
	return (((char *)a)[0] - ((char *)b)[0]);
}

/* whether the 300 records at w are in order with each record whole */
wsorted(w)
	register struct wrec *w;
{
	register int i;

	for (i = 0; i < 300; i++)
		if ((i > 0 && w[i - 1].key > w[i].key) ||
		    w[i].x != (w[i].key ^ 0x5555) || w[i].y != ~w[i].key)
			return (0);
	return (1);
}

sorts()
{
	struct wrec wrecs[300];
	char brecs[101][3];		/* key, x, y */
	register int i;
	unsigned seed;
	int ok;

	for (seed = 1, i = 0; i < 300; i++) {
		seed = seed * 25173 + 13849;
		wrecs[i].key = seed >> 5;
		wrecs[i].x = wrecs[i].key ^ 0x5555;
		wrecs[i].y = ~wrecs[i].key;
	}
	qsort(wrecs, 300, sizeof wrecs[0], wcmp);
	check(wsorted(wrecs), "qsort of records of three words");
	ncmp = 0;
	qsort(wrecs, 300, sizeof wrecs[0], wcmp);
	check(wsorted(wrecs) && ncmp == 299,
	    "qsort of records in order: one comparison each");
	for (i = 0; i < 300; i++) {
		wrecs[i].key = 1000 - i;
		wrecs[i].x = wrecs[i].key ^ 0x5555;
		wrecs[i].y = ~wrecs[i].key;
	}
	qsort(wrecs, 300, sizeof wrecs[0], wcmp);
	check(wsorted(wrecs), "qsort of records in reverse order");
	for (seed = 7, i = 0; i < 101; i++) {
		seed = seed * 25173 + 13849;
		brecs[i][0] = (seed >> 9) & 0x7f;
		brecs[i][1] = brecs[i][0] ^ 0x55;
		brecs[i][2] = brecs[i][0] + 1;
	}
	qsort(brecs, 101, 3, bcmp3);
	for (ok = 1, i = 0; i < 101; i++)
		if ((i > 0 && brecs[i - 1][0] > brecs[i][0]) ||
		    brecs[i][1] != (brecs[i][0] ^ 0x55) ||
		    brecs[i][2] != (char)(brecs[i][0] + 1))
			ok = 0;
	check(ok, "qsort of records of three bytes");
}

conversions()
{
	int v[10], i, sorted, e;
	char *end;
	double ip, d;

	check(atoi("-1234") == -1234 && atol("70000") == 70000L, "atoi and atol");
	check(strtol("0x7fff", &end, 0) == 32767 && *end == 0 &&
	    strtol("-077", (char **)0, 0) == -63 &&
	    strtoul("4000000000", (char **)0, 10) == 4000000000UL,
	    "strtol and strtoul");
	check(atof("3.25") == 3.25 && atof("-1e3") == -1000.0 && atof(".5") == 0.5,
	    "atof");
	/* strtod is atof that says where the number ends: after the
	 * digits, not at an e with no digits after it, and at the start
	 * when there is no number. */
	check(strtod(" -2.5e2x", &end) == -250.0 && *end == 'x' &&
	    strtod("7e", &end) == 7.0 && *end == 'e' &&
	    strtod("+.25", &end) == 0.25 && *end == 0 &&
	    strtod("x1", &end) == 0.0 && *end == 'x' &&
	    strtod(". ", &end) == 0.0 && *end == '.', "strtod");
	d = atof("1e-300") * 1e300;
	check(d > 0.999 && d < 1.001, "atof of a double smaller than a float");
	d = modf(-3.75, &ip);
	check(d == -0.75 && ip == -3.0, "modf");
	check(ldexp(0.75, 4) == 12.0, "ldexp");
	d = frexp(12.0, &e);
	check(d == 0.75 && e == 4, "frexp");
	for (i = 0; i < 10; i++)
		v[i] = (i * 7) % 10;
	qsort(v, 10, sizeof v[0], cmp);
	for (sorted = 1, i = 0; i < 10; i++)
		if (v[i] != i)
			sorted = 0;
	check(sorted, "qsort");
}

#ifdef __LARGE__
/*
 * What only the large model has: more memory from malloc than a
 * segment holds, and a block of more than 64K behind a __huge pointer.
 * The system's own compiler has no __huge, so the test steps through
 * the block with SEGADDR (<segment.h>) instead.
 */
large()
{
	char *p[20], *q, *r;
#ifdef __WATCOMC__
	char __huge *h;
#else
	char *h;
#endif
	long l, sum;
	int i, ok;

	ok = 1;
	for (i = 0; i < 20; i++) {
		if ((p[i] = malloc(20000)) == NULL)
			ok = 0;
		else
			memset(p[i], i + 1, 20000);
	}
	check(ok, "malloc 400K, in blocks of 20000");
	for (i = 0; ok && i < 20; i++)
		if (p[i][0] != i + 1 || p[i][19999] != i + 1)
			ok = 0;
	check(ok, "and each has what was put in it");
	for (i = 0; i < 20; i++)
		free(p[i]);
	q = malloc(65000U);
	check(q != NULL, "a block of 65000");
	if (q) {
		q[64999U] = 9;
		r = realloc(q, 100);
		check(r == q, "it is made smaller where it is");
		r = realloc(q, 60000U);
		check(r == q, "and larger again");
		free(q);
	}
	errno = 0;
	check(malloc(65530U) == NULL && errno == ENOMEM,
	    "no block of more than a segment");
	q = malloc(3000);
	strcpy(q, "kept");
	free(q);
	r = realloc(q, 5000);
	check(r != NULL && strcmp(r, "kept") == 0,
	    "realloc of what was just freed has it back");
	free(r);
	q = malloc(40000U);
	r = malloc(40000U);
	if (q != NULL && r != NULL) {
		memset(q, 'a', 40000U);
		q[39999U] = 'z';
		memset(r, 0, 40000U);
		memcpy(r, q, 40000U);
		check(r[0] == 'a' && r[32768U] == 'a' && r[39999U] == 'z',
		    "memset and memcpy of 40000 bytes");
		r[39999U] = 'y';
		check(memcmp(q, r, 40000U) > 0 &&
		    memchr(q, 'z', 40000U) == q + 39999U,
		    "memcmp and memchr of 40000 bytes");
		memset(r, 0, 40000U);
		check(memccpy(r, q, 'z', 40000U) == r + 40000U &&
		    r[39999U] == 'z', "memccpy of 40000 bytes");
		free(q);
		free(r);
	} else
		check(0, "malloc 40000 twice");

#ifdef __WATCOMC__
	h = (char __huge *)segalloc(150000L);
#else
	h = segalloc(150000L);
#endif
	check(h != NULL, "segalloc");
	if (h == NULL)
		return;
#ifdef __WATCOMC__
	for (l = 0; l < 150000L; l++)
		h[l] = l % 13;
	for (sum = 0, l = 0; l < 150000L; l++)
		sum += h[l];
	check(sum == 11538L * 78 + 15 && &h[140000L] - h == 140000L &&
	    &h[70000L] > &h[60000L] && h + 65536L != h,
	    "a __huge pointer goes from one segment into the next");
#else
	for (l = 0; l < 150000L; l++)
		*SEGADDR(h, l) = l % 13;
	for (sum = 0, l = 0; l < 150000L; l++)
		sum += *SEGADDR(h, l);
	check(sum == 11538L * 78 + 15 && SEGADDR(h, 65536L) != h &&
	    *SEGADDR(h, 65536L) == 65536L % 13,
	    "SEGADDR goes from one segment into the next");
#endif
	check(segfree((void *)h) == 0, "segfree");
}
#endif

memory()
{
	char *p[40], *q, *brk0;
	int i, ok;

	/*
	 * An increment over 32767 is a negative int, but it still grows
	 * the segment.  dd asks for its buffer this way.
	 */
	brk0 = sbrk(0);
	q = sbrk((int)33000U);
	ok = q == brk0 && sbrk(0) == brk0 + 33000U;
	if (ok) {
		q[32999] = 7;
		ok = q[32999] == 7;
	}
	/*
	 * Counts of more than 32767, which the mem routines took for
	 * negative numbers, and memcpy moving what it copies down over
	 * itself, as realloc has it do.
	 */
	if (ok) {
		memset(q, 5, 33000U);
		q[32999] = 6;
		memcpy(q, q + 1, 32999U);
		check(q[0] == 5 && q[32997] == 5 && q[32998] == 6 &&
		    q[32999] == 6, "memset and memcpy of more than 32767 bytes");
		check(memchr(q, 6, 33000U) == q + 32998 &&
		    memcmp(q, q + 1, 32998U) < 0,
		    "memchr and memcmp of more than 32767 bytes");
	}
	brk(brk0);
	check(ok && sbrk(0) == brk0, "the break moves 33000 at once, and back");
	ok = 1;
	for (i = 0; i < 40; i++) {
		p[i] = malloc(100 + i * 17);
		if (p[i] == NULL)
			ok = 0;
		else
			memset(p[i], i, 100 + i * 17);
	}
	check(ok, "malloc forty blocks");
	for (i = 0; i < 40; i += 2)
		free(p[i]);
	ok = 1;
	for (i = 1; i < 40; i += 2)
		if (p[i][100 + i * 17 - 1] != i)
			ok = 0;
	check(ok, "the others are untouched by freeing half");
	q = malloc(10000);
#ifdef __LARGE__
	check(q != NULL && sbrk(0) == brk0,
	    "a big block is not in the program's own segment");
	large();
#else
	check(q != NULL && sbrk(0) > brk0, "a big block moves the break");
#endif
	if (q) {
		q[9999] = 1;
		q = realloc(q, 15000);
		check(q != NULL && q[9999] == 1, "realloc keeps the contents");
	}
	q = calloc(50, 4);
	for (ok = q != NULL, i = 0; ok && i < 200; i++)
		if (q[i])
			ok = 0;
	check(ok, "calloc clears");
}

/*
 * realloc of a block to a size that fits in the free block before it
 * plus the block's own space: the block moves down, over part of where
 * it was.  This check runs first, when the only other block is stdout's
 * buffer, so that no other free block can take the new size.  The large
 * model's realloc grows a block in place instead.
 */
downward()
{
	char *a, *b, *c, *r;
	int i, ok;

	a = malloc(3000);
	b = malloc(3000);
	c = malloc(10);
	if (a == NULL || b == NULL || c == NULL) {
		check(0, "malloc for realloc");
		return;
	}
	for (i = 0; i < 3000; i++)
		b[i] = i % 251;
	free(a);
	r = realloc(b, 5000);
	for (ok = r != NULL, i = 0; ok && i < 3000; i++)
		if ((r[i] & 0377) != i % 251)
			ok = 0;
	check(ok, "realloc that moves a block keeps every byte");
#ifndef __LARGE__
	check(r == a, "realloc moves a block down over itself");
#endif
	free(r);
	free(c);
}

jmp_buf	jb;
int	caught;

deep(n)
{
	if (n == 0)
		longjmp(jb, 5);
	deep(n - 1);
}

void
handler(sig)
	int sig;
{
	caught = sig;
}

void
jumper(sig)
	int sig;
{
	longjmp(jb, sig);
}

signals()
{
	struct sigaction sa, osa;
	sigset_t set, oset;
	struct timespec ts;
	int r;
	volatile int stage = 0;

	r = setjmp(jb);
	if (r == 0) {
		stage = 1;
		deep(20);
	}
	check(r == 5 && stage == 1, "longjmp out of a deep call");
	r = _setjmp(jb);
	if (r == 0)
		_longjmp(jb, 0);
	check(r == 1, "_longjmp with 0 returns 1");

	sa.sa_handler = handler;
	sa.sa_mask = 0;
	sa.sa_flags = 0;
	check(sigaction(SIGUSR1, &sa, &osa) == 0 && osa.sa_handler == SIG_DFL,
	    "sigaction");
	check(sigaction(SIGUSR1, (struct sigaction *)0, &osa) == 0 &&
	    osa.sa_handler == handler, "and gives back the handler");
	kill(getpid(), SIGUSR1);
	check(caught == SIGUSR1, "a handler runs and returns");
	caught = 0;
	sigemptyset(&set);
	sigaddset(&set, SIGUSR1);
	sigprocmask(SIG_BLOCK, &set, &oset);
	kill(getpid(), SIGUSR1);
	check(caught == 0, "a blocked signal waits");
	sigprocmask(SIG_SETMASK, &oset, (sigset_t *)0);
	check(caught == SIGUSR1, "and arrives when unblocked");

	/* longjmp from a handler puts the mask back as setjmp found it */
	signal(SIGUSR2, jumper);
	if ((r = setjmp(jb)) == 0)
		kill(getpid(), SIGUSR2);
	sigprocmask(SIG_BLOCK, (sigset_t *)0, &set);
	check(r == SIGUSR2 && !sigismember(&set, SIGUSR2),
	    "longjmp out of a handler unblocks its signal");

	signal(SIGALRM, handler);
	caught = 0;
	alarm(1);
	pause();
	check(caught == SIGALRM, "alarm and pause");

	/* pselect waits with the mask it is given.  A blocked signal that
	   this mask lets in runs its handler, and is blocked again after. */
	caught = 0;
	sigemptyset(&set);
	sigaddset(&set, SIGUSR1);
	sigprocmask(SIG_BLOCK, &set, &oset);
	kill(getpid(), SIGUSR1);
	ts.tv_sec = 2;
	ts.tv_nsec = 0;
	r = pselect(0, (fd_set *)0, (fd_set *)0, (fd_set *)0, &ts, &oset);
	check(r == -1 && errno == EINTR && caught == SIGUSR1,
	    "pselect lets a blocked signal in");
	sigprocmask(SIG_BLOCK, (sigset_t *)0, &set);
	check(sigismember(&set, SIGUSR1), "and it is blocked again after");
	ts.tv_sec = 0;
	ts.tv_nsec = 100000000L;
	r = pselect(0, (fd_set *)0, (fd_set *)0, (fd_set *)0, &ts, &oset);
	sigprocmask(SIG_BLOCK, (sigset_t *)0, &set);
	check(r == 0 && sigismember(&set, SIGUSR1),
	    "and so it is when no signal came");
	/* the mask from before that pselect must not come back later */
	sigprocmask(SIG_SETMASK, &oset, (sigset_t *)0);
	caught = 0;
	kill(getpid(), SIGALRM);
	sigprocmask(SIG_BLOCK, (sigset_t *)0, &set);
	check(caught == SIGALRM && !sigismember(&set, SIGUSR1),
	    "a later signal leaves the mask alone");
}

timing()
{
	struct timeval tv, t0, t1;
	long us;

	gettimeofday(&t0, (struct timezone *)0);
	tv.tv_sec = 0;
	tv.tv_usec = 300000L;
	check(select(0, (fd_set *)0, (fd_set *)0, (fd_set *)0, &tv) == 0,
	    "select with only a time limit");
	gettimeofday(&t1, (struct timezone *)0);
	us = (t1.tv_sec - t0.tv_sec) * 1000000L + (t1.tv_usec - t0.tv_usec);
	check(us >= 250000L && us < 2000000L, "and it waits that long");
	if (us < 250000L || us >= 2000000L)
		printf("  waited %ld microseconds\n", us);
	gettimeofday(&t0, (struct timezone *)0);
	check(sleep(2) == 0, "sleep");
	gettimeofday(&t1, (struct timezone *)0);
	check(t1.tv_sec - t0.tv_sec >= 1 && t1.tv_sec - t0.tv_sec <= 3,
	    "and it sleeps that long");
}

processes()
{
	int pid, status, fd[2], n;
	char buf[80];
	struct iovec iov[3];

	pid = fork();
	if (pid == 0)
		_exit(7);
	check(pid > 0 && wait(&status) == pid && (status & 0xff) == 0 &&
	    (status >> 8) == 7, "fork and wait");

	check(pipe(fd) == 0, "pipe");
	pid = fork();
	if (pid == 0) {
		close(fd[0]);
		dup2(fd[1], 1);
		close(fd[1]);
		execl(ECHOARGS, "echoargs", "one", "two", (char *)0);
		_exit(99);
	}
	close(fd[1]);
	n = read(fd[0], buf, sizeof buf - 1);
	buf[n > 0 ? n : 0] = 0;
	close(fd[0]);
	check(waitpid(pid, &status, 0) == pid && (status >> 8) == 3,
	    "execl a program, which exits with its count of arguments");
	check(strcmp(buf, "echoargs|one|two|\n") == 0, "and gets them");

	/* The child borrows this stack until it executes the program. */
	pipe(fd);
	pid = vfork();
	if (pid == 0) {
		dup2(fd[1], 1);
		close(fd[0]);
		close(fd[1]);
		execl(ECHOARGS, "echoargs", "v", (char *)0);
		_exit(99);
	}
	close(fd[1]);
	n = read(fd[0], buf, sizeof buf - 1);
	buf[n > 0 ? n : 0] = 0;
	close(fd[0]);
	check(pid > 0 && waitpid(pid, &status, 0) == pid && (status >> 8) == 2 &&
	    strcmp(buf, "echoargs|v|\n") == 0, "vfork and execl");

	pipe(fd);
	iov[0].iov_base = "ab";
	iov[0].iov_len = 2;
	iov[1].iov_base = "cde";
	iov[1].iov_len = 3;
	check(writev(fd[1], iov, 2) == 5, "writev");
	iov[0].iov_base = buf;
	iov[0].iov_len = 1;
	iov[1].iov_base = buf + 10;
	iov[1].iov_len = 4;
	check(readv(fd[0], iov, 2) == 5 && buf[0] == 'a' &&
	    strncmp(buf + 10, "bcde", 4) == 0, "readv");
	close(fd[0]);
	close(fd[1]);
}

misc()
{
	struct passwd *pw;
	struct group *gr;
	struct tm *tm;
	DIR *d;
	struct direct *de;
	time_t t;
	int found, fd, i, r, lo, hi;
	char *argv[5];
	extern int optind;
	extern char *optarg;

	srand(1);
	check(rand() == 16838, "rand: the first number after srand(1)");
	lo = RAND_MAX;
	hi = 0;
	for (i = 0; i < 1000; i++) {
		r = rand();
		if (r < lo)
			lo = r;
		if (r > hi)
			hi = r;
	}
	check(lo >= 0 && lo < RAND_MAX / 8 && hi <= RAND_MAX &&
	    hi > RAND_MAX - RAND_MAX / 8, "and 1000 more, from 0 to RAND_MAX");

	pw = getpwnam("root");
	check(pw && pw->pw_uid == 0 && strcmp(pw->pw_dir, "/") == 0 &&
	    strcmp(pw->pw_passwd, "") == 0, "getpwnam");
	pw = getpwuid(9);
	check(pw && strcmp(pw->pw_name, "test") == 0 &&
	    strcmp(pw->pw_shell, "/bin/csh") == 0, "getpwuid");
	gr = getgrgid(0);
	check(gr && strcmp(gr->gr_name, "wheel") == 0, "getgrgid");

	t = 0;
	tm = gmtime(&t);
	check(tm->tm_year == 70 && tm->tm_mon == 0 && tm->tm_mday == 1, "gmtime");
	t = 1000000000L;
	tm = gmtime(&t);
	check(tm->tm_year == 101 && tm->tm_mon == 8 && tm->tm_mday == 9 &&
	    tm->tm_hour == 1 && tm->tm_min == 46, "gmtime of a billion seconds");
	check(time((time_t *)0) > 1000000000L, "time");
	check(strlen(ctime(&t)) == 25, "ctime");

	d = opendir("/etc");
	found = 0;
	if (d) {
		while (de = readdir(d))
			if (strcmp(de->d_name, "passwd") == 0)
				found = 1;
		closedir(d);
	}
	check(found, "opendir and readdir");

	errno = 0;
	fd = open("/nonexistent", O_RDONLY);
	check(fd == -1 && errno == ENOENT, "a failed call sets errno");
	check(strcmp(strerror(ENOENT), "No such file or directory") == 0, "strerror");

	check(getenv("HOME") == NULL, "no HOME yet");
	setenv("HOME", "/usr/home", 1);
	check(getenv("HOME") && strcmp(getenv("HOME"), "/usr/home") == 0,
	    "setenv and getenv");

	argv[0] = "prog";
	argv[1] = "-a";
	argv[2] = "-bvalue";
	argv[3] = "file";
	argv[4] = 0;
	check(getopt(4, argv, "ab:") == 'a' && getopt(4, argv, "ab:") == 'b' &&
	    strcmp(optarg, "value") == 0 && getopt(4, argv, "ab:") == -1 &&
	    optind == 3, "getopt");

	check(isatty(0) && strcmp(ttyname(0), "/dev/console") == 0, "isatty and ttyname");
}

/*
 * Run the test as it is built for another model.
 */
other(path, model)
	char *path, *model;
{
	int pid, status;

	fflush(stdout);
	if ((pid = fork()) == 0) {
		/* with no environment, as this program started */
		execle(path, path + 5, (char *)0, (char **)0);
		_exit(255);
	}
	if (pid < 0 || waitpid(pid, &status, 0) != pid || (status & 0xff)) {
		printf("FAILED: the %s model's test did not finish\n", model);
		failed++;
	} else
		failed += status >> 8;
}

main(argc, argv)
	int argc;
	char **argv;
{

	/* As init, nothing is open yet.  Open the console as 0, 1 and 2. */
	if (getpid() == 1) {
		open("/dev/console", O_RDWR);
		dup(0);
		dup(0);
	}
	printf("libc: %s model, started as %s, pid %d\n", MODEL, argv[0],
	    getpid());

	downward();
	stdio();
	strings();
	conversions();
	sorts();
	memory();
	signals();
	timing();
	processes();
	misc();

	printf("libc: %s model: %d checks, %d failed\n", MODEL, checks, failed);
	if (getpid() != 1)
		exit(failed > 255 ? 255 : failed);
	fflush(stdout);
	other("/bin/libc-m", "medium");
	other("/bin/libc-l", "large");
	printf("@exit %02x\n", failed > 255 ? 255 : failed);
	fflush(stdout);
	close(0);			/* the last close of the console */
	close(1);			/*   waits for what was written */
	close(2);			/*   to it to go out */
	sync();
	reboot(RB_HALT);
	for (;;)
		;
}

/*
 * For tests/prof.  The functions here are called a known number of
 * times, and one of them is static.  main also calls abs, a C library
 * function written in C, and getpid, a system call.  fib runs long
 * enough to show up in the profile of where the time went.
 */
#include <stdio.h>

int
fib(n)
	int n;
{
	return n < 2 ? n : fib(n - 1) + fib(n - 2);
}

int
sq(n)
	int n;
{
	return n * n;
}

static int
half(n)
	int n;
{
	return n / 2;
}

main()
{
	register int i;
	long s;

	s = 0;
	for (i = 0; i < 1000; i++)
		s += sq(i % 100);
	for (i = 0; i < 7; i++)
		getpid();
	for (i = -5; i < 5; i++)
		s += abs(i);
	for (i = 0; i < 3; i++)
		s += half(i);
	printf("fib(20) %d, %ld\n", fib(20), s);
	return 0;
}

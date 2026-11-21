/*
 * <segment.h> for ve built on the test host (tests/ve/run.sh).  A
 * segment is 64K from malloc, which is as much as ve asks for at a
 * time.
 */
void	*segalloc(long size);
int	segsize(void *seg, long size);
int	segfree(void *seg);

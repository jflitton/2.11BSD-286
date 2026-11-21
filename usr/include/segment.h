/*
 * Data segments beyond the ones a program starts with: segalloc(2).
 *
 * A program's own data is one segment of at most 64K, and a pointer
 * into it is 16 bits.  The memory these calls give is outside that
 * segment.  A program reaches it with a far pointer, a selector and an
 * offset, which a program of any memory model may use:
 *
 *	char __far *p;
 *
 *	p = segalloc(40000L);
 *	p[39999] = 1;
 */
#ifndef _SEGMENT_H_
#define	_SEGMENT_H_

void __far	*segalloc(long size);
int	segsize(void __far *seg, long size);
int	segfree(void __far *seg);

/*
 * The address of byte n of a block of more than 64K that starts at p.
 * Such a block is a series of 64K segments, and each segment's selector
 * is the previous one's plus 8.
 */
#define	SEGADDR(p, n) \
	((char __far *)(((unsigned long)(p) & 0xFFFF0000L) + \
	    (((unsigned long)(n) >> 16) << 19) + ((unsigned long)(n) & 0xFFFFL)))

#endif /* _SEGMENT_H_ */

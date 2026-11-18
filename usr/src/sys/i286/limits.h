/*
 * Sizes of the integral types on the 80286.  They happen to be the same
 * as on the PDP-11.
 */
#define	CHAR_BIT	8		/* number of bits in a char */
#define	CLK_TCK		60		/* ticks per second */

#define	SCHAR_MAX	127		/* max value for a signed char */
#define	SCHAR_MIN	(-128)		/* min value for a signed char */
#define	UCHAR_MAX	255		/* max value for an unsigned char */
#define	CHAR_MAX	127		/* max value for a char */
#define	CHAR_MIN	(-128)		/* min value for a char */

#define	USHRT_MAX	65535		/* max value for an unsigned short */
#define	SHRT_MAX	32767		/* max value for a short */
#define	SHRT_MIN	(-32768)	/* min value for a short */

#define	UINT_MAX	0xffff		/* max value for an unsigned int */
#define	INT_MAX		32767		/* max value for an int */
#define	INT_MIN		(-32767-1)	/* min value for an int */

#define	ULONG_MAX	0xffffffff	/* max value for an unsigned long */
#define	LONG_MAX	2147483647L	/* max value for a long */
#define	LONG_MIN	(-2147483647L-1L)	/* min value for a long */

#define	SSIZE_MAX	INT_MAX		/* max value for a ssize_t */
#define	SIZE_T_MAX	UINT_MAX	/* max value for a size_t */

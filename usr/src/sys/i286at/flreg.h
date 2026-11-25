/*
 * The diskette driver's own ioctl (fl.c), modelled on the RX02's
 * (rxreg.h).  It formats the diskette as the type the drive takes that
 * holds the given number of kilobytes, or, given 0, as the drive's
 * largest type.
 */
#define	FLIOC_FORMAT	_IOW('r', 1, int)

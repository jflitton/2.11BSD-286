/*
 * Copyright (c) 1988 Regents of the University of California.
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms are permitted
 * provided that this notice is preserved and that due credit is given
 * to the University of California at Berkeley. The name of the University
 * may not be used to endorse or promote products derived from this
 * software without specific prior written permission. This software
 * is provided ``as is'' without express or implied warranty.
 *
 *  Sendmail
 *  Copyright (c) 1983  Eric P. Allman
 *  Berkeley, California
 */

#if !defined(lint) && !defined(NOSCCS)
static char sccsid[] = "@(#)version.c	5.59 (Berkeley) 3/13/88";
#endif /* not lint */

/*
 * 80286: a pointer, as in the Version.c of the tape and in sendmail.h.
 * mkstrcc has xstr put an address in place of the string, which cannot
 * be an array's value.
 */
char	*Version = "5.59";

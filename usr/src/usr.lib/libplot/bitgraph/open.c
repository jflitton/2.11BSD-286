/*
 * Copyright (c) 1980 Regents of the University of California.
 * All rights reserved.  The Berkeley software License Agreement
 * specifies the terms and conditions for redistribution.
 */

#if	!defined(lint) && defined(DOSCCS)
static char sccsid[] = "@(#)open.c     5.3 (2.11BSD) 2026/5/11";
#endif


/*
 * Displays plot files on a BBN bitgraph terminal.
 */

#include <signal.h>
#include "bg.h"

int currentx = 0;
int currenty = 0;
double lowx = 0.0;
double lowy = 0.0;
double scale = 1.0;

openpl()
{
	int closepl();	/* a function: "sig_t closepl" declared a variable */

	/* catch interupts */
	signal(SIGINT, (sig_t)closepl);
	currentx = 0;
	currenty = 0;

	space(0, 0, XMAX, YMAX);
}

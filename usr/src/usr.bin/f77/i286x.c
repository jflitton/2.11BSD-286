/* "@(#)i286x.c 1.0 (2.11BSD) 2026/11/26"; */

/*
 * Data output for the 80286, written by both the driver and the first
 * pass (pdp11x.c does this for the PDP-11).  The data are not assembly,
 * as on the PDP-11, but the second pass's own operators, the same way
 * the C compiler's first pass gives the second pass its data.  The
 * second pass reads them after the code, as it reads the C first
 * pass's strings, and so learns which names the file defines.  It does
 * not declare those extern, since the 286's assembler would take that
 * for a name defined twice.
 */

#include <stdio.h>
#include "defines"
#include "i286defs"
#include "dmrdefs"

/* an operator, written the way p2op in putdmr.c writes one */
asmop(fp, op)
FILE *fp;
int op;
{
putc(op, fp);
putc(0376, fp);
}

/* a word, its low byte first */
asmint(fp, n)
FILE *fp;
int n;
{
putc(n & 0377, fp);
putc((n >> 8) & 0377, fp);
}

asmstr(fp, s)
FILE *fp;
register char *s;
{
do
	putc(*s, fp);
		while(*s++);
}

/* a line of assembly, passed through unchanged */
asmline(fp, s)
FILE *fp;
char *s;
{
asmop(fp, P2ASSEM);
asmstr(fp, s);
}

/* a label, which the file defines */
asmlabel(fp, s)
FILE *fp;
char *s;
{
asmop(fp, P2NLABEL);
asmstr(fp, s);
}

prchars(fp, s)
FILE *fp;
register int *s;
{
char buff[8*SZSHORT];
register int i;

sprintf(buff, "\tdb\t");
for(i = 0; i<SZSHORT ; ++i)
	sprintf(buff+strlen(buff), "%d%s", *s++ & 0377,
		(i==SZSHORT-1 ? "" : ",") );
asmline(fp, buff);
}

/* k bytes of space: zeros, but in the bss */
prskip(fp, k)
FILE *fp;
ftnint k;
{
for( ; k > 30000 ; k -= 30000)
	{
	asmop(fp, P2SSPACE);
	asmint(fp, 30000);
	}
if(k > 0)
	{
	asmop(fp, P2SSPACE);
	asmint(fp, (int) k);
	}
}

/*
 * printf for pxp on the 286: the PDP-11's printf.s, rewritten in C.  It
 * handles what pxp needs: %d, %ld, %c and %s, with a width that pads
 * the output on the left, and for %s a precision.  It prints through
 * pxp's own putchar (pp.c), not through the C library's printf and its
 * stdio.  As in the PDP-11's version, %c prints each byte of its int
 * that is not 0, %l not followed by d is %u, and any other character
 * after % prints itself.  The PDP-11's printf.s also held atof, which
 * pxp does not call.  Here atof is the C library's.
 */

static char *formp;
static char *pru(), *prl();

printf(fmt, args)
	char *fmt;
	int args;
{
	int *ap, c;
	register int n;
	char buf[126];
	register char *bp;
	int width, ndigit;
	long l;

	formp = fmt;
	ap = &args;
	while ((c = *formp++) != 0) {
		if (c != '%') {
			putchar(c);
			continue;
		}
		ndigit = 0;
		width = gnum(&ap, &c);
		if (c == '.')
			ndigit = gnum(&ap, &c);
		bp = buf;
		switch (c) {
		case 'd':
			n = *ap++;
			if (n < 0) {
				*bp++ = '-';
				n = -n;
			}
			bp = pru(bp, (unsigned)n);
			break;
		case 'l':
			if (*formp == 'd') {
				formp++;
				l = *(long *)ap;
				ap += sizeof (long) / sizeof (int);
				if (l < 0) {
					*bp++ = '-';
					l = -l;
				}
				bp = prl(bp, l);
			} else
				bp = pru(bp, (unsigned)*ap++);
			break;
		case 'c':
			n = *ap++;
			if (n & 0377)
				*bp++ = n;
			if ((n >> 8) & 0377)
				*bp++ = n >> 8;
			break;
		case 's':
			bp = (char *)*ap++;
			for (n = 0; bp[n] && (ndigit == 0 || n < ndigit); n++)
				continue;
			prstr(bp, n, width);
			continue;
		case 0:
			formp--;
			continue;
		default:
			putchar(c);
			continue;
		}
		prstr(buf, bp - buf, width);
	}
}

/*
 * Read the number at formp, made of digits or of * for the next
 * argument.  Return it, and put the character after it in *cp.
 */
static
gnum(app, cp)
	int **app, *cp;
{
	register int c, n;

	n = 0;
	for (;;) {
		c = *formp++;
		if (c == '*')
			c = *(*app)++;
		else if (c >= '0' && c <= '9')
			c -= '0';
		else
			break;
		n = n * 10 + c;
	}
	*cp = c;
	return (n);
}

static char *
pru(bp, u)
	register char *bp;
	unsigned u;
{

	if (u >= 10)
		bp = pru(bp, u / 10);
	*bp++ = u % 10 + '0';
	return (bp);
}

static char *
prl(bp, l)
	register char *bp;
	long l;
{
	unsigned long u;

	u = l;
	if (u >= 10)
		bp = prl(bp, (long)(u / 10));
	*bp++ = u % 10 + '0';
	return (bp);
}

static
prstr(cp, n, width)
	register char *cp;
	register int n;
	int width;
{

	for (width -= n; width > 0; width--)
		putchar(' ');
	while (n-- > 0)
		putchar(*cp++);
}

/*
 * The assembler for the 80286: the two passes, reading lines and the
 * preprocessing done to them before they are assembled, and the
 * symbol table.
 */
#include "as.h"

int	pass;
int	nerr;
unsigned stmt;			/* lines read in this pass, of any file */
int	model;			/* -ms, -mm or -ml: for the object's header */
int	flat;			/* -b: write an image, not an object */
unsigned origin;		/*	its load address (org) */
char	*outfile = "a.out";
char	line[LINESZ];
char	*lp;			/* the current place in line */

/*
 * The files being read: the source, and what it %includes.
 */
FILE	*infp[NINCL];
char	*inname[NINCL];
unsigned inlno[NINCL];
int	nin;
char	*incdir[NINCL];
int	nincdir;
char	*source;

/*
 * The defined names.  %define NAME TEXT defines NAME as TEXT, and so
 * does -DNAME=TEXT, which is kept for both passes.  %define NAME(A,B)
 * TEXT takes arguments: the text in brackets after NAME replaces A and
 * B.  %assign NAME VALUE defines NAME as the number VALUE.
 */
#define	NPARAM	4
struct def {
	struct	def *d_next;
	char	*d_name;
	char	*d_text;
	int	d_keep;
	int	d_nparam;	/* -1 without brackets */
	char	*d_param[NPARAM];
};
struct	def *defs;

/*
 * %macro NAME N and its lines.  In the lines, %1 to %N are the
 * arguments.
 */
struct mline {
	struct	mline *ml_next;
	char	*ml_text;
};
struct macro {
	struct	macro *m_next;
	char	*m_name;
	struct	mline *m_body;
};
struct	macro *macros;

/*
 * Sources of lines other than the files: a macro being expanded, with
 * its arguments, or the body of a %rep.  These can nest.
 */
#define	NFRAME	8
struct frame {
	struct	mline *f_line;	/* the next line */
	struct	mline *f_body;	/* the first line, for the next round */
	int	f_count;	/* how many more rounds */
	int	f_macro;	/* a macro's lines, which use %1 ... */
	char	*f_arg[9];
	char	f_args[LINESZ];
} frame[NFRAME];
int	nframe;

/*
 * %if, %ifdef and %ifndef, with %elif and %else.  Each open %if has a
 * state.  Its lines are assembled (I_TAKE), or skipped until one of
 * its conditions holds (I_SEEK), or skipped because one already held
 * (I_DONE), or skipped because the whole %if is inside one that is
 * being skipped (I_OUTER).
 */
#define	NIF	8
#define	I_TAKE	0
#define	I_SEEK	1
#define	I_DONE	2
#define	I_OUTER	3
char	ifstate[NIF];
int	nif;
int	skipping;

struct	sym *hashtab[NHASH];
struct	sym *lastlab;		/* the last label without a dot */
struct	sym *text0, *textn;	/* the labels in the text, in order */

char	*blk;			/* used by alloc */
int	nblk;

main(argc, argv)
char **argv;
{
	register char *p;

	for (argc--, argv++; argc > 0; argc--, argv++) {
		p = *argv;
		if (*p != '-') {
			if (source)
				fatal("only one source file allowed", "");
			source = p;
			continue;
		}
		switch (p[1]) {

		case 'o':
			if (--argc <= 0)
				usage();
			outfile = *++argv;
			break;

		case 'D':
			if (p[2] == 0) {
				if (--argc <= 0)
					usage();
				p = *++argv;
			} else
				p += 2;
			cmddef(p);
			break;

		case 'I':
			if (p[2] == 0) {
				if (--argc <= 0)
					usage();
				p = *++argv;
			} else
				p += 2;
			if (nincdir >= NINCL)
				fatal("too many -I", "");
			incdir[nincdir++] = p;
			break;

		case 'b':
			flat = 1;
			break;

		case 'm':
			if (p[2] == 's')
				model = 1;
			else if (p[2] == 'm')
				model = 2;
			else if (p[2] == 'l')
				model = 3;
			else
				usage();
			break;

		default:
			usage();
		}
	}
	if (source == NULL)
		usage();
	tabcheck();
	setidtab();
	for (pass = 1; pass <= 2; pass++) {
		start();
		while (nextline())
			statement();
		if (nif)
			error("%%if without %%endif", "");
		if (pass == 1) {
			if (nerr)
				exit(1);
			relax();
			outstart();
		}
	}
	outfinish();
	if (nerr) {
		unlink(outfile);
		exit(1);
	}
	exit(0);
}

usage()
{
	fprintf(stderr,
	    "usage: as [-o object] [-b] [-Dname[=text]] [-Idir] [-ms|-mm|-ml] file.s\n");
	exit(1);
}

/*
 * Begin a pass.  Forget the names that the source itself defines (not
 * those from -D).  The source defines them again at the same lines.
 */
start()
{
	register struct def *dp, **dpp;
	register i;

	for (dpp = &defs; (dp = *dpp) != NULL; )
		if (dp->d_keep)
			dpp = &dp->d_next;
		else
			*dpp = dp->d_next;
	macros = NULL;
	nframe = 0;
	nif = 0;
	skipping = 0;
	stmt = 0;
	lastlab = NULL;
	for (i = 0; i < NSECT; i++)
		loc[i] = 0;
	sect = STEXT;
	jumpstart();
	nin = 0;
	include(source);
	if (nin == 0)
		exit(1);
}

/*
 * Open a file named in the source: in the current directory, or else
 * in a -I directory.
 */
FILE *
incopen(name)
char *name;
{
	register FILE *f;
	register i;
	char path[LINESZ];

	f = fopen(name, "r");
	for (i = 0; f == NULL && i < nincdir; i++) {
		strcpy(path, incdir[i]);
		if (path[0] && path[strlen(path) - 1] != '/')
			strcat(path, "/");
		strcat(path, name);
		f = fopen(path, "r");
	}
	return(f);
}

/*
 * incbin "file": put in the file's bytes, as db would.
 */
incbin()
{
	register FILE *f;
	register c;
	register char *p;
	char name[LINESZ];

	skipb();
	c = *lp;
	p = name;
	if (c == '\'' || c == '"')
		for (lp++; *lp && *lp != c && *lp != '\n'; )
			*p++ = *lp++;
	*p = 0;
	if (*lp != c || p == name) {
		error("incbin: missing file name", "");
		return;
	}
	lp++;
	if ((f = incopen(name)) == NULL) {
		error("cannot open %s", name);
		return;
	}
	while ((c = getc(f)) != EOF)
		ob(c);
	fclose(f);
}

include(name)
char *name;
{
	register FILE *f;

	if (nin >= NINCL) {
		error("%%include nested too deeply: %s", name);
		return;
	}
	f = incopen(name);
	if (f == NULL) {
		error("cannot open %s", name);
		return;
	}
	infp[nin] = f;
	inname[nin] = save(name);
	inlno[nin] = 0;
	nin++;
}

/*
 * Read the next line, unchanged, into line: from a macro, a %rep or
 * the files.  Return 0 when there are no more.
 */
rawline()
{
	register struct frame *f;
	register struct mline *ml;
	register char *p;
	register c;

	for (;;) {
		if (nframe > 0) {
			f = &frame[nframe-1];
			if ((ml = f->f_line) == NULL) {
				if (f->f_count > 0) {
					f->f_count--;
					f->f_line = f->f_body;
				} else
					nframe--;
				continue;
			}
			f->f_line = ml->ml_next;
			if (f->f_macro)
				margsub(f, ml->ml_text);
			else
				strcpy(line, ml->ml_text);
			return(1);
		}
		if (nin == 0)
			return(0);
		if (fgets(line, LINESZ, infp[nin-1]) == NULL) {
			fclose(infp[nin-1]);
			if (--nin == 0)
				return(0);
			continue;
		}
		inlno[nin-1]++;
		p = line + strlen(line);
		if (p == line + LINESZ - 1 && p[-1] != '\n') {
			error("line too long", "");
			while ((c = getc(infp[nin-1])) != EOF && c != '\n')
				;
		}
		return(1);
	}
}

/*
 * Read the next line to assemble into line, with lp at its start.
 * Return 0 when there are no more.  Lines that begin with % are
 * handled here.
 */
nextline()
{
	register char *p;

	for (;;) {
		if (!rawline())
			return(0);
		if (++stmt == 0)
			fatal("too many lines", "");
		for (p = line; *p == ' ' || *p == '\t'; p++)
			;
		if (*p == '%') {
			lp = p + 1;
			percent();
			continue;
		}
		if (skipping)
			continue;
		if (defs)
			defsub(line);
		paste();
		lp = line;
		return(1);
	}
}

/*
 * The value of the rest of a line that begins with %, after the
 * defined names in it are replaced.  It must be a number.
 */
long
ppvalue(what)
char *what;
{
	struct expr e;
	char *p;

	p = lp;
	if (defs)
		defsub(p);
	lp = p;
	expr(&e);
	if (!isnum(&e) || e.e_fwd)
		error("%%%s: value is not a constant", what);
	else if (!eol())
		error("extra characters at end of line: %s", lp);
	return(e.e_val);
}

/*
 * A line that begins with %.
 */
percent()
{
	char name[NAMESZ], num[16];
	register struct def *dp;
	register char *p;
	register n;
	long v;

	getname(name);
	skipb();
	if (strcmp(name, "ifdef") == 0 || strcmp(name, "ifndef") == 0 ||
	    strcmp(name, "if") == 0) {
		if (nif >= NIF)
			fatal("%%if nested too deeply", "");
		if (skipping)
			ifstate[nif] = I_OUTER;
		else if (name[2] == 0)
			ifstate[nif] = ppvalue(name) ? I_TAKE : I_SEEK;
		else {
			n = name[2] == 'n';
			getname(name);
			for (dp = defs; dp; dp = dp->d_next)
				if (strcmp(dp->d_name, name) == 0)
					break;
			ifstate[nif] = (dp != NULL) != n ? I_TAKE : I_SEEK;
		}
		nif++;
	} else if (strcmp(name, "elif") == 0) {
		if (nif == 0)
			error("%%elif without %%if", "");
		else if (ifstate[nif-1] == I_TAKE)
			ifstate[nif-1] = I_DONE;
		else if (ifstate[nif-1] == I_SEEK)
			ifstate[nif-1] = ppvalue(name) ? I_TAKE : I_SEEK;
	} else if (strcmp(name, "else") == 0) {
		if (nif == 0)
			error("%%else without %%if", "");
		else if (ifstate[nif-1] == I_TAKE)
			ifstate[nif-1] = I_DONE;
		else if (ifstate[nif-1] == I_SEEK)
			ifstate[nif-1] = I_TAKE;
	} else if (strcmp(name, "endif") == 0) {
		if (nif == 0)
			error("%%endif without %%if", "");
		else
			nif--;
	} else if (strcmp(name, "macro") == 0) {
		getname(name);
		defmacro(skipping ? (char *)NULL : name);
		return;
	} else if (strcmp(name, "rep") == 0) {
		v = skipping ? 0 : ppvalue(name);
		rep(v);
		return;
	} else if (strcmp(name, "endrep") == 0) {
		error("%%endrep without %%rep", "");
		return;
	} else if (skipping) {
		return;
	} else if (strcmp(name, "include") == 0) {
		if (*lp != '"') {
			error("%%include: missing file name", "");
			return;
		}
		for (p = ++lp; *p && *p != '"'; p++)
			;
		*p = 0;
		include(lp);
		return;
	} else if (strcmp(name, "define") == 0) {
		getname(name);
		define(name, lp, 0);
		return;
	} else if (strcmp(name, "assign") == 0) {
		getname(name);
		v = ppvalue(name);
		sprintf(num, "%ld", v);
		lp = num;
		define(name, lp, 0);
		return;
	} else {
		error("%%%s: unknown directive", name);
		return;
	}
	skipping = nif > 0 && ifstate[nif-1] != I_TAKE;
}

cmddef(s)
register char *s;
{
	register char *p;

	for (p = s; *p && *p != '='; p++)
		;
	if (*p)
		*p++ = 0;
	lp = p;
	define(s, p, 1);
}

/*
 * Define NAME as the rest of the line at lp, without any comment and
 * the blanks before it.  If the rest begins with a bracket, the names
 * in the brackets are NAME's parameters.
 */
define(name, text, keep)
char *name, *text;
{
	register struct def *dp;
	register char *p, *e;
	char param[NAMESZ];
	int np;
	char *pv[NPARAM];

	if (name[0] == 0) {
		error("%%define: missing name", "");
		return;
	}
	np = -1;
	if (*lp == '(') {
		lp++;
		for (np = 0; ; ) {
			skipb();
			if (*lp == ')')
				break;
			getname(param);
			if (param[0] == 0 || np >= NPARAM) {
				error("%%define %s: bad parameter list", name);
				return;
			}
			pv[np++] = save(param);
			skipb();
			if (*lp == ',')
				lp++;
		}
		lp++;
	}
	skipb();
	text = lp;
	for (p = e = text; *p && *p != '\n' && *p != ';'; p++)
		if (*p != ' ' && *p != '\t')
			e = p + 1;
	*e = 0;
	for (dp = defs; dp; dp = dp->d_next)
		if (strcmp(dp->d_name, name) == 0)
			break;
	if (dp == NULL) {
		dp = (struct def *)alloc(sizeof *dp);
		dp->d_name = save(name);
		dp->d_next = defs;
		defs = dp;
	}
	dp->d_text = save(text);
	dp->d_keep = keep;
	dp->d_nparam = np;
	while (--np >= 0)
		dp->d_param[np] = pv[np];
}

/*
 * Expand a %define that has parameters.  Its arguments, in brackets
 * after the name in the line, are at *pp; *pp is moved past them.
 * The define's text, with each parameter replaced by its argument, goes
 * into to, which has n bytes.  Return 0 if the name is not followed by
 * brackets, and so is not to be replaced.
 */
defargs(dp, pp, to, n)
register struct def *dp;
char **pp, *to;
{
	char args[LINESZ], name[NAMESZ];
	char *av[NPARAM];
	register char *p, *q;
	register i;
	int na, depth;
	char *s;

	p = *pp;
	while (*p == ' ' || *p == '\t')
		p++;
	if (*p != '(')
		return(0);
	p++;
	q = args;
	na = 0;
	av[na++] = q;
	for (depth = 0; *p && *p != '\n'; p++) {
		if (*p == '(')
			depth++;
		else if (*p == ')' && depth-- == 0)
			break;
		else if (*p == ',' && depth == 0) {
			*q++ = 0;
			if (na >= NPARAM)
				break;
			av[na++] = q;
			continue;
		}
		*q++ = *p;
	}
	*q = 0;
	if (*p != ')' || (dp->d_nparam == 0 ? args[0] != 0 :
	    na != dp->d_nparam)) {
		error("%s: wrong number of arguments", dp->d_name);
		return(0);
	}
	*pp = p + 1;
	q = to;
	for (s = dp->d_text; *s; ) {
		if (!idstart(*s)) {
			if (q >= to + n - 1)
				goto toolong;
			*q++ = *s++;
			continue;
		}
		lp = s;
		getname(name);
		s = lp;
		p = name;
		for (i = 0; i < dp->d_nparam; i++)
			if (strcmp(dp->d_param[i], name) == 0) {
				p = av[i];
				break;
			}
		if (strlen(p) >= to + n - q)
			goto toolong;
		strcpy(q, p);
		q += strlen(q);
	}
	*q = 0;
	return(1);
toolong:
	error("line too long", "");
	*to = 0;
	return(1);
}

/*
 * Replace each defined name in the line, from buf on, by its text.
 * Repeat on the result until no defined name is left.
 */
defsub(buf)
char *buf;
{
	register n;

	for (n = 0; defsub1(buf); )
		if (++n >= 16) {
			error("%%define refers to itself", "");
			break;
		}
}

defsub1(buf)
char *buf;
{
	char new[LINESZ], text[LINESZ];
	char name[NAMESZ];
	char *p;
	register char *q;
	register struct def *dp;
	char *s;
	int c, any, room;

	any = 0;
	room = line + LINESZ - buf;
	q = new;
	for (p = buf; (c = *p) != 0 && c != ';'; ) {
		if (q >= new + room - NAMESZ)
			goto toolong;
		if (c == '\'' || c == '"') {
			do {
				*q++ = *p++;
				if (q >= new + room - NAMESZ)
					goto toolong;
			} while (*p && *p != c);
			if (*p)
				*q++ = *p++;
			continue;
		}
		if (!idstart(c)) {
			*q++ = *p++;
			if (c >= '0' && c <= '9')
				while (idchar(*p))
					*q++ = *p++;
			continue;
		}
		lp = p;
		getname(name);
		p = lp;
		for (dp = defs; dp; dp = dp->d_next)
			if (dp->d_name[0] == name[0] &&
			    strcmp(dp->d_name, name) == 0)
				break;
		s = name;
		if (dp && dp->d_nparam >= 0) {
			if (defargs(dp, &p, text, sizeof text)) {
				s = text;
				any++;
			}
		} else if (dp) {
			s = dp->d_text;
			any++;
		}
		if (strlen(s) >= new + room - q)
			goto toolong;
		strcpy(q, s);
		q += strlen(q);
	}
	if (any == 0)
		return(0);
	*q++ = '\n';
	*q = 0;
	strcpy(buf, new);
	return(1);
toolong:
	error("line too long", "");
	return(0);
}

/*
 * %+ joins the two things on either side of it: vec %+ 3 is vec3.
 */
paste()
{
	register char *p, *q;
	register c;

	for (p = line; *p != '%'; p++)		/* most lines have none */
		if (*p == 0)
			return;
	for (p = q = line; (c = *p) != 0; ) {
		if (c == '\'' || c == '"') {
			do
				*q++ = *p++;
			while (*p && *p != c);
			if (*p)
				*q++ = *p++;
			continue;
		}
		if (c == ';')
			break;
		if (c == '%' && p[1] == '+') {
			while (q > line && (q[-1] == ' ' || q[-1] == '\t'))
				q--;
			for (p += 2; *p == ' ' || *p == '\t'; p++)
				;
			continue;
		}
		*q++ = *p++;
	}
	while (*p)
		*q++ = *p++;
	*q = 0;
}

/*
 * Read the lines up to the matching %endrep, and have them read n
 * times.
 */
rep(n)
long n;
{
	register struct frame *f;
	register struct mline *ml, **mlp;
	register char *p;
	struct mline *body;
	int depth;

	body = NULL;
	mlp = &body;
	for (depth = 0; ; ) {
		if (!rawline()) {
			error("%%rep without %%endrep", "");
			return;
		}
		stmt++;
		for (p = line; *p == ' ' || *p == '\t'; p++)
			;
		if (strncmp(p, "%rep", 4) == 0 && !idchar(p[4]))
			depth++;
		else if (strncmp(p, "%endrep", 7) == 0 && !idchar(p[7]) &&
		    depth-- == 0)
			break;
		if (n > 0) {
			ml = (struct mline *)alloc(sizeof *ml);
			ml->ml_text = save(line);
			ml->ml_next = NULL;
			*mlp = ml;
			mlp = &ml->ml_next;
		}
	}
	if (n <= 0 || body == NULL)
		return;
	if (nframe >= NFRAME)
		fatal("%%rep and macros nested too deeply", "");
	f = &frame[nframe++];
	f->f_body = f->f_line = body;
	f->f_count = n - 1;
	f->f_macro = 0;
}

/*
 * %macro NAME N: store the lines up to %endmacro.  With no name, only
 * skip them.
 */
defmacro(name)
char *name;
{
	register struct macro *mp;
	register struct mline *ml, **mlp;
	register char *p;

	mp = NULL;
	if (name) {
		mp = (struct macro *)alloc(sizeof *mp);
		mp->m_name = save(name);
		mp->m_body = NULL;
		mp->m_next = macros;
		macros = mp;
		mlp = &mp->m_body;
	}
	for (;;) {
		if (!rawline()) {
			error("%%macro without %%endmacro", "");
			return;
		}
		stmt++;
		for (p = line; *p == ' ' || *p == '\t'; p++)
			;
		if (strncmp(p, "%endmacro", 9) == 0)
			return;
		if (mp) {
			ml = (struct mline *)alloc(sizeof *ml);
			ml->ml_text = save(line);
			ml->ml_next = NULL;
			*mlp = ml;
			mlp = &ml->ml_next;
		}
	}
}

/*
 * If NAME is a macro, have its lines read next, with the rest of this
 * line as its arguments.
 */
macro(name)
char *name;
{
	register struct macro *mp;
	register struct frame *f;
	register char *p;
	register n;

	for (mp = macros; mp; mp = mp->m_next)
		if (strcmp(mp->m_name, name) == 0)
			break;
	if (mp == NULL)
		return(0);
	if (nframe >= NFRAME) {
		error("macros nested too deeply: %s", name);
		return(1);
	}
	f = &frame[nframe++];
	strcpy(f->f_args, lp);
	for (n = 0; n < 9; n++)
		f->f_arg[n] = "";
	p = f->f_args;
	for (n = 0; n < 9; n++) {
		while (*p == ' ' || *p == '\t')
			p++;
		if (*p == 0 || *p == '\n' || *p == ';')
			break;
		f->f_arg[n] = p;
		while (*p && *p != ',' && *p != '\n' && *p != ';')
			p++;
		if (*p == ',')
			*p++ = 0;
		else
			*p = 0;
	}
	while (*lp)
		lp++;
	f->f_body = f->f_line = mp->m_body;
	f->f_count = 0;
	f->f_macro = 1;
	return(1);
}

/*
 * Copy a line of a macro into line, with its arguments in place of %1
 * to %9.
 */
margsub(f, s)
register struct frame *f;
register char *s;
{
	register char *q, *a;

	for (q = line; *s; ) {
		if (*s == '%' && s[1] >= '1' && s[1] <= '9') {
			a = f->f_arg[s[1] - '1'];
			s += 2;
		} else
			a = NULL;
		if (q + (a ? strlen(a) : 1) >= line + LINESZ - 1) {
			error("line too long", "");
			break;
		}
		if (a) {
			strcpy(q, a);
			q += strlen(q);
			while (q > line && (q[-1] == ' ' || q[-1] == '\t'))
				q--;
		} else
			*q++ = *s++;
	}
	*q = 0;
}

/*
 * Error messages.  A message has at most one %s, for a string.
 */
error(s, a)
char *s, *a;
{
	if (nin > 0)
		fprintf(stderr, "%s:%u: ", inname[nin-1], inlno[nin-1]);
	else
		fprintf(stderr, "as: ");
	fprintf(stderr, s, a);
	fprintf(stderr, "\n");
	if (++nerr > 30)
		fatal("too many errors", "");
}

fatal(s, a)
char *s, *a;
{
	nerr = 0;
	error(s, a);
	if (pass == 2)
		unlink(outfile);
	exit(1);
}

/*
 * Memory, which is never given back.
 */
char *
alloc(n)
register n;
{
	register char *p;
	extern char *malloc();

	n = (n + sizeof(char *) - 1) & ~(sizeof(char *) - 1);
	if (n > nblk) {
		nblk = n > 1024 ? n : 1024;
		if ((blk = malloc(nblk)) == NULL)
			fatal("out of memory", "");
	}
	p = blk;
	blk += n;
	nblk -= n;
	return(p);
}

char *
save(s)
char *s;
{
	register char *p;

	p = alloc(strlen(s) + 1);
	strcpy(p, s);
	return(p);
}

/*
 * Symbols.
 */
struct sym *
lookup(name)
char *name;
{
	register struct sym *sp;
	register char *p;
	register unsigned h;
	unsigned num;
	int f;

	/*
	 * The symbols are written out in hash table order.  So the hash
	 * is kept to 16 bits, the size of an int on the 286, and the
	 * object is the same on whatever machine it is assembled.
	 */
	h = 0;
	for (p = name; *p; p++)
		h = (h * 31 + *p) & 0177777;
	h %= NHASH;
	f = labnum(name, &num);
	for (sp = hashtab[h]; sp; sp = sp->s_next)
		if (f ? (sp->s_flags & (FNUM|FLL)) == f && sp->s_num == num :
		    (sp->s_flags & FNUM) == 0 && strcmp(sp->s_name, name) == 0)
			return(sp);
	sp = (struct sym *)alloc(sizeof *sp);
	if (f)
		sp->s_num = num;
	else
		sp->s_name = save(name);
	sp->s_link = NULL;
	sp->s_value = 0;
	sp->s_stmt = 0;
	sp->s_index = -1;
	sp->s_sect = SUNDEF;
	sp->s_flags = f;
	p = name;
	if (*p == 'L' && p[1] == 'L')
		p++;
	if (*p == 'L' && p[1] >= '0' && p[1] <= '9')
		sp->s_flags |= FLOCAL;
	for (p = name; *p; p++)
		if (*p == '.')
			sp->s_flags |= FLOCAL;
	if (strcmp(name, "..start") == 0)
		sp->s_flags = FGLOBAL;
	sp->s_next = hashtab[h];
	hashtab[h] = sp;
	return(sp);
}

/*
 * Is the name a compiler label: L or LL and a number, written the way
 * the compiler writes it?  A file has hundreds of these.  Each is
 * stored by its number, not its name, which takes 14 bytes instead of
 * 20.  If so, return FNUM, plus FLL for LL, and put the number in *np.
 * Otherwise return 0.
 */
labnum(name, np)
register char *name;
unsigned *np;
{
	register unsigned n;
	register c, f;

	if (*name++ != 'L')
		return(0);
	f = FNUM;
	if (*name == 'L') {
		name++;
		f |= FLL;
	}
	if (*name < '0' || *name > '9' || *name == '0' && name[1])
		return(0);
	for (n = 0; (c = *name) >= '0' && c <= '9'; name++) {
		if (n > 6553 || n == 6553 && c > '5')
			return(0);
		n = n * 10 + c - '0';
	}
	if (c)
		return(0);
	*np = n;
	return(f);
}

/*
 * A symbol's name.
 */
char *
symname(sp)
register struct sym *sp;
{
	static char buf[8];

	if ((sp->s_flags & FNUM) == 0)
		return(sp->s_name);
	sprintf(buf, "%s%u", sp->s_flags & FLL ? "LL" : "L", sp->s_num);
	return(buf);
}

/*
 * Look up a name.  A name that begins with a single dot belongs to the
 * last label without a dot, and is looked up with that label's name in
 * front of it.
 */
struct sym *
symbol(name)
char *name;
{
	char full[2*NAMESZ];

	if (name[0] == '.' && name[1] != '.' && lastlab) {
		strcpy(full, symname(lastlab));
		strcat(full, name);
		return(lookup(full));
	}
	return(lookup(name));
}

/*
 * Give a symbol its value: as a label, or with SABS as an equ.  The
 * second pass must find every label at the address the first pass
 * gave it.
 */
defsym(sp, s, v)
register struct sym *sp;
unsigned v;
{
	if (pass == 1) {
		if (sp->s_stmt || sp->s_flags & (FEXTERN|FCOMMON)) {
			error("%s multiply defined", symname(sp));
			return;
		}
		sp->s_stmt = stmt;
		sp->s_sect = s;
		sp->s_value = v;
		if (s == STEXT) {
			if (textn)
				textn->s_link = sp;
			else
				text0 = sp;
			textn = sp;
		}
		return;
	}
	if (s == SABS)
		sp->s_value = v;
	else if (sp->s_sect != s || sp->s_value != v)
		fatal("%s: phase error between passes", symname(sp));
}

/*
 * Scanning.
 */
skipb()
{
	while (*lp == ' ' || *lp == '\t')
		lp++;
}

/*
 * For idstart and idchar (as.h): a letter, _, ., ? or @ can begin a
 * name.  After the first character, those, the digits, $, # and ~ can
 * follow.
 */
char	idtab[256];

setidtab()
{
	register char *s;

	for (s = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_.?@";
	    *s; s++)
		idtab[*s & 0377] = ID_START|ID_CHAR;
	for (s = "0123456789$#~"; *s; s++)
		idtab[*s & 0377] = ID_CHAR;
}

/*
 * Copy the name at lp into name, and move lp past it.
 */
getname(name)
char *name;
{
	register char *p;

	p = name;
	if (idstart(*lp))
		while (idchar(*lp)) {
			if (p < name + NAMESZ - 1)
				*p++ = *lp;
			lp++;
		}
	*p = 0;
}

/*
 * Copy a name in lower case.  This is for the assembler's own words,
 * which may be written in either case.
 */
lower(to, from)
register char *to, *from;
{
	register c;

	while ((c = *from++) != 0)
		*to++ = c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
	*to = 0;
}

/*
 * Is the line at its end?
 */
eol()
{
	skipb();
	return(*lp == 0 || *lp == '\n' || *lp == ';' || *lp == '\r');
}

/*
 * A line: any labels, and then an instruction or a directive.
 */
statement()
{
	char name[NAMESZ], low[NAMESZ];
	register struct insn *ip;
	register struct sym *sp;
	struct expr e;
	struct jump __far *jp;
	char *p;
	long n;
	int c;

	for (;;) {
		if (eol())
			return;
		if (!idstart(*lp)) {
			error("syntax error: %s", lp);
			return;
		}
		getname(name);
		skipb();
		lower(low, name);
		ip = NULL;
		if (*lp != ':') {
			ip = findinsn(low);
			if (ip == NULL && macros && macro(name))
				return;
		}
		if (ip)
			break;
		/* a label, or a name for a value */
		c = *lp == ':';
		if (c)
			lp++;
		skipb();
		p = lp;
		if (idstart(*lp)) {
			getname(low);
			lower(low, low);
			if (strcmp(low, "equ") == 0) {
				expr(&e);
				if (e.e_sect != SABS || e.e_seg)
					error("%s: equ value is not a constant",
					    name);
				sp = symbol(name);
				defsym(sp, SABS, (unsigned)e.e_val);
				break;
			}
			lp = p;
		}
		/* a word alone with no colon is more likely an
		   unknown instruction than a label */
		if (!c && eol()) {
			error("%s: unknown instruction", name);
			return;
		}
		sp = symbol(name);
		if (name[0] != '.' || name[1] == '.')
			lastlab = sp;
		defsym(sp, sect, loc[sect]);
	}
	if (ip) {
		if (ip->i_class == C_TIMES) {
			here = loc[sect];
			usedhere = 0;
			expr(&e);
			if (e.e_sect != SABS || e.e_fwd || e.e_val < 0) {
				error("times: bad count", "");
				return;
			}
			/* times 510-($-$$): the count gets smaller by as
			   much as the jumps before it grow (relax) */
			if (usedhere && sect == STEXT) {
				if (pass == 1) {
					jp = newjump();
					jp->j_kind = J_FILL;
					if (nexsym == 1)
						jp->j_sym = exsym;
				} else
					nextjump();
			}
			skipb();
			getname(low);
			lower(low, low);
			ip = findinsn(low);
			if (ip == NULL || ip->i_class == C_TIMES) {
				error("times: missing instruction", "");
				return;
			}
			p = lp;
			for (n = e.e_val; n > 0; n--) {
				lp = p;
				assemble(ip);
			}
		} else
			assemble(ip);
	}
	if (!eol())
		error("extra characters at end of line: %s", lp);
}

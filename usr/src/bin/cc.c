#if !defined(lint) && defined(DOSCCS)
static	char sccsid[] = "@(#)cc.c 5.3 (2.11BSD) 2026/11/26";
#endif

/*
 * cc - front end for C compiler
 *
 * 80286 (#ifdef i286): a program uses one of three memory models
 * (docs/memory-model.md).  The small model is the default.  In the
 * medium model, -mm, functions are called far.  In the large model,
 * -ml, all pointers are far as well.  cc tells the compiler's passes,
 * the assembler and the loader which model to use.  Each model has its
 * own start-up code and libraries: the small model's are in /lib and
 * /usr/lib, the medium's in /lib/m and /usr/lib/m, and the large's in
 * /lib/l and /usr/lib/l.  The loader looks for them there.  The second
 * pass is told the name of the segment for the file's functions, which
 * is named after the file.  The assembler has no -V or -u.  Every
 * program has its text separate from its data, and an undefined name
 * must be declared external, which the second pass does.  An assembly
 * file gets FAR defined in the medium and large models, and FARDATA
 * too in the large model.  The C library's own assembly files use
 * these (lib/libc/i286/crt/DEFS.inc).  DEFS.inc is installed in
 * /usr/include.  The assembler is told to look for the files that such
 * a file includes in /usr/include first, then in the -I directories.
 * In the large model the preprocessor gets __LARGE__ defined, which
 * the headers test to learn the model.  It also gets NULL defined as
 * 0L, which is four bytes, the size of a pointer.  That matters where
 * NULL is passed to a function with no prototype.  In the medium model
 * the preprocessor gets __MEDIUM__ defined.
 *
 * Profiling, -p, works only in the small model.  The system records
 * where a program spends its time by IP alone (profil(2)), which does
 * not say which code segment IP was in.  With -p the start-up code is
 * /lib/mcrt0.o, whether -p comes before -ms or after it, and the
 * library is /usr/lib/libc_p.a, as on the PDP-11.
 *
 * c2 holds a whole function in memory.  When a function is too long
 * for c2's data segment, c2 reports that it has no space for it.  The
 * file is then given to /lib/c2l, the same program built for the large
 * model, which is slower but has the memory.
 *
 * With -nd=NAME, a file's data does not go in the program's data
 * segment, which is also the stack segment.  It goes in segments of its
 * own, NAME_DATA and NAME_BSS, in the group NAME_GROUP.  The first pass
 * is told that SS is not the data segment (-S), and the second pass is
 * told the name (-NNAME).  The kernel's networking code is compiled
 * this way (sys/PC/Makefile).
 */
#include <sys/param.h>
#include <stdio.h>
#include <ctype.h>
#include <signal.h>
#include <sys/dir.h>
#include <time.h>

char	*cpp = "/lib/cpp";
char	*ccom = "/lib/c0";
char	*ccom1 = "/lib/c1";
char	*c2 = "/lib/c2";
#ifdef i286
char	*c2big = "/lib/c2l";	/* c2 built for the large model */
#endif
char	*as = "/bin/as";
char	*ld = "/bin/ld";
char	*crt0 = "/lib/crt0.o";
#ifdef i286
int	medium;			/* -mm, or -ml */
int	large;			/* -ml */
char	*ndata;			/* -nd=NAME: -NNAME, for c1 */
char	*textseg();
#endif

char	tmp0[30];		/* big enough for /tmp/ctm%05.5d */
char	*tmp1, *tmp2, *tmp3, *tmp4, *tmp5;
char	*outfile;
char	*savestr(), *strspl(), *setsuf();
void	idexit();
char	**av, **clist, **llist, **plist;
int	cflag, eflag, oflag, pflag, sflag, wflag, exflag, proflag;
int	Mflag, debug;
int	exfail;
int	quiet;			/* callsys: send the program's errors to
				   /dev/null */
char	*chpass;
char	*npassname;

int	nc, nl, np, nxo, na;

#define	cunlink(s)	if (s) unlink(s)

main(argc, argv)
	char **argv;
{
	time_t tid;
	char *t, *ctbuf;
	char *assource;
	int i, j, c, c2fail;

	/* ld currently adds upto 5 args; 10 is room to spare */
	av = (char **)calloc(argc+10, sizeof (char **));
	clist = (char **)calloc(argc, sizeof (char **));
	llist = (char **)calloc(argc, sizeof (char **));
	plist = (char **)calloc(argc+4, sizeof (char **));
	for (i = 1; i < argc; i++) {
		if (*argv[i] == '-') switch (argv[i][1]) {

		case 'S':
			sflag++;
			cflag++;
			continue;
		case 'o':
			if (++i < argc) {
				outfile = argv[i];
				switch (getsuf(outfile)) {

				case 'c':
					error("-o would overwrite %s",
					    outfile);
					exit(8);
				}
			}
			continue;
		case 'O':
			oflag++;
			continue;
		case 'p':
			proflag++;
			crt0 = "/lib/mcrt0.o";
			if (argv[i][2] == 'g')
				crt0 = "/usr/lib/gcrt0.o";
			continue;
		case 'w':
			wflag++;
			continue;
		case 'E':
			exflag++;
		case 'P':
			pflag++;
			plist[np++] = argv[i];
		case 'c':
			cflag++;
			continue;
		case 'M':
			exflag++;
			pflag++;
			Mflag++;
			/* and fall through */
		case 'D':
		case 'I':
		case 'U':
		case 'C':
			plist[np++] = argv[i];
			continue;
		case 'L':
			llist[nl++] = argv[i];
			continue;
		case 't':
			if (chpass)
				error("-t overwrites earlier option", (char *)0);
			chpass = argv[i]+2;
			if (chpass[0]==0)
				chpass = "012p";
			continue;
		case 'B':
			if (npassname)
				error("-B overwrites earlier option", (char *)0);
			npassname = argv[i]+2;
			if (npassname[0]==0)
				npassname = "/usr/c/";
			continue;
		case 'd':
			if (argv[i][2] == '\0') {
				debug++;
				continue;
			}
			continue;
#ifdef i286
		case 'm':
			if (argv[i][2] == 'm' && argv[i][3] == 0) {
				medium = 1;
				large = 0;
			} else if (argv[i][2] == 'l' && argv[i][3] == 0) {
				medium = large = 1;
			} else if (argv[i][2] == 's' && argv[i][3] == 0) {
				medium = large = 0;
			} else {
				error("%s: the models are -ms, -mm and -ml",
				    argv[i]);
				exit(8);
			}
			continue;
		case 'n':
			if (strncmp(argv[i], "-nd=", 4) == 0 && argv[i][4]) {
				ndata = strspl("-N", argv[i]+4);
				continue;
			}
			break;
#endif
		}
		t = argv[i];
		c = getsuf(t);
		if (c=='c' || c=='s' || exflag) {
			clist[nc++] = t;
			t = setsuf(t, 'o');
		}
		if (nodup(llist, t)) {
			llist[nl++] = t;
			if (getsuf(t)=='o')
				nxo++;
		}
	}
#ifdef i286
	if (proflag && medium) {
		error("-p: profiling is of the small model alone", (char *)0);
		exit(8);
	}
	if (!proflag)
		crt0 = large ? "/lib/l/crt0.o" : medium ? "/lib/m/crt0.o" :
		    "/lib/crt0.o";
#endif
	if (npassname && chpass ==0)
		chpass = "012p";
	if (chpass && npassname==0)
		npassname = "/usr/new/";
	if (chpass)
	for (t=chpass; *t; t++) {
		switch (*t) {

		case '0':
			ccom = strspl(npassname, "c0");
			continue;
		case '1':
			ccom1 = strspl(npassname, "c1");
			continue;
		case '2':
			c2 = strspl(npassname, "c2");
#ifdef i286
			c2big = strspl(npassname, "c2l");
#endif
			continue;
		case 'p':
			cpp = strspl(npassname, "cpp");
			continue;
		}
	}
	if (nc==0)
		goto nocom;
	if (signal(SIGINT, SIG_IGN) != SIG_IGN)
		signal(SIGINT, idexit);
	if (signal(SIGTERM, SIG_IGN) != SIG_IGN)
		signal(SIGTERM, idexit);
	if (signal(SIGHUP, SIG_IGN) != SIG_IGN)
		signal(SIGHUP, idexit);
	if (pflag==0)
		sprintf(tmp0, "/tmp/ctm%05.5d", getpid());
	tmp1 = strspl(tmp0, "1");
	tmp2 = strspl(tmp0, "2");
	tmp3 = strspl(tmp0, "3");
	if (pflag==0)
		tmp4 = strspl(tmp0, "4");
	if (oflag)
		tmp5 = strspl(tmp0, "5");

	for (i=0; i<nc; i++) {
		if (nc > 1 && !Mflag) {
			printf("%s:\n", clist[i]);
			fflush(stdout);
		}
		if (!Mflag && getsuf(clist[i]) == 's') {
			assource = clist[i];
			goto assemble;
		} else
			assource = tmp3;
		if (pflag)
			tmp4 = setsuf(clist[i], 'i');
		av[0] = "cpp";
		na = 1;
#ifdef i286
		if (large) {
			av[na++] = "-D__LARGE__";
			av[na++] = "-DNULL=0L";
		} else if (medium)
			av[na++] = "-D__MEDIUM__";
#endif
		for (j = 0; j < np; j++)
			av[na++] = plist[j];
		av[na++] = clist[i];
		if (!exflag)
			av[na++] = tmp4;
		av[na++] = 0;
		if (callsys(cpp, av)) {
			exfail++;
			eflag++;
		}
		if (pflag || exfail) {
			cflag++;
			continue;
		}
		if (sflag) {
			if (nc==1 && outfile)
				tmp3 = outfile;
			else
				tmp3 = setsuf(clist[i], 's');
			assource = tmp3;
		}
		av[0] = "c0";
		av[1] = tmp4; av[2] = tmp1; av[3] = tmp2; na = 4;
		if (proflag)
			av[na++] = "-P";
		if (wflag)
			av[na++] = "-w";
#ifdef i286
		if (medium)
			av[na++] = large ? "-L" : "-M";
		if (ndata)
			av[na++] = "-S";
#endif
		av[na] = 0;
		if (callsys(ccom, av)) {
			cflag++;
			eflag++;
			continue;
		}
		av[0] = "c1"; av[1] = tmp1; av[2] = tmp2;
		av[3] = oflag ? tmp5 : tmp3;
		na = 4;
#ifdef i286
		if (medium)
			av[na++] = textseg(clist[i]);
		if (ndata)
			av[na++] = ndata;
#endif
		av[na] = 0;
		if (callsys(ccom1, av)) {
			cflag++;
			eflag++;
			continue;
		}
		if (oflag) {
			av[0] = "c2"; av[1] = tmp5; av[2] = tmp3; av[3] = 0;
#ifdef i286
			/*
			 * c2's errors are not shown.  When c2 fails, c2l gets
			 * the file and reports any error c2 would have, except
			 * running out of space for a function: c2l has the
			 * space.
			 */
			quiet = 1;
			c2fail = callsys(c2, av);
			quiet = 0;
			if (c2fail && callsys(c2big, av)) {
#else
			if (callsys(c2, av)) {
#endif
				unlink(tmp3);
				tmp3 = assource = tmp5;
			} else
				unlink(tmp5);
		}
		if (sflag)
			continue;
	assemble:
		cunlink(tmp1); cunlink(tmp2); cunlink(tmp4);
#ifdef i286
		av[0] = "as";
		av[1] = large ? "-ml" : medium ? "-mm" : "-ms";
		av[2] = medium ? "-DFAR" : "-DNEAR";
		na = 3;
		if (large)
			av[na++] = "-DFARDATA";
		if (assource == clist[i]) {
			/* DEFS.inc first, then the file's own includes */
			av[na++] = "-I/usr/include";
			for (j = 0; j < np; j++)
				if (plist[j][1] == 'I')
					av[na++] = plist[j];
		}
#else
		av[0] = "as"; av[1] = "-V";
		av[2] = "-u"; na = 3;
#endif
		av[na++] = "-o";
		if (cflag && nc==1 && outfile)
			av[na++] = outfile;
		else
			av[na++] = setsuf(clist[i], 'o');
		av[na++] = assource;
		av[na] = 0;
		if (callsys(as, av) > 1) {
			cflag++;
			eflag++;
			continue;
		}
	}
nocom:
	if (cflag==0 && nl!=0) {
		i = 0;
#ifdef i286
		av[0] = "ld"; av[2] = crt0;
		av[1] = large ? "-ml" : medium ? "-mm" : "-ms";
		na = 3;
#else
		av[0] = "ld"; av[1] = "-X"; av[2] = crt0; na = 3;
#endif
		if (outfile) {
			av[na++] = "-o";
			av[na++] = outfile;
		}
		while (i < nl)
			av[na++] = llist[i++];
		if (proflag)
			av[na++] = "-lc_p";
		else
			av[na++] = "-lc";
		av[na++] = 0;
		eflag |= callsys(ld, av);
		if (nc==1 && nxo==1 && eflag==0)
			unlink(setsuf(clist[0], 'o'));
	}
	dexit();
}

void
idexit()
{

	eflag = 100;
	dexit();
}

dexit()
{

	if (!pflag) {
		cunlink(tmp1);
		cunlink(tmp2);
		if (sflag==0)
			cunlink(tmp3);
		cunlink(tmp4);
		cunlink(tmp5);
	}
	exit(eflag);
}

error(s, x)
	char *s, *x;
{
	FILE *diag = exflag ? stderr : stdout;

	fprintf(diag, "cc: ");
	fprintf(diag, s, x);
	putc('\n', diag);
	exfail++;
	cflag++;
	eflag++;
}

getsuf(as)
char as[];
{
	register int c;
	register char *s;
	register int t;

	s = as;
	c = 0;
	while (t = *s++)
		if (t=='/')
			c = 0;
		else
			c++;
	s -= 3;
	if (c <= MAXNAMLEN && c > 2 && *s++ == '.')
		return (*s);
	return (0);
}

char *
setsuf(as, ch)
	char *as;
{
	register char *s, *s1;

	s = s1 = savestr(as);
	while (*s)
		if (*s++ == '/')
			s1 = s;
	s[-1] = ch;
	return (s1);
}

callsys(f, v)
	char *f, **v;
{
	int t, status;
	char **cpp;

	if (debug) {
		fprintf(stderr, "%s:", f);
		for (cpp = v; *cpp != 0; cpp++)
			fprintf(stderr, " %s", *cpp);
		fprintf(stderr, "\n");
	}
	t = vfork();
	if (t == -1) {
		printf("No more processes\n");
		return (100);
	}
	if (t == 0) {
		if (quiet) {
			close(2);
			open("/dev/null", 1);
		}
		execv(f, v);
		printf("Can't find %s\n", f);
		fflush(stdout);
		_exit(100);
	}
	while (t != wait(&status))
		;
	if ((t=(status&0377)) != 0 && t!=14) {
		if (t!=2) {
			printf("Fatal error in %s\n", f);
			eflag = 8;
		}
		dexit();
	}
	return ((status>>8) & 0377);
}

nodup(l, os)
	char **l, *os;
{
	register char *t, *s;
	register int c;

	s = os;
	if (getsuf(s) != 'o')
		return (1);
	while (t = *l++) {
		while (c = *s++)
			if (c != *t++)
				break;
		if (*t==0 && c==0)
			return (0);
		s = os;
	}
	return (1);
}

#ifdef i286
/*
 * The flag that tells the second pass the segment for the file's
 * functions: -M and the segment's name in the medium model, or -L and
 * the name in the large model.  The name is the file's base name
 * without its one-letter suffix (.c), with each character that is not
 * a letter or digit changed to _, and then _TEXT.  A name that starts
 * with a digit gets a _ in front.
 */
char *
textseg(file)
	char *file;
{
	char buf[MAXNAMLEN + 12];
	register char *s, *t;

	for (s = t = file; *s; )
		if (*s++ == '/')
			t = s;
	s = buf;
	*s++ = '-';
	*s++ = large ? 'L' : 'M';
	if (isdigit(*t))
		*s++ = '_';
	while (*t && s < &buf[MAXNAMLEN]) {
		if (*t == '.' && t[1] && t[2] == 0)
			break;
		*s++ = isalnum(*t) ? *t : '_';
		t++;
	}
	strcpy(s, "_TEXT");
	return (savestr(buf));
}
#endif

#define	NSAVETAB	1024
char	*savetab;
int	saveleft;

char *
savestr(cp)
	register char *cp;
{
	register int len;

	len = strlen(cp) + 1;
	if (len > saveleft) {
		saveleft = NSAVETAB;
		if (len > saveleft)
			saveleft = len;
		savetab = (char *)malloc(saveleft);
		if (savetab == 0) {
			fprintf(stderr, "ran out of memory (savestr)\n");
			exit(1);
		}
	}
	strncpy(savetab, cp, len);
	cp = savetab;
	savetab += len;
	saveleft -= len;
	return (cp);
}

char *
strspl(left, right)
	char *left, *right;
{
	char buf[BUFSIZ];

	strcpy(buf, left);
	strcat(buf, right);
	return (savestr(buf));
}

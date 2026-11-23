/*	e.h	4.2	83/02/12	*/

#include <stdio.h>

#define	FATAL	1
#define	ROM	'1'
#ifndef NEQN
#define	ITAL	'2'
#define	BLD	'3'
#else NEQN
#define	ITAL	'1'
#define	BLD	'1'
#endif NEQN

#ifndef NEQN
#define	VERT(n)	((((n)+1)/3)*3)
#else NEQN
#define	VERT(n)	(20 * (n))
#endif NEQN
#define	EFFPS(p)	((p) >= 6 ? (p) : 6)

extern int	dbg;
extern int	ct;
extern int	lp[];
extern int	used[];	/* available registers */
extern int	ps;	/* dflt init pt size */
extern int	deltaps;	/* default change in ps */
extern int	gsize;	/* global size */
extern int	gfont;	/* global font */
extern int	ft;	/* dflt font */
extern FILE	*curfile;	/* current input file */
extern int	ifile;	/* input file number */
extern int	linect;	/* line number in current file */
extern int	eqline;	/* line where eqn started */
extern int	svargc;
extern char	**svargv;
extern int	eht[];
extern int	ebase[];
extern int	lfont[];
extern int	rfont[];
/*
 * yacc's values hold pointers to strings as well as numbers.  The type
 * is an int, as on the 286, or a long where a pointer is a long (the eqn
 * that formats eqn(1) on the machine that builds the system).
 */
#ifndef YYSTYPE
#define YYSTYPE int
#endif
extern YYSTYPE	yyval;
extern YYSTYPE	*yypv;
extern YYSTYPE	yylval;
extern int	eqnreg, eqnht;
extern int	lefteq, righteq;
extern int	lastchar;	/* last character read by lex */
extern int	markline;	/* 1 if this EQ/EN contains mark or lineup */

typedef struct s_tbl {
	char	*name;
	char	*defn;
	struct s_tbl *next;
} tbl;

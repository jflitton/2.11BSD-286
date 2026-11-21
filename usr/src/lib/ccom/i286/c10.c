/*
 *	C compiler, part 2, for the 80286: the code generator
 *
 * This replaces the PDP-11 compiler's c10.c and its code tables
 * (../c10.c, ../optable).  Those tables are written for a machine
 * whose registers are all alike: any of them can hold a value, index
 * memory or be half of a long.  The 286's registers are not alike:
 *
 *	AX	the value of an expression; with DX above it, a long
 *	BX	the address of whatever is reached through a pointer
 *	CX	the second operand, when it cannot be used where it is;
 *		the count of a shift; with BX below it, a second long
 *	DX	the high word of a long, of a product and of a dividend
 *	SI, DI	register variables
 *	BP	the frame
 *
 * So no registers are allocated here.  An expression is compiled into
 * AX, and the quality of the code depends on how its operands are
 * reached.  An operand may be:
 *
 *	direct (adrble): a constant, an address or a variable, which an
 *	    instruction takes as it stands;
 *	easy: computable in any one register, changing no other register
 *	    but BX, as a sum of such things is, or what a simple pointer
 *	    points at (greg);
 *	anything else, which is compiled into AX, and saved on the stack
 *	    if AX is needed before the operand is used.
 *
 * Something reached through a pointer is made an operand by putting the
 * pointer in BX.  Its tree is then rewritten in place as the variable
 * [bx+n] (bxform, gaddr).
 *
 * Here a far pointer is a long, except for the few operators that are
 * its own (c1.h).  Something reached through a far pointer is made an
 * operand by putting the pointer in ES:BX.  It is then the variable
 * [es:bx+n].  ES lasts no longer than BX: code that leaves BX alone
 * also leaves ES alone.
 *
 * Floating point uses the 287, and is in c14.c.
 *
 * The output is for NASM.  Data is near.  Functions are near in the
 * small model.  With -M, the medium model, they are far, and each
 * file's functions are in a segment of their own, named by the text
 * after the -M.
 *
 * -L in place of -M gives the large model.  Its functions are as in the
 * medium model, and all its pointers are far (../c0.h).  The first pass
 * has handled the pointers.  What is left for this pass is that DS
 * does not hold the program's data.  DS is loaded with whatever segment
 * is being pointed at, by the C library's assembly as by anything else,
 * and a function need not restore it (lib/libc/i286/crt/DEFS.inc).  The
 * program's own data is in the stack's segment.  So its variables, and
 * whatever a near pointer points at, are reached through SS (pname).
 * The address of such a variable is made far with SS as its segment.
 */

#include "c1.h"

char	maprel[] = {	EQUAL, NEQUAL, GREATEQ, GREAT, LESSEQ,
			LESS, GREATQP, GREATP, LESSEQP, LESSP
};

char	notrel[] = {	NEQUAL, EQUAL, GREAT, GREATEQ, LESS,
			LESSEQ, GREATP, GREATQP, LESSP, LESSEQP
};

struct tconst czero = { CON, INT, 0};
struct tconst cone  = { CON, INT, 1};

char	*rname[] = { "ax", "bx", "cx", "di", "si", "bp", "dx" };
char	*bname[] = { "al", "bl", "cl", "?", "?", "?", "dl" };

int	isn	= 10000;

main(argc, argv)
int	argc;
char	*argv[];
{
	char	buf1[BUFSIZ],
		buf2[BUFSIZ];
	static char fsname[64];
	static char nsnames[3][40];
	char	*grpname;
	int	i;

	if (argc<4) {
		error("Arg count");
		exit(1);
	}
	textseg = "_TEXT";
	dseg = "ds";
	ovr = "";
	sovr = "";
	datseg = "_DATA";
	bssseg = "_BSS";
	grpname = "DGROUP";
	for (i = 4; i < argc && argv[i][0]=='-'; i++) {
		switch (argv[i][1]) {

		case 'L':
			lflag++;
			dseg = "ss";
			ovr = "ss:";
			sovr = "ss:";
		case 'M':
			mflag++;
			textseg = argv[i]+2;
			break;

		/*
		 * -NNAME: the data segment is NAME_DATA and the bss is
		 * NAME_BSS, in the group NAME_GROUP.  That group is a
		 * segment of its own, not the stack's, so DS is not SS,
		 * as in the kernel's network code (docs/network.md).  A
		 * variable with no initial value is defined there, not
		 * made common.
		 */
		case 'N':
			ssflag++;
			sovr = "ss:";
			if (strlen(argv[i]+2) + 7 > sizeof nsnames[0])
				break;
			sprintf(nsnames[0], "%s_DATA", argv[i]+2);
			sprintf(nsnames[1], "%s_BSS", argv[i]+2);
			sprintf(nsnames[2], "%s_GROUP", argv[i]+2);
			datseg = nsnames[0];
			bssseg = nsnames[1];
			grpname = nsnames[2];
			break;
		}
	}
	/*
	 * Far variables go in a segment of the file's own, named like
	 * its code segment: NAME_TEXT gives NAME_FAR.  In the small
	 * model the code segment is not named for the file, so far
	 * variables go in FAR_DATA, which every file shares.
	 */
	farseg = "FAR_DATA";
	if (mflag && (i = strlen(textseg)) > 5 && i < sizeof fsname
	 && strcmp(textseg + i - 5, "_TEXT") == 0) {
		strncpy(fsname, textseg, i - 5);
		strcpy(fsname + i - 5, "_FAR");
		farseg = fsname;
	}
	if (freopen(argv[1], "r", stdin)==NULL) {
		error("Missing temp file");
		exit(1);
	}
	setbuf(stdin,buf1);	/* sbrk problems */
	if ((freopen(argv[3], "w", stdout)) == NULL) {
		error("Can't create the output");
		exit(1);
	}
	setbuf(stdout,buf2);	/* sbrk problems */
	funcbase = curbase = coremax = sbrk(0);
	printf("\tbits\t16\n\tcpu\t286\n");
	printf("\tsegment\t%s public align=2 class=CODE\n", textseg);
	printf("\tsegment\t%s public align=2 class=%s\n", datseg,
	    ssflag? "FAR_DATA": "DATA");
	printf("\tsegment\t%s public align=2 class=%s\n", bssseg,
	    ssflag? "FAR_DATA": "BSS");
	printf("\tgroup\t%s %s %s\n", grpname, datseg, bssseg);
	getree();
	/*
	 * tack on the string file.
	 */
	sect(DATA);
	if (*argv[2] != '-') {
		if (freopen(argv[2], "r", stdin)==NULL) {
			error("Missing temp file");
			exit(1);
		}
		setbuf(stdin,buf1);	/* sbrk problems */
		getree();
	}
	xrefs();
	if (totspace >= (unsigned)56000)
		werror("possibly too much data");
	exit(nerror!=0);
}

/*
 * Compile the tree for the context ctx:
 *	FOREFF	for its side effects only
 *	FORREG	for its value, left in AX, or in DX:AX if long
 *	FORCC	for the flags: as comparing its value with zero sets
 *		them, or, for a comparison, as that comparison sets them
 *	FORSP	for its value, which is pushed
 * The code may change AX, BX, CX, DX and the flags.  Apart from the
 * value for FORSP, it pops whatever it pushes.
 */
rcexpr(atree, ctx)
union tree *atree;
{
	register union tree *tree;
	register r;

again:
	if ((tree = atree)==NULL)
		return;
	if (tree->t.type==VOID) {
		if (ctx!=FOREFF)
			error("Illegal use of void");
		tree->t.type = INT;
	}
	/*
	 * fieldselect(...) : if only the effect is wanted,
	 * ignore the select, otherwise
	 * do the shift and mask.
	 */
	if (tree->t.op == FSELT) {
		if (ctx==FOREFF)
			atree = tree = tree->t.tr1;
		else {
			tree->t.op = FSEL;
			atree = tree = optim(tree);
		}
	}
	switch (tree->t.op) {

	/*
	 * Structure assignments
	 */
	case STRASG:
		strasg(tree);
		return;

	/*
	 * An initializing expression
	 */
	case INIT:
		tree = optim(tree);
		doinit(tree->t.type, tree->t.tr1);
		return;

	/*
	 * Put the value of an expression in AX or DX:AX,
	 * for a switch or a return
	 */
	case RFORCE:
		rcexpr(tree->t.tr1, FORREG);
		return;

	/*
	 * sequential execution
	 */
	case SEQNC:
		rcexpr(tree->t.tr1, FOREFF);
		atree = tree->t.tr2;
		goto again;

	/*
	 * Try to change * to shift.
	 */
	case TIMES:
	case ASTIMES:
		atree = tree = pow2(tree);
	}
	/*
	 * Try to find postfix ++ and -- operators that can be
	 * pulled out and done after the rest of the expression.
	 * They are done with instructions that change the flags.
	 */
	if (ctx!=FORCC && (opdope[tree->t.op]&LEAF)==0) {
		if (delay(&atree, ctx)) {
			tree = atree;
			ctx = FOREFF;
		}
	}
	r = gexpr(tree, ctx);
	if (r==DONE)
		return;
	switch (ctx) {

	case FORSP:
		if (LNG(tree->t.type))
			printf("\tpush\tdx\n");
		printf("\tpush\tax\n");
		return;

	case FORCC:
		if (r==INREG) {
			printf("\ttest\tax,ax\n");
			r = CCLOGIC;
		}
		ccof = r==CCARITH;
		return;
	}
}

/*
 * Compile the tree for the context.  The value is left in AX or DX:AX,
 * with two exceptions.  If gexpr returns DONE, rcexpr has nothing more
 * to do.  If the context is FORCC, the value returned says how the
 * flags are set.
 */
gexpr(tree, ctx)
register union tree *tree;
{
	register union tree *l, *r;
	register op;
	int type, lbl, lbl2, n;

	op = tree->t.op;
	type = tree->t.type;
	/*
	 * When the value of a relational or a logical expression is
	 * desired, more work must be done.
	 */
	if ((opdope[op]&RELAT || op==LOGAND || op==LOGOR || op==EXCLA)
	 && ctx!=FORCC) {
		cbranch(tree, lbl = isn++, 1);
		printf("\txor\tax,ax\n");
		branch(lbl2 = isn++, 0, 0);
		label(lbl);
		printf("\tmov\tax,1\n");
		label(lbl2);
		return(INREG);
	}
	/*
	 * Floating point uses the 287 (c14.c).  cbranch has already
	 * handled the comparisons.
	 */
	if (isfloat(tree)) {
		if (opdope[op]&RELAT)
			error("Compiler error: gexpr");
		return(gfloat(tree, ctx));
	}
	if (opdope[op]&RELAT)
		return(grel(tree));
	l = tree->t.tr1;
	if (opdope[op]&BINARY)
		r = tree->t.tr2;
	switch (op) {

	case QUEST:
		if (ctx!=FOREFF)
			ctx = FORREG;
		cbranch(l, lbl = isn++, 0);
		rcexpr(r->t.tr1, ctx);
		branch(lbl2 = isn++, 0, 0);
		label(lbl);
		rcexpr(r->t.tr2, ctx);
		label(lbl2);
		return(ctx==FOREFF? DONE: INREG);

	/*
	 * Operands an instruction takes directly
	 */
	case AMPER:
		if (!adrble(tree))
			break;
	case NAME:
	case CON:
	case LCON:
		return(gleaf(tree, ctx));

	case STAR:
	case FSTAR:
	case AUTOI:
	case AUTOD:
		gaddr(tree);
		return(gleaf(tree, ctx));

	/*
	 * A far pointer plus or minus an int: only the offset changes.
	 */
	case FPLUS:
	case FMINUS:
		if (ctx==FOREFF) {
			rcexpr(l, FOREFF);
			rcexpr(r, FOREFF);
			return(DONE);
		}
		faradd(tree);
		return(INREG);

	case ASFPLUS:
	case ASFMINUS:
		return(gasgfar(tree, ctx));

	/*
	 * A near pointer made far.  The segment is the data segment,
	 * or the code segment if it points to a function.  This holds
	 * for a null pointer too, as with the cross compiler.  Only the
	 * constant 0 becomes a far null pointer, and the first pass
	 * has handled that.
	 */
	case NTOF:
	case CTOF:
		rcexpr(l, FORREG);
		printf("\tmov\tdx,%s\n", op==NTOF? dseg: "cs");
		return(INREG);

	/*
	 * The address of a far variable made far: the segment is the
	 * variable's own.
	 */
	case XTOF:
		rcexpr(l, FORREG);
		printf("\tmov\tdx,seg ");
		pbase(xbase(l));
		putchar('\n');
		return(INREG);

	/*
	 * A pointer into SS, or into the based segment, made far.
	 */
	case STOF:
		rcexpr(l, FORREG);
		printf("\tmov\tdx,ss\n");
		return(INREG);

	case BTOF:
		rcexpr(l, FORREG);
		printf("\tmov\tdx,%s\n", basedseg);
		return(INREG);

	/*
	 * Conversions
	 */
	case LOAD:
		rcexpr(l, FORREG);
		return(INREG);

	case ITOC:
		rcexpr(l, FORREG);
		printf("\tcbw\n");
		return(INREG);

	case LTOI:
		rcexpr(l, FORREG);
		return(INREG);

	case FTOI:
	case FTOL:
		ffix(tree);
		return(INREG);

	case ITOL:
		if (adrble(tree))
			return(gleaf(tree, ctx));
		rcexpr(l, FORREG);
		printf(uns(l)? "\txor\tdx,dx\n": "\tcwd\n");
		return(INREG);

	/*
	 * The difference of two pointers, a long, as a count of the
	 * objects they point to: divide it by the object size.
	 */
	case PTOI:
		rcexpr(l, FORREG);
		n = r->c.value;
		if (r->t.op==CON && (n==2 || n==4 || n==8)) {
			while (n >>= 1)
				printf("\tsar\tdx,1\n\trcr\tax,1\n");
		} else {
			insrp("mov", CX, r, 0);
			printf("\tidiv\tcx\n");
		}
		return(INREG);

	case NEG:
		rcexpr(l, FORREG);
		if (LNG(type)) {
			printf("\tneg\tdx\n\tneg\tax\n\tsbb\tdx,0\n");
			return(INREG);
		}
		printf("\tneg\tax\n");
		return(CCARITH);

	case COMPL:
		rcexpr(l, FORREG);
		if (LNG(type))
			printf("\tnot\tdx\n");
		printf("\tnot\tax\n");
		return(INREG);

	/*
	 * A function of type char returns its value in AL only.  The
	 * cross compiler's functions leave the rest of AX undefined.
	 */
	case CALL:
		gcall(tree, TNULL, 0);
		if (ctx!=FOREFF)
			stored(type);
		return(INREG);

	case PLUS:
		if (!LNG(type) && lea(tree, AX))
			return(INREG);
	case MINUS:
	case AND:
	case OR:
	case EXOR:
		if (LNG(type)) {
			larith(op, loperands(tree));
			return(INREG);
		}
		if (op==AND && ctx==FORCC)
			return(gtest(tree));
		if (r = operands(tree))
			return(arith(op, AX, r));
		printf("\t%s\tax,cx\n", opname(op));
		return(op==PLUS||op==MINUS? CCARITH: CCLOGIC);

	case TIMES:
	case DIVIDE:
	case MOD:
	case UDIV:
	case UMOD:
		mulop(op, operands(tree));
		return(INREG);

	case LSHIFT:
	case RSHIFT:
	case ULSH:
		if (LNG(type)) {
			lshift(op, l, r, (union tree *)NULL);
			return(INREG);
		}
		mulop(op, operands(tree));
		return(INREG);

	case LTIMES:
	case LDIV:
	case LMOD:
	case ULTIMES:
	case ULDIV:
	case ULMOD:
		lmulop(op, loperands(tree));
		return(INREG);

	case ASSIGN:
		return(gassign(tree, ctx));

	case ASPLUS:
	case ASMINUS:
	case ASAND:
	case ASOR:
	case ASXOR:
	case INCBEF:
	case DECBEF:
	case INCAFT:
	case DECAFT:
		return(gasgop(tree, ctx));

	case ASTIMES:
	case ASDIV:
	case ASMOD:
	case ASUDIV:
	case ASUMOD:
	case ASLSH:
	case ASRSH:
	case ASULSH:
	case LASTIMES:
	case LASDIV:
	case LASMOD:
	case ULASTIMES:
	case ULASDIV:
	case ULASMOD:
		return(gasgop2(tree, ctx));

	/*
	 * Assignment to a field.  l is the word the field is in, r is
	 * the value already shifted into the field's place, and F.mask
	 * is the field's mask.
	 */
	case FSELA:
		gvalue(l, r);
		n = CHR(l->t.type)? BYT: 0;
		inspn("and", l, n, ~tree->F.mask);
		inspr("or", l, n, AX);
		return(INREG);
	}
	if (type==STRUCT)
		error("Illegal operation on structure");
	else {
		error("No code for op %d type %d", op, type);
		if (op>0 && op<=MAXOP && opntab[op])
			fprintf(stderr, "\t(%s)\n", opntab[op]);
	}
	return(DONE);
}

/*
 * An operand that needs no computing: push it, test it or load it.
 */
gleaf(p, ctx)
register union tree *p;
{
	register type;

	type = p->t.type;
	switch (ctx) {

	case FOREFF:
		return(DONE);

	case FORSP:
		if (CHR(type))
			break;
		if (LNG(type))
			ins1("push", p, HI);
		ins1("push", p, 0);
		return(DONE);

	case FORCC:
		if (p->t.op!=NAME || LNG(type) || type==UNCHAR)
			break;
		if (p->n.class==REG) {
			insrp("test", p->n.nloc, p, 0);
			return(CCLOGIC);
		}
		inspn("cmp", p, type==CHAR? BYT: 0, 0);
		return(CCLOGIC);
	}
	load(p, AX);
	return(INREG);
}

/*
 * Compile a comparison for the flags.  A comparison with zero uses the
 * flags left by computing the operand.  cbranch knows which flags
 * those are.
 */
grel(tree)
register union tree *tree;
{
	register union tree *l, *r;

	l = tree->t.tr1;
	r = tree->t.tr2;
	if (iszero(r)) {
		/*
		 * If the operand is itself a truth value, compute its
		 * value and compare that.  The flags it leaves come
		 * from its own comparison, not from its value.
		 */
		if (opdope[l->t.op]&RELAT || l->t.op==LOGAND
		 || l->t.op==LOGOR || l->t.op==EXCLA) {
			rcexpr(l, FORREG);
			return(INREG);
		}
		rcexpr(l, FORCC);
		return(DONE);
	}
	/*
	 * A variable and a constant are compared in place.
	 */
	if ((l->t.op==NAME || IND(l)) && !LNG(l->t.type)
	 && !isfloat(l)) {
		if (CHR(l->t.type)) {
			if (r->t.op==CON && r->t.type==CHAR) {
				if (IND(l))
					gaddr(l);
				inspn("cmp", l, BYT, r->c.value);
				return(DONE);
			}
		} else if (isimm(r, INT)) {
			if (IND(l))
				gaddr(l);
			printf("\tcmp\t");
			pname(l, 0);
			putchar(',');
			pname(r, 0);
			putchar('\n');
			return(DONE);
		}
	}
	if (r = operands(tree))
		insrp("cmp", AX, r, 0);
	else
		printf("\tcmp\tax,cx\n");
	return(DONE);
}

/*
 * An & whose result is only tested.
 */
gtest(tree)
register union tree *tree;
{
	register union tree *l, *r;
	register f;

	l = tree->t.tr1;
	r = tree->t.tr2;
	if (r->t.op==CON && (l->t.op==NAME || IND(l))
	 && !LNG(l->t.type)) {
		f = 0;
		if (CHR(l->t.type)) {
			if (r->c.value<0 || r->c.value>255)
				goto gen;
			f = BYT;
		}
		if (IND(l))
			gaddr(l);
		inspn("test", l, f, r->c.value);
		return(CCLOGIC);
	}
gen:
	if (r = operands(tree))
		insrp("test", AX, r, 0);
	else
		printf("\ttest\tax,cx\n");
	return(CCLOGIC);
}

/*
 * Compile the operands of a binary operator on words.  The left goes
 * into AX.  If the right can be the instruction's operand, it is made
 * one and returned.  If not, it is put in CX and 0 is returned.
 */
union tree *
operands(tree)
union tree *tree;
{
	register union tree *l, *r;

	l = tree->t.tr1;
	r = tree->t.tr2;
	if (adrble(r)) {
		rcexpr(l, FORREG);
		return(r);
	}
	if (canbx(r) && !CHR(r->t.type)) {
		rcexpr(l, FORREG);
		gaddr(r);
		return(r);
	}
	/*
	 * A character is made an int in AX.  No other register can
	 * do that for a signed character.
	 */
	if (CHR(r->t.type) && (r->t.op==NAME || canbx(r))) {
		rcexpr(l, FORREG);
		if (IND(r))
			gaddr(r);
		if (r->t.type==UNCHAR) {
			insrp("mov", CX, r, BYT);
			printf("\txor\tch,ch\n");
		} else {
			printf("\txchg\tax,cx\n");
			load(r, AX);
			printf("\txchg\tax,cx\n");
		}
		return(NULL);
	}
	rcexpr(r, FORREG);
	if (easy(l, AX)) {
		printf("\tmov\tcx,ax\n");
		greg(l, AX);
	} else {
		printf("\tpush\tax\n");
		rcexpr(l, FORREG);
		printf("\tpop\tcx\n");
	}
	return(NULL);
}

/*
 * The same for longs.  The left goes into DX:AX.  The right is
 * returned, or put in CX:BX.
 */
union tree *
loperands(tree)
union tree *tree;
{
	register union tree *l, *r;

	l = tree->t.tr1;
	r = tree->t.tr2;
	if (adrble(r)) {
		rcexpr(l, FORREG);
		return(r);
	}
	if (canbx(r)) {
		rcexpr(l, FORREG);
		gaddr(r);
		return(r);
	}
	rcexpr(r, FORREG);
	if (adrble(l)) {
		printf("\tmov\tbx,ax\n\tmov\tcx,dx\n");
		load(l, AX);
	} else {
		printf("\tpush\tdx\n\tpush\tax\n");
		rcexpr(l, FORREG);
		printf("\tpop\tbx\n\tpop\tcx\n");
	}
	return(NULL);
}

/*
 * Prepare to store r in l, which is a variable or what a pointer
 * points at.  Compile r into AX or DX:AX and make l an operand.
 */
gvalue(l, r)
register union tree *l, *r;
{
	register far;

	if ((l->t.op==STAR || l->t.op==FSTAR) && !canbx(l)) {
		far = l->t.op==FSTAR;
		rcexpr(bxform(l), FORSP);
		rcexpr(r, FORREG);
		printf("\tpop\tbx\n");
		if (far)
			printf("\tpop\tes\n");
		return;
	}
	rcexpr(r, FORREG);
	if (IND(l))
		gaddr(l);
	else if (l->t.op!=NAME)
		error("Illegal lvalue");
}

/*
 * Is p an operand as it stands?  That is, is it a word an instruction
 * can take, or a long whose two words both are?
 */
adrble(p)
register union tree *p;
{
	register union tree *q;

	switch (p->t.op) {

	case CON:
	case LCON:
		return(1);

	case AMPER:
		q = p->t.tr1;
		return(q->t.op==NAME && (q->n.class==EXTERN || q->n.class==STATIC));

	case NAME:
		return(!CHR(p->t.type) && !isfloat(p));

	/*
	 * As a long, a constant, or an unsigned word with nothing above
	 * it.
	 */
	case ITOL:
		q = p->t.tr1;
		return(q->t.op==CON
		    || q->t.op==NAME && uns(q) && !CHR(q->t.type));
	}
	return(0);
}

/*
 * Can p be the immediate operand of an instruction that stores into
 * something of this type?
 */
isimm(p, type)
register union tree *p;
{
	if (LNG(type))
		return(p->t.op==LCON || p->t.op==ITOL && p->t.tr1->t.op==CON);
	if (p->t.op==CON)
		return(1);
	return(p->t.op==AMPER && adrble(p) && !CHR(type));
}

/*
 * Return what BX must hold for the indirection p to be an operand.
 * That is the pointer p goes through, less any constant or address
 * added to it.  The constant or address goes into the operand.
 */
union tree *
adrof(p)
register union tree *p;
{
	register union tree *q;

	p = p->t.tr1;
	if (p->t.op==PLUS) {
		q = p->t.tr2;
		if (q->t.op==CON || q->t.op==AMPER && adrble(q))
			return(p->t.tr1);
	}
	return(p);
}

/*
 * Can the indirection p be made an operand with only BX disturbed?
 */
canbx(p)
register union tree *p;
{
	register union tree *q;

	if (p->t.op==AUTOI || p->t.op==AUTOD)
		return(1);
	/*
	 * Through a far pointer: yes if les can load the pointer from
	 * where it is.  That changes BX and ES.
	 */
	if (p->t.op==FSTAR) {
		q = faradr(p);
		return(q->t.op==NAME || IND(q) && canbx(q));
	}
	return(p->t.op==STAR && easy(adrof(p), BX));
}

/*
 * Return the far pointer that the indirection p goes through, less
 * any constant added to it.  The constant goes into the operand.
 */
union tree *
faradr(p)
register union tree *p;
{
	p = p->t.tr1;
	if (p->t.op==FPLUS && p->t.tr2->t.op==CON)
		return(p->t.tr1);
	return(p);
}

/*
 * Return the name of the far variable whose address, plus whatever
 * has been added to it, is the near address p (for XTOF).
 */
union tree *
xbase(p)
union tree *p;
{
	register union tree *q;

	if ((q = xfind(p)) == NULL) {
		error("compiler error: xbase");
		return(p);
	}
	return(q);
}

union tree *
xfind(p)
register union tree *p;
{
	register union tree *q;

	switch (p->t.op) {

	case AMPER:
		if (p->t.tr1->t.op==NAME)
			return(p->t.tr1);
		break;

	case PLUS:
		if ((q = xfind(p->t.tr1)) != NULL)
			return(q);
		return(xfind(p->t.tr2));

	case MINUS:
	case LOAD:
		return(xfind(p->t.tr1));
	}
	return(NULL);
}

/*
 * Can greg compute the word p in the register r, changing no other
 * register but BX?
 */
easy(p, r)
register union tree *p;
{
	if (LNG(p->t.type) || isfloat(p))
		return(0);
	if (CHR(p->t.type) && r!=AX)
		return(0);
	switch (p->t.op) {

	case NAME:
	case CON:
	case AUTOI:
	case AUTOD:
		return(1);

	case AMPER:
		return(adrble(p));

	case STAR:
		return(easy(adrof(p), BX));

	case FSTAR:
		return(canbx(p));

	case PLUS:
	case MINUS:
	case AND:
	case OR:
	case EXOR:
		return(adrble(p->t.tr2) && easy(p->t.tr1, r));

	case LSHIFT:
	case RSHIFT:
	case ULSH:
		return(p->t.tr2->t.op==CON && easy(p->t.tr1, r));

	case NEG:
	case COMPL:
		return(easy(p->t.tr1, r));
	}
	return(0);
}

/*
 * Compute p, which is easy, in the register r.
 */
greg(p, r)
register union tree *p;
{
	switch (p->t.op) {

	case STAR:
	case FSTAR:
	case AUTOI:
	case AUTOD:
		gaddr(p);
	case NAME:
	case CON:
	case AMPER:
		load(p, r);
		return;

	case PLUS:
		if (lea(p, r))
			return;
	case MINUS:
	case AND:
	case OR:
	case EXOR:
		greg(p->t.tr1, r);
		arith(p->t.op, r, p->t.tr2);
		return;

	case LSHIFT:
	case RSHIFT:
	case ULSH:
		greg(p->t.tr1, r);
		shiftc(p->t.op, r, p->t.tr2->c.value);
		return;

	case NEG:
		greg(p->t.tr1, r);
		printf("\tneg\t%s\n", rname[r]);
		return;

	case COMPL:
		greg(p->t.tr1, r);
		printf("\tnot\t%s\n", rname[r]);
		return;
	}
	error("compiler error: greg");
}

/*
 * The sum of a register variable or the frame pointer and a constant
 * or an address.  Compute it with lea, unless the result goes into
 * that same register.
 */
lea(p, r)
register union tree *p;
{
	register union tree *l, *q;

	l = p->t.tr1;
	q = p->t.tr2;
	if (l->t.op!=NAME || l->n.class!=REG || l->n.nloc==r)
		return(0);
	if (q->t.op==CON) {
		printf("\tlea\t%s,[%s", rname[r], rname[l->n.nloc]);
		poff(q->c.value);
	} else if (q->t.op==AMPER && adrble(q)) {
		q = q->t.tr1;
		printf("\tlea\t%s,[%s+", rname[r], rname[l->n.nloc]);
		pbase(q);
		poff(q->n.offset);
	} else
		return(0);
	printf("]\n");
	return(1);
}

/*
 * Does computing p with greg into the register variable r read r
 * after writing it?  It does if r, or something reached through r, is
 * used anywhere but as the first thing loaded.
 */
clobbers(p, r)
register union tree *p;
{
	register union tree *q;

	for (;;) switch (p->t.op) {

	case PLUS:
	case MINUS:
	case AND:
	case OR:
	case EXOR:
		q = p->t.tr2;
		if (q->t.op==NAME && (q->n.class==REG? q->n.nloc==r:
		    q->n.class!=EXTERN && q->n.class!=STATIC && q->n.regno==r))
			return(1);
	case LSHIFT:
	case RSHIFT:
	case ULSH:
	case NEG:
	case COMPL:
		p = p->t.tr1;
		continue;

	default:
		return(0);
	}
}

/*
 * p is an indirection.  Make it the operand [bx+...], and return the
 * tree whose value BX must hold when the operand is used.  Through a
 * far pointer, make it [es:bx+n] and return the tree for ES:BX.
 */
union tree *
bxform(p)
register union tree *p;
{
	register union tree *q, *s;
	int type, off;

	type = p->t.type;
	if (p->t.op==FSTAR) {
		q = faradr(p);
		off = q==p->t.tr1? 0: p->t.tr1->t.tr2->c.value;
		p->n.op = NAME;
		p->n.type = type;
		p->n.class = FOFFS;
		p->n.regno = BX;
		p->n.offset = off;
		p->n.nloc = 0;
		return(q);
	}
	q = p->t.tr1;
	off = 0;
	s = NULL;
	if (q->t.op==PLUS) {
		s = q->t.tr2;
		if (s->t.op==CON) {
			off = s->c.value;
			q = q->t.tr1;
			s = NULL;
		} else if (s->t.op==AMPER && adrble(s)) {
			s = s->t.tr1;
			q = q->t.tr1;
		} else
			s = NULL;
	}
	p->n.op = NAME;
	p->n.type = type;
	p->n.regno = BX;
	if (s) {
		p->n.offset = s->n.offset;
		if (s->n.class==EXTERN) {
			p->n.class = XOFFS;
			p->x.name = s->x.name;
		} else {
			p->n.class = SOFFS;
			p->n.nloc = s->n.nloc;
		}
	} else {
		p->n.class = OFFS;
		p->n.offset = off;
		p->n.nloc = 0;
	}
	return(q);
}

/*
 * Make the indirection p an operand: put the pointer it goes through
 * in BX.  If that pointer is not easy, AX, CX and DX change too.
 */
gaddr(p)
register union tree *p;
{
	register union tree *q;

	if (p->t.op==FSTAR) {
		q = bxform(p);
		if (q->t.op==NAME || IND(q) && canbx(q)) {
			if (IND(q))
				gaddr(q);
			insrp("les", BX, q, FARP);
		} else {
			rcexpr(q, FORREG);
			printf("\tmov\tbx,ax\n\tmov\tes,dx\n");
		}
		return;
	}
	if (p->t.op!=STAR) {
		autoop(p);
		return;
	}
	q = bxform(p);
	/*
	 * Something at a constant offset from BP is in the frame:
	 * [bp+n].  That goes through SS, as it must where DS is not SS.
	 */
	if (q->t.op==NAME && q->n.class==REG && q->n.nloc==BP
	 && p->n.class==OFFS) {
		p->n.regno = BP;
		return;
	}
	if (easy(q, BX))
		greg(q, BX);
	else {
		rcexpr(q, FORREG);
		printf("\txchg\tax,bx\n");
	}
}

/*
 * *p++ and *--p, where p is a register variable.  These are the
 * PDP-11's auto-increment and auto-decrement, which the first pass's
 * trees and the optimizer still use.  Here the pointer is moved first,
 * before the operand is used, and the tree becomes the variable [p-n]
 * or [p].  So the flags set by whatever uses the operand are not
 * disturbed afterwards, and the operand can be used twice.
 */
autoop(p)
register union tree *p;
{
	register n, r;

	n = autosize(p->t.type);
	r = p->n.nloc;
	if (n==1)
		printf("\t%s\t%s\n", p->t.op==AUTOI? "inc": "dec", rname[r]);
	else
		printf("\t%s\t%s,%d\n", p->t.op==AUTOI? "add": "sub",
		    rname[r], n);
	p->n.offset = p->t.op==AUTOI? -n: 0;
	p->n.op = NAME;
	p->n.class = OFFS;
	p->n.regno = r;
}

/*
 * A far pointer plus or minus an int.  The far pointer goes in DX:AX,
 * and the int is added to or subtracted from its offset.
 */
faradd(tree)
register union tree *tree;
{
	register union tree *l, *r;
	int op;

	op = tree->t.op==FPLUS? PLUS: MINUS;
	l = tree->t.tr1;
	r = tree->t.tr2;
	if (adrble(r) || canbx(r) && !CHR(r->t.type)) {
		rcexpr(l, FORREG);
		if (IND(r))
			gaddr(r);
		arith(op, AX, r);
		return;
	}
	rcexpr(r, FORREG);
	if (l->t.op==NAME) {
		printf("\tmov\tcx,ax\n");
		load(l, AX);
	} else {
		printf("\tpush\tax\n");
		rcexpr(l, FORREG);
		printf("\tpop\tcx\n");
	}
	printf("\t%s\tax,cx\n", opname(op));
}

/*
 * l += r and l -= r, where l is a far pointer and r an int.  Only the
 * pointer's offset changes.  The offset is the pointer's first word,
 * and it is changed where the pointer is kept.
 */
gasgfar(tree, ctx)
register union tree *tree;
{
	register union tree *l, *r;
	int op, type;

	op = tree->t.op==ASFPLUS? ASPLUS: ASMINUS;
	l = tree->t.tr1;
	r = tree->t.tr2;
	type = l->t.type;
	if (isimm(r, INT)) {
		if (IND(l))
			gaddr(l);
		else if (l->t.op!=NAME) {
			error("Illegal lvalue");
			return(DONE);
		}
		l->t.type = INT;
		opimm(op, l, r);
	} else {
		gvalue(l, r);
		l->t.type = INT;
		inspr(opname(op), l, 0, AX);
	}
	l->t.type = type;
	if (ctx==FOREFF)
		return(DONE);
	load(l, AX);
	return(INREG);
}

/*
 * How far *p++ or *--p (autoop) moves p for an operand of the type.
 */
autosize(type)
{
	if (CHR(type))
		return(1);
	if (type==FLOAT)
		return(4);
	if (type==DOUBLE)
		return(8);
	return(2);
}

/*
 * Load the operand p into the register r, or a long into DX:AX.  A
 * character is made an int, which only AX can do.
 */
load(p, r)
register union tree *p;
{
	register type;

	type = p->t.type;
	if (LNG(type)) {
		lhalf(p, AX, 0);
		lhalf(p, DX, HI);
		return;
	}
	if (p->t.op==CON && p->c.value==0) {
		printf("\txor\t%s,%s\n", rname[r], rname[r]);
		return;
	}
	if (p->t.op==NAME) {
		if (p->n.class==REG && p->n.nloc==r)
			return;
		if (CHR(type)) {
			if (r!=AX)
				error("compiler error: load");
			insrp("mov", AX, p, BYT);
			printf(type==CHAR? "\tcbw\n": "\txor\tah,ah\n");
			return;
		}
	}
	insrp("mov", r, p, 0);
}

/*
 * Load half of the long operand p.
 */
lhalf(p, r, hi)
register union tree *p;
{
	register union tree *q;
	register LTYPE v;

	q = p;
	if (q->t.op==ITOL)
		q = q->t.tr1;
	if (q->t.op==LCON || q->t.op==CON || hi && p->t.op==ITOL) {
		if (q->t.op==LCON)
			v = hi? q->l.lvalue>>16: q->l.lvalue;
		else if (hi)
			v = q->t.op==CON && !uns(q) && q->c.value<0? -1: 0;
		else
			v = q->c.value;
		if (UNS(v)==0) {
			printf("\txor\t%s,%s\n", rname[r], rname[r]);
			return;
		}
	}
	insrp("mov", r, p, hi);
}

/*
 * Store AX, or AL, or DX:AX in the operand p.
 */
store(p)
register union tree *p;
{
	if (LNG(p->t.type)) {
		inspr("mov", p, 0, AX);
		inspr("mov", p, HI, DX);
	} else if (CHR(p->t.type))
		inspr("mov", p, BYT, AX);
	else if (p->n.class!=REG || p->n.nloc!=AX)
		inspr("mov", p, 0, AX);
}

/*
 * After a value is stored in something of the type, make AX hold the
 * value as it was stored.
 */
stored(type)
{
	if (type==CHAR)
		printf("\tcbw\n");
	else if (type==UNCHAR)
		printf("\txor\tah,ah\n");
}

/*
 * The instruction for an operator.  opname2 gives the one for the
 * high word of a long.
 */
char *
opname(op)
{
	switch (op) {

	case PLUS:
	case ASPLUS:
	case INCBEF:
	case INCAFT:
		return("add");

	case MINUS:
	case ASMINUS:
	case DECBEF:
	case DECAFT:
		return("sub");

	case AND:
	case ASAND:
		return("and");

	case OR:
	case ASOR:
		return("or");

	case EXOR:
	case ASXOR:
		return("xor");

	case LSHIFT:
	case ASLSH:
		return("shl");

	case RSHIFT:
	case ASRSH:
		return("sar");

	case ULSH:
	case ASULSH:
		return("shr");
	}
	error("compiler error: opname %d", op);
	return("?");
}

char *
opname2(op)
{
	register char *s;

	s = opname(op);
	if (*s=='a' && s[1]=='d')
		return("adc");
	if (*s=='s')
		return("sbb");
	return(s);
}

/*
 * Is the operator an addition or a subtraction?  After those the
 * overflow flag means something.
 */
isadd(op)
{
	register char *s;

	s = opname(op);
	return(*s=='s' || *s=='a' && s[1]=='d');
}

/*
 * r op= p, where r is a register and p an operand.  Return what the
 * flags are left holding.
 */
arith(op, r, p)
register union tree *p;
{
	register v;

	if (p->t.op==CON && isadd(op)) {
		v = p->c.value;
		if (*opname(op)=='s')
			v = W(-v);
		if (v==0)
			return(INREG);
		if (v==1 || v==-1) {
			printf("\t%s\t%s\n", v==1? "inc": "dec", rname[r]);
			return(CCARITH);
		}
	}
	insrp(opname(op), r, p, 0);
	return(isadd(op)? CCARITH: CCLOGIC);
}

/*
 * DX:AX op= r, a long operand, or op= CX:BX if r is NULL.
 */
larith(op, r)
register union tree *r;
{
	if (r==NULL) {
		printf("\t%s\tax,bx\n\t%s\tdx,cx\n", opname(op), opname2(op));
		return;
	}
	insrp(opname(op), AX, r, 0);
	insrp(opname2(op), DX, r, HI);
}

/*
 * Shift the register r by the constant n.
 */
shiftc(op, r, n)
{
	printf("\t%s\t%s,%d\n", opname(op), rname[r], n&037);
}

/*
 * Multiply, divide or shift AX by the operand r, or by CX if r is
 * NULL.  The quotient or the remainder is left in AX.  DX is lost.
 */
mulop(op, r)
register union tree *r;
{
	register char *s;

	switch (op) {

	case TIMES:
		if (r==NULL)
			printf("\timul\tcx\n");
		else if (r->t.op==CON || r->t.op==AMPER) {
			printf("\timul\tax,ax,");
			pname(r, 0);
			putchar('\n');
		} else
			ins1("imul", r, 0);
		return;

	case DIVIDE:
	case MOD:
	case UDIV:
	case UMOD:
		if (r && (r->t.op==CON || r->t.op==AMPER)) {
			insrp("mov", CX, r, 0);
			r = NULL;
		}
		if (op==UDIV || op==UMOD) {
			printf("\txor\tdx,dx\n");
			s = "div";
		} else {
			printf("\tcwd\n");
			s = "idiv";
		}
		if (r)
			ins1(s, r, 0);
		else
			printf("\t%s\tcx\n", s);
		if (op==MOD || op==UMOD)
			printf("\tmov\tax,dx\n");
		return;

	case LSHIFT:
	case RSHIFT:
	case ULSH:
		if (r && r->t.op==CON) {
			shiftc(op, AX, r->c.value);
			return;
		}
		if (r)
			insrp("mov", CX, r, 0);
		printf("\t%s\tax,cl\n", opname(op));
		return;
	}
	error("compiler error: mulop");
}

/*
 * Multiply or divide DX:AX by r, a long operand, or by CX:BX if r is
 * NULL.  The library's routines do the work (lib/libc/i286/crt), and
 * take their operands in those registers.
 */
lmulop(op, r)
register union tree *r;
{
	register char *s;

	if (r) {
		/* (the high half first: r may be at [bx]) */
		lhalf(r, CX, HI);
		lhalf(r, BX, 0);
	}
	switch (op) {

	case LTIMES:
		s = "__I4M";
		break;

	case ULTIMES:
		s = "__U4M";
		break;

	case LDIV:
	case LMOD:
		s = "__I4D";
		break;

	default:
		s = "__U4D";
	}
	callh(s);
	if (op==LMOD || op==ULMOD)
		printf("\tmov\tax,bx\n\tmov\tdx,cx\n");
}

/*
 * Call a library routine for an operation the 286 has no instruction
 * for.  These routines are far in the medium model.
 */
callh(s)
char *s;
{
	xref(s);
	printf(mflag? "\tcall\tfar %s\n": "\tcall\t%s\n", s);
}

/*
 * Shift a long one place.
 */
lshift1(op)
{
	if (op==LSHIFT)
		printf("\tshl\tax,1\n\trcl\tdx,1\n");
	else
		printf("\t%s\tdx,1\n\trcr\tax,1\n", opname(op));
}

/*
 * Shift the long l by r, leaving it in DX:AX.  If lv is given, it is l
 * already made an operand, and l is loaded from there once the count
 * has been computed.
 */
lshift(op, l, r, lv)
register union tree *l, *r;
union tree *lv;
{
	register n;
	int lbl, lbl2;

	if (r->t.op==ITOL)
		r = r->t.tr1;
	else if (LNG(r->t.type))
		r = optim(tnode(LTOI, INT, r, TNULL));
	if (r->t.op==CON) {
		if (lv)
			load(lv, AX);
		else
			rcexpr(l, FORREG);
		n = r->c.value & 037;
		if (n >= 16) {
			if (op==LSHIFT)
				printf("\tmov\tdx,ax\n\txor\tax,ax\n");
			else if (op==ULSH)
				printf("\tmov\tax,dx\n\txor\tdx,dx\n");
			else
				printf("\tmov\tax,dx\n\tcwd\n");
			if (n -= 16)
				shiftc(op, op==LSHIFT? DX: AX, n);
			return;
		}
		if (n <= 3) {
			while (n--)
				lshift1(op);
			return;
		}
		printf("\tmov\tcx,%d\n", n);
		lbl2 = 0;
	} else {
		if (lv) {
			if (adrble(r))
				insrp("mov", CX, r, 0);
			else {
				if (lv->n.class==FOFFS)
					printf("\tpush\tes\n");
				printf("\tpush\tbx\n");
				rcexpr(r, FORREG);
				printf("\tmov\tcx,ax\n\tpop\tbx\n");
				if (lv->n.class==FOFFS)
					printf("\tpop\tes\n");
			}
			load(lv, AX);
		} else if (adrble(r)) {
			rcexpr(l, FORREG);
			insrp("mov", CX, r, 0);
		} else {
			rcexpr(r, FORSP);
			rcexpr(l, FORREG);
			printf("\tpop\tcx\n");
		}
		printf("\tjcxz\tL%d\n", lbl2 = isn++);
	}
	label(lbl = isn++);
	lshift1(op);
	printf("\tloop\tL%d\n", lbl);
	if (lbl2)
		label(lbl2);
}

/*
 * Assignment.
 */
gassign(tree, ctx)
register union tree *tree;
{
	register union tree *l, *r;
	int type;

	l = tree->t.tr1;
	r = tree->t.tr2;
	type = l->t.type;
	if (ctx==FOREFF && isimm(r, type)) {
		if (IND(l))
			gaddr(l);
		else if (l->t.op!=NAME) {
			error("Illegal lvalue");
			return(DONE);
		}
		movimm(l, r);
		return(DONE);
	}
	/*
	 * Into a register variable directly, if it can be.
	 */
	if (ctx==FOREFF && l->t.op==NAME && l->n.class==REG
	 && easy(r, l->n.nloc) && !clobbers(r, l->n.nloc)) {
		greg(r, l->n.nloc);
		return(DONE);
	}
	gvalue(l, r);
	store(l);
	if (ctx!=FOREFF)
		stored(type);
	return(INREG);
}

/*
 * Store the constant r in the operand l.
 */
movimm(l, r)
register union tree *l, *r;
{
	register f;

	f = CHR(l->t.type)? BYT: 0;
	if (l->n.class==REG && r->t.op==CON && r->c.value==0) {
		load(r, l->n.nloc);
		return;
	}
	printf("\tmov\t");
	pname(l, f);
	putchar(',');
	pname(r, f);
	putchar('\n');
	if (LNG(l->t.type)) {
		printf("\tmov\t");
		pname(l, HI);
		putchar(',');
		pname(r, HI);
		putchar('\n');
	}
}

/*
 * l op= r, where the 286 can do the work in memory: + - & | ^ and the
 * four ++ and --.
 */
gasgop(tree, ctx)
register union tree *tree;
{
	register union tree *l, *r;
	int op, type, f, post;

	op = tree->t.op;
	l = tree->t.tr1;
	r = tree->t.tr2;
	type = l->t.type;
	f = CHR(type)? BYT: 0;
	post = (op==INCAFT || op==DECAFT) && ctx!=FOREFF;
	if (isimm(r, type)) {
		if (IND(l))
			gaddr(l);
		else if (l->t.op!=NAME) {
			error("Illegal lvalue");
			return(DONE);
		}
		if (post)
			load(l, AX);
		opimm(op, l, r);
	} else if (post) {
		error("compiler error: postfix");
		return(DONE);
	} else if (l->t.op==NAME && l->n.class==REG && adrble(r)) {
		insrp(opname(op), l->n.nloc, r, 0);
	} else {
		gvalue(l, r);
		inspr(opname(op), l, f, AX);
		if (LNG(type))
			inspr(opname2(op), l, HI, DX);
	}
	if (ctx==FOREFF)
		return(DONE);
	if (post)
		return(INREG);
	if (ctx==FORCC && !f && !LNG(type))
		return(isadd(op)? CCARITH: CCLOGIC);
	load(l, AX);
	return(INREG);
}

/*
 * l op= r, where l is an operand and r a constant.
 */
opimm(op, l, r)
register union tree *l, *r;
{
	register v;
	int f;

	if (LNG(l->t.type)) {
		printf("\t%s\t", opname(op));
		pname(l, 0);
		putchar(',');
		pname(r, 0);
		printf("\n\t%s\t", opname2(op));
		pname(l, HI);
		putchar(',');
		pname(r, HI);
		putchar('\n');
		return;
	}
	f = CHR(l->t.type)? BYT: 0;
	if (r->t.op==CON && isadd(op)) {
		v = r->c.value;
		if (*opname(op)=='s')
			v = W(-v);
		if (v==1 || v==-1) {
			ins1(v==1? "inc": "dec", l, f);
			return;
		}
	}
	printf("\t%s\t", opname(op));
	pname(l, f);
	putchar(',');
	pname(r, f);
	putchar('\n');
}

/*
 * l op= r, where the work is done in registers and the result stored:
 * * / % and the shifts, on words and on longs.
 */
gasgop2(tree, ctx)
register union tree *tree;
{
	register union tree *l, *r;
	int op, type, lng, far, radr;

	op = tree->t.op;
	l = tree->t.tr1;
	r = tree->t.tr2;
	type = l->t.type;
	/*
	 * The operator without the assignment.
	 */
	if (op==ASULSH)
		op = ULSH;
	else if (op==ASUDIV || op==ASUMOD)
		op += UDIV-ASUDIV;
	else if (op>=ULASTIMES)
		op += ULTIMES-ULASTIMES;
	else if (op>=LASTIMES)
		op += LTIMES-LASTIMES;
	else
		op += PLUS-ASPLUS;
	lng = LNG(type);
	if (l->t.op!=NAME && !IND(l)) {
		error("Illegal lvalue");
		return(DONE);
	}
	if (lng && (op==LSHIFT || op==RSHIFT || op==ULSH)) {
		if (IND(l))
			gaddr(l);
		lshift(op, l, r, l);
	} else if (l->t.op==NAME) {
		if (lng)
			lmulop(op, loperands(tree));
		else
			mulop(op, operands(tree));
	} else if (lng) {
		/*
		 * A long through a pointer.  The library routines use
		 * BX, so the pointer is kept on the stack, under the
		 * right operand if that is pushed too.  (adrble(r) is
		 * asked first: once r is pushed, its tree may look like
		 * an operand that did not need pushing.)
		 */
		far = l->t.op==FSTAR;
		radr = adrble(r);
		rcexpr(bxform(l), FORSP);
		if (radr)
			printf("\tmov\tbx,sp\n\t%s\tbx,[%sbx]\n",
			    far? "les": "mov", sovr);
		else {
			rcexpr(r, FORSP);
			printf("\tmov\tbx,sp\n\t%s\tbx,[%sbx+4]\n",
			    far? "les": "mov", sovr);
		}
		load(l, AX);
		if (radr)
			lmulop(op, r);
		else {
			printf("\tpop\tbx\n\tpop\tcx\n");
			lmulop(op, (union tree *)NULL);
		}
		printf("\tpop\tbx\n");
		if (far)
			printf("\tpop\tes\n");
	} else if (adrble(r)) {
		gaddr(l);
		load(l, AX);
		mulop(op, r);
	} else {
		rcexpr(r, FORSP);
		gaddr(l);
		printf("\tpop\tcx\n");
		load(l, AX);
		mulop(op, (union tree *)NULL);
	}
	store(l);
	if (ctx!=FOREFF)
		stored(type);
	return(INREG);
}

/*
 * A call.  The arguments are pushed, the last first, and removed when
 * the function returns.  The function's value is in AX or DX:AX.
 *
 * A function that returns a structure of more than two words is given,
 * in SI, the address to put it at (strasg, in c11.c).  That address is
 * the value of dest.  If there is no dest and tmp is set, it is the
 * stack pointer as it was before the call's pushes: the caller has
 * made room there.
 *
 * In the medium model every function is called far.  A function that
 * this file has already defined is in the same segment as the call, so
 * it is called near with CS pushed first.  In any model a function may
 * be called through a far pointer.
 */
gcall(tree, dest, tmp)
register union tree *tree;
union tree *dest;
{
	register union tree *p;
	register n;
	int direct, far, lbl;

	if (dest)
		tmp = 1;
	if (tmp)
		printf("\tpush\tsi\n");
	n = 0;
	p = tree->t.tr2;
	if (p->t.op) {
		while (p->t.op==COMMA) {
			n += comarg(p->t.tr2);
			p = p->t.tr1;
		}
		n += comarg(p);
	}
	p = tree->t.tr1;
	if (p->t.op==AUTOI || p->t.op==AUTOD)
		gaddr(p);
	direct = p->t.op==NAME && (p->n.class==EXTERN || p->n.class==STATIC);
	far = 0;
	if (p->t.op==FSTAR) {
		/*
		 * Through a far pointer: call through it where it is
		 * kept, if that is easy to reach.  If not, compute it
		 * into DX:AX.
		 */
		p = p->t.tr1;
		far = 2;
		if (!tmp && (p->t.op==NAME || IND(p) && canbx(p)))
			far = 1;
		else
			rcexpr(p, FORREG);
	} else if (tmp && !direct) {
		/*
		 * Find the function before SI is changed: SI may point
		 * at it.
		 */
		if (p->t.op==STAR)
			p = p->t.tr1;
		else
			p = optim(tnode(AMPER, INT+PTR, p, TNULL));
		rcexpr(p, FORREG);
	}
	if (dest) {
		if (!easy(dest, SI))
			error("Compiler error: gcall");
		greg(dest, SI);
	} else if (tmp)
		printf("\tmov\tsi,sp\n\tadd\tsi,%d\n", n+2);
	if (direct) {
		if (!mflag)
			printf("\tcall\t");
		else if (p->n.class==STATIC || isdefd(p->x.name))
			printf("\tpush\tcs\n\tcall\t");
		else
			printf("\tcall\tfar ");
		pbase(p);
		poff(p->n.offset);
		putchar('\n');
	} else if (far==1) {
		if (IND(p))
			gaddr(p);
		ins1("call", p, FARP);
	} else if (far) {
		/*
		 * Call the function in DX:AX by returning to it: push
		 * the return address first, then DX:AX, then retf.
		 */
		lbl = isn++;
		printf("\tpush\tcs\n\tpush\tword L%d\n", lbl);
		printf("\tpush\tdx\n\tpush\tax\n\tretf\n");
		label(lbl);
	} else if (tmp) {
		printf("\tcall\tax\n");
	} else if (p->t.op==NAME && p->n.class==OFFS && p->n.offset==0) {
		/* the function a register variable points at */
		printf("\tcall\t%s\n", rname[p->n.regno]);
	} else if (p->t.op==STAR && p->t.tr1->t.op==NAME
	    && !CHR(p->t.tr1->t.type)) {
		/* the function a variable points at */
		ins1("call", p->t.tr1, 0);
	} else {
		if (p->t.op==STAR)
			p = p->t.tr1;
		else
			p = optim(tnode(AMPER, INT+PTR, p, TNULL));
		rcexpr(p, FORREG);
		printf("\tcall\tax\n");
	}
	popstk(n);
	if (tmp)
		printf("\tpop\tsi\n");
}

/*
 * Compile a function argument.
 * Return the number of bytes pushed,
 * for future popping.
 *
 * A structure is pushed whole.  If it is a function's return value,
 * room is made for it on the stack and the function puts it there.
 */
comarg(tree)
register union tree *tree;
{
	register size, i;

	if (tree->t.op==STRASG) {
		size = tree->F.mask;
		tree = tree->t.tr1;
		while (tree->t.op==SEQNC) {
			rcexpr(tree->t.tr1, FOREFF);
			tree = tree->t.tr2;
		}
		if (size<=4) {
			tree = paint(tree, size<=2? INT: LONG);
			goto normal;
		}
		if (tree->t.op==CALL) {
			printf("\tsub\tsp,%d\n", size);
			gcall(tree, TNULL, 1);
			return(size);
		}
		if (tree->t.op!=NAME && tree->t.op!=STAR && tree->t.op!=FSTAR) {
			error("Unimplemented structure assignment");
			return(0);
		}
		if (size<=10) {
			if (IND(tree))
				gaddr(tree);
			tree->n.offset += size;
			for (i = 0; i<size; i += 2) {
				tree->n.offset -= 2;
				ins1("push", tree, 0);
			}
			return(size);
		}
		/* where DS is not SS, the structure may be in either */
		if (tree->t.op==FSTAR || ssflag) {
			faraddr(tree);
			printf("\tsub\tsp,%d\n", size);
			printf("\tmov\tbx,sp\n\tmov\tcx,%s\n",
			    ssflag? "ss": dseg);
			fmovs(size/2);
			return(size);
		}
		rcexpr(optim(tnode(AMPER, STRUCT+PTR, tree, TNULL)), FORREG);
		printf("\tsub\tsp,%d\n", size);
		printf("\tmov\tbx,ax\n\tmov\tax,sp\n");
		movs(size/2);
		return(size);
	}
normal:
	rcexpr(tree, FORSP);
	return(arlength(tree->t.type));
}

/*
 * Delay handles postfix ++ and --
 * It observes that "x + y++" is better
 * treated as "x + y; y++".
 * If the operator is ++ or -- itself,
 * it calls rcexpr to load the operand, letting
 * the calling instance of rcexpr to do the
 * ++ for its effect.
 * Otherwise it uses sdelay to search for inc/dec
 * among the operands.
 */
delay(treep, ctx)
union tree **treep;
{
	register union tree *p, *p1;
	register r;

	p = *treep;
	if ((p->t.op==INCAFT||p->t.op==DECAFT)
	 && p->t.tr1->t.op==NAME) {
		r = p->t.tr1->n.class;
		if (r == EXTERN || r == OFFS || r == STATIC &&
				p->t.tr1->t.type == UNCHAR)
			rcexpr(p->t.tr1, ctx);
		else
			rcexpr(paint(p->t.tr1, p->t.type), ctx);
		return(1);
	}
	p1 = 0;
	if (opdope[p->t.op]&BINARY) {
		if (p->t.op==LOGAND || p->t.op==LOGOR
		 || p->t.op==QUEST || p->t.op==COLON || p->t.op==SEQNC)
			return(0);
		p1 = sdelay(&p->t.tr2);
	}
	if (p1==0)
		p1 = sdelay(&p->t.tr1);
	if (p1) {
		rcexpr(optim(p), ctx);
		*treep = p1;
		return(1);
	}
	return(0);
}

union tree *
sdelay(ap)
union tree **ap;
{
	register union tree *p, *p1;

	if ((p = *ap)==TNULL)
		return(TNULL);
	if ((p->t.op==INCAFT||p->t.op==DECAFT) && p->t.tr1->t.op==NAME) {
		*ap = paint(ncopy(p->t.tr1), p->t.type);
		return(p);
	}
	if (p->t.op==STAR || p->t.op==PLUS)
		if (p1=sdelay(&p->t.tr1))
			return(p1);
	if (p->t.op==PLUS)
		return(sdelay(&p->t.tr2));
	return(0);
}

/*
 * Propagate possible implicit type-changing operation
 */
union tree *
paint(tp, type)
register union tree *tp;
register type;
{

	if (tp->t.type==type)
		return(tp);
	if (tp->t.type==CHAR && type==INT)
		return(tp);
	/*
	 * A float is computed as a double, but stored as a float:
	 * leave its type alone.
	 */
	if ((tp->t.type==FLOAT || tp->t.type==DOUBLE)
	 && (type==FLOAT || type==DOUBLE))
		return(tp);
	if (tp->t.type==CHAR || tp->t.type==UNCHAR)
		return(optim(tnode(LOAD, type, tp, TNULL)));
	tp->t.type = type;
	if (tp->t.op==AMPER && type&XTYPE) {
		/*
		 * The address of a character is not the address of a
		 * LOAD of it: drop any LOAD that painting made.
		 */
		tp->t.tr1 = paint(tp->t.tr1, decref(type));
		if (tp->t.tr1->t.op==LOAD)
			tp->t.tr1 = tp->t.tr1->t.tr1;
	} else if (tp->t.op==STAR)
		tp->t.tr1 = paint(tp->t.tr1, incref(type));
	else if (tp->t.op==ASSIGN) {
		paint(tp->t.tr1, type);
		paint(tp->t.tr2, type);
	}
	return(tp);
}

/*
 * Copy a tree node for a register variable.
 * Used by sdelay because if *reg-- is turned
 * into *reg; reg-- the *reg will in turn
 * be changed to some offset class, accidentally
 * modifying the reg--.
 */
union tree *
ncopy(p)
register union tree *p;
{
	register union tree *q;

	q = getblk(sizeof(struct xtname));
	q->n.op = p->n.op;
	q->n.type = p->n.type;
	q->n.class = p->n.class;
	q->n.regno = p->n.regno;
	q->n.offset = p->n.offset;
	if (q->n.class==EXTERN || q->n.class==XOFFS)
		q->x.name = p->x.name;
	else
		q->n.nloc = p->n.nloc;
	return(q);
}

/*
 * Compile an initializing expression
 */
doinit(type, tree)
register type;
register union tree *tree;
{
	LTYPE lval;

	if (type==CHAR || type==UNCHAR) {
		if (tree->t.type&XTYPE)
			goto illinit;
		if (tree->t.op!=CON)
			goto illinit;
		printf("\tdb\t%d\n", tree->c.value&0377);
		return;
	}
	if (type&XTYPE)
		type = INT;
	switch (type) {
	case INT:
	case UNSIGN:
		if (tree->t.op==FTOI) {
			if (tree->t.tr1->t.op!=FCON && tree->t.tr1->t.op!=SFCON)
				goto illinit;
			tree = tree->t.tr1;
			tree->c.value = tree->f.fvalue;
			tree->t.op = CON;
		} else if (tree->t.op==LTOI) {
			if (tree->t.tr1->t.op!=LCON)
				goto illinit;
			tree = tree->t.tr1;
			lval = tree->l.lvalue;
			tree->t.op = CON;
			tree->c.value = W(lval);
		}
		if (tree->t.op==CON || tree->t.op==AMPER && adrble(tree)) {
			printf("\tdw\t");
			pname(tree, 0);
			putchar('\n');
		} else
			goto illinit;
		return;

	case DOUBLE:
	case FLOAT:
		if (tree->t.op!=FCON && tree->t.op!=SFCON)
			goto illinit;
		fdata(type, tree->f.fvalue);
		return;

	case UNLONG:
	case LONG:
		/*
		 * A far pointer to a function, or, in the large model,
		 * to a variable: write its offset and its segment.  The
		 * program's loader fills in the segment.
		 */
		if (tree->t.op==NTOF && lflag || tree->t.op==XTOF)
			tree = tree->t.tr1;
		if (tree->t.op==AMPER && adrble(tree)) {
			printf("\tdw\t");
			pname(tree, 0);
			putchar(',');
			pname(tree, HI);
			putchar('\n');
			return;
		}
		if (tree->t.op==FTOL) {
			tree = tree->t.tr1;
			if (tree->t.op==SFCON)
				tree->t.op = FCON;
			if (tree->t.op!= FCON)
				goto illinit;
			lval = tree->f.fvalue;
		} else if (tree->t.op==ITOL) {
			if (tree->t.tr1->t.op != CON)
				goto illinit;
			if (uns(tree->t.tr1))
				lval = UNS(tree->t.tr1->c.value);
			else
				lval = tree->t.tr1->c.value;
		} else if (tree->t.op==LCON)
			lval = tree->l.lvalue;
		else
			goto illinit;
		printf("\tdw\t%u,%u\n", UNS(lval), UNS(lval>>16));
		return;
	}
illinit:
	error("Illegal initialization");
}

/*
 * Write an operand: a constant, the address of something, a register
 * variable, or a variable in memory, which may be reached through a
 * register.  HI asks for the high word of a long, BYT for a byte, FLT
 * for the size of the variable's type, and FARP for the far pointer
 * stored there.  The high word of an address is its segment.
 */
pname(p, flag)
register union tree *p;
{
	register i;

loop:
	switch(p->t.op) {

	case LCON:
		printf("%u", flag&HI? UNS(p->l.lvalue>>16): UNS(p->l.lvalue));
		return;

	/*
	 * A word made long.
	 */
	case ITOL:
		p = p->t.tr1;
		if (flag&HI) {
			i = p->t.op==CON && !uns(p) && p->c.value<0;
			printf("%d", i? -1: 0);
			return;
		}
		goto loop;

	case CON:
		printf("%d", flag&BYT? p->c.value&0377: p->c.value);
		return;

	case AMPER:
		p = p->t.tr1;
		if (flag&HI) {
			printf("seg ");
			pbase(p);
			return;
		}
		pbase(p);
		poff(p->n.offset);
		return;

	case NAME:
		if (p->n.class==REG) {
			printf("%s", flag&BYT? bname[p->n.nloc]: rname[p->n.nloc]);
			return;
		}
		if (flag&FLT)
			printf("%s [", p->t.type==DOUBLE? "qword":
			    p->t.type==FLOAT || LNG(p->t.type)? "dword": "word");
		else if (flag&FARP)
			printf("far [");
		else
			printf("%s [", flag&BYT? "byte": "word");
		i = p->n.offset;
		if (flag&HI)
			i += 2;
		/*
		 * In the large model the program's own data is reached
		 * through SS.  No override is needed where BP is the
		 * base: that uses SS already.
		 */
		if (p->n.class!=FOFFS && (p->n.class!=OFFS || p->n.regno!=BP))
			printf("%s", ovr);
		switch(p->n.class) {

		case OFFS:
			printf("%s", rname[p->n.regno]);
			break;

		case FOFFS:
			printf("es:%s", rname[p->n.regno]);
			break;

		case SOFFS:
		case XOFFS:
			printf("%s+", rname[p->n.regno]);

		case EXTERN:
		case STATIC:
			pbase(p);
			break;

		default:
			error("Compiler error: pname");
		}
		poff(i);
		putchar(']');
		return;
	}
	error("compiler error: bad pname");
}

pbase(p)
register union tree *p;
{

	if (p->n.class==SOFFS || p->n.class==STATIC)
		printf("L%d", p->n.nloc);
	else
		printf("%s", p->x.name);
}

/*
 * A constant added to an address.
 */
poff(i)
{
	if (i>0)
		printf("+%d", i);
	else if (i<0)
		printf("%d", i);
}

/*
 * Write an instruction: with one operand (ins1), with a register and
 * an operand in either order (insrp, inspr), or with an operand and a
 * number (inspn).
 */
ins1(s, p, flag)
char *s;
union tree *p;
{
	printf("\t%s\t", s);
	pname(p, flag);
	putchar('\n');
}

insrp(s, r, p, flag)
char *s;
union tree *p;
{
	printf("\t%s\t%s,", s, flag&BYT? bname[r]: rname[r]);
	pname(p, flag);
	putchar('\n');
}

inspr(s, p, flag, r)
char *s;
union tree *p;
{
	printf("\t%s\t", s);
	pname(p, flag);
	printf(",%s\n", flag&BYT? bname[r]: rname[r]);
}

inspn(s, p, flag, n)
char *s;
union tree *p;
{
	printf("\t%s\t", s);
	pname(p, flag);
	printf(",%d\n", flag&BYT? n&0377: W(n));
}

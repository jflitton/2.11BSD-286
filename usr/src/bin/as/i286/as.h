/*
 * The assembler for the 80286.
 *
 * It reads the output of the C compiler's second pass (lib/ccom/i286)
 * and the C library's assembly files.  Both are in NASM syntax.  This
 * assembler reads as much of that syntax as they use, so either
 * assembler handles them.  It writes an object file (a.out.h).  With
 * -b it writes only the bytes, as NASM's -f bin does, for a boot block.
 *
 * It makes two passes over the source.  The first pass finds the size
 * of everything, taking every jump to be short, and records the jumps.
 * Between the passes, relax() makes long each jump that does not reach
 * its target, and moves the labels to match.  The second pass writes
 * the object.
 *
 * On the 286 the assembler's tables must fit in its 64K data segment,
 * and its own variables, stack and file buffers use about 27K of that.
 * So the compiler's labels, of which one file may have a thousand or
 * two, are stored by number, not by name.  The jumps are kept in
 * segments of their own (segalloc), outside that 64K.
 */
#include <stdio.h>

#ifndef i286
#define	__far			/* when not built on the 286 */
#endif

#define	LINESZ	512		/* a source line, macros expanded */
#define	NAMESZ	64		/* a name */
#define	NHASH	257
#define	NINCL	4		/* %include depth; also the most -I dirs */
#define	NSEGN	24		/* segment names in one file */
#define	NNAMED	12		/* named segments in the object, besides
				   text, data and bss */

/*
 * Where a symbol or a value lies: in one of the object's segments,
 * given by its number in the object, or nowhere.  The first three are
 * text, data and bss.  The ones after them are named segments, such as
 * the one a far variable is in (a.out.h).
 */
#define	SUNDEF	0		/* not defined here */
#define	STEXT	1
#define	SDATA	2
#define	SBSS	3
#define	SNAMED	4		/* the first named one */
#define	NSECT	(SNAMED + NNAMED)
#define	SABS	31		/* a number */

struct sym {
	struct	sym *s_next;	/* the next with the same hash */
	struct	sym *s_link;	/* the next label in the text, by address */
	union {
		char	*u_name;
		unsigned u_num;	/* FNUM: the number after L or LL */
	} s_u;
	unsigned s_value;
	unsigned s_stmt;	/* the line that defined it; 0 for none yet */
	int	s_index;	/* its number in the object, or -1 */
	char	s_sect;
	char	s_flags;
};

#define	FGLOBAL	01		/* global */
#define	FEXTERN	02		/* extern */
#define	FCOMMON	04		/* common: s_value is its size */
#define	FUSED	010		/* something refers to it */
#define	FLOCAL	020		/* a compiler label, or a name with a dot:
				   kept out of the symbol table */
#define	FNUM	040		/* a compiler label, L12 or LL12: only its
				   number is stored, not its name */
#define	FLL	0100		/*	LL12 */

#define	s_name	s_u.u_name
#define	s_num	s_u.u_num

/*
 * A value.  It is a number, or an address in one of this file's
 * segments (e_sect and e_val), or a symbol defined elsewhere plus a
 * number to add (e_sym, with e_sect SUNDEF).
 */
struct expr {
	long	e_val;
	struct	sym *e_sym;
	char	e_sect;
	char	e_seg;		/* the value is the selector of its segment:
				   `seg X', or a segment or group name */
	char	e_fwd;		/* it refers to a symbol defined later, so
				   no encoding size is chosen from it */
};

/*
 * An operand.
 */
struct opnd {
	char	o_kind;
	char	o_reg;		/* which register */
	char	o_size;		/* 1, 2, 4, 8 or 10 as written; else 0 */
	char	o_dist;		/* far, near or short, as written */
	char	o_rm;		/* K_MEM: its r/m, or -1 with no register */
	char	o_over;		/* K_MEM: a segment override prefix, or 0 */
	unsigned o_segv;	/* K_FAR: the segment */
	struct	expr o_e;	/* the displacement, or the value */
};

#define	K_NONE	0
#define	K_REG	1		/* ax cx dx bx sp bp si di */
#define	K_REG8	2		/* al cl dl bl ah ch dh bh */
#define	K_SREG	3		/* es cs ss ds */
#define	K_MEM	4
#define	K_IMM	5
#define	K_ST	6		/* st0 ... st7 */
#define	K_FAR	7		/* SEG:OFF, with SEG a number */

#define	D_FAR	1
#define	D_NEAR	2
#define	D_SHORT	3

/*
 * An instruction or a directive.  Its class picks the code that reads
 * its operands, and i_op and i_arg are parameters for that code.
 */
struct insn {
	char	*i_name;
	char	i_class;
	char	i_arg;
	int	i_op;
};

#define	C_DIR	0		/* a directive: i_op says which */
#define	C_TIMES	1		/* times N, then another instruction */
#define	C_PREFIX 2		/* a prefix byte, then an instruction */
#define	C_NONE	3		/* no operands: one byte */
#define	C_NONE2	4		/*	two bytes, after a wait if i_arg */
#define	C_ALU	5		/* add or adc sbb and sub xor cmp: i_op is
				   the number, 0 to 7 */
#define	C_MOV	6
#define	C_TEST	7
#define	C_XCHG	8
#define	C_LXS	9		/* lea les lds bound: i_op is the opcode */
#define	C_PUSH	10
#define	C_POP	11
#define	C_INCDEC 12		/* i_op is 0 or 1 */
#define	C_UN	13		/* not neg mul imul div idiv: 2 to 7 */
#define	C_IMUL	14
#define	C_SHIFT	15		/* rol ror rcl rcr shl shr sar: 0 to 7 */
#define	C_JMP	16
#define	C_CALL	17
#define	C_JCC	18		/* i_op is the short jump's opcode */
#define	C_LOOP	19		/* loop jcxz: short only */
#define	C_RET	20		/* i_op is the opcode with no operand */
#define	C_INT	21
#define	C_IN	22
#define	C_OUT	23
#define	C_ENTER	24
#define	C_FARITH 25		/* fadd fmul fcom fcomp fsub ... : 0 to 7 */
#define	C_FARITHP 26		/* faddp ...: i_op is the byte after DE */
#define	C_FIARITH 27		/* fiadd ...: 0 to 7 */
#define	C_FLD	28		/* fld fst fstp: 0, 2, 3 */
#define	C_FILD	29		/* fild fist fistp: 0, 2, 3 */
#define	C_FSTI	30		/* fxch ffree: 2 bytes, plus st's number */
#define	C_FMEM	31		/* fldcw ...: i_op is the opcode and /n */
#define	C_FSTSW	32
#define	C_PROT	33		/* lgdt ...: 0F, i_op's high byte, /n */
#define	C_LAR	34		/* lar lsl: 0F and i_op */
#define	C_ARPL	35

#define	D_DB	1		/* i_arg is the size of one item */
#define	D_RES	2		/*	the same */
#define	D_ALIGN	3
#define	D_GLOBAL 4
#define	D_EXTERN 5
#define	D_COMMON 6
#define	D_SEGMENT 7
#define	D_IGNORE 8		/* bits, cpu */
#define	D_GROUP	9		/* its name means the data's selector */
#define	D_ORG	10		/* the image's load address (-b) */
#define	D_INCBIN 11		/* a file's bytes */

/*
 * A jump whose length is not known until the lengths of all the jumps
 * are known.  An `align' in the text is recorded here too, since the
 * padding it adds changes as the jumps grow.  So is a `times' whose
 * count is computed from $: it fills up to a fixed place.
 */
struct jump {
	unsigned j_loc;		/* its address, with all jumps before it
				   short */
	unsigned j_stmt;	/* the line it is on */
	int	j_adj;		/* how much the code before it has grown */
	struct	sym *j_sym;	/* its target */
	int	j_off;		/*	plus this offset */
	char	j_kind;
	char	j_long;
};

#define	J_JMP	0		/* 2 bytes, or 3 */
#define	J_COND	1		/* 2 bytes, or 5: a jump over a jump */
#define	J_ALIGN	2		/* j_off is the boundary */
#define	J_FILL	3

/*
 * The jumps, in the order the first pass meets them.  A block holds
 * 1024 jumps (12K) in a segment of its own.  A file from the compiler
 * needs one or two blocks.
 */
#define	JBLK	1024
struct jblk {
	struct	jblk __far *jb_next;
	struct	jump jb_j[JBLK];
};

extern	int	pass;
extern	int	nerr;
extern	unsigned stmt;
extern	int	sect;
extern	unsigned loc[NSECT];
extern	int	nsect;
extern	char	*sectname[NSECT];
extern	char	*sectgrp[NSECT];
extern	char	*lp;
extern	struct	sym *hashtab[NHASH];
extern	struct	sym *lastlab;
extern	struct	sym *text0;
extern	struct	sym *exsym;
extern	int	nexsym;
extern	char	*outfile;
extern	struct	insn insns[];
extern	int	ninsns;
extern	struct	opnd op[3];
extern	int	nop;
extern	unsigned here;
extern	int	model;
extern	int	flat;
extern	unsigned origin;
extern	int	usedhere;

#define	P_ADD	8		/* how tightly + and - bind (binary) */

/*
 * Whether a character can begin a name, and whether it can appear in
 * one (idtab, as0.c).  These tests run on every character of every
 * line, in both passes.  As functions they took a fifth of the time.
 */
#define	ID_START	01
#define	ID_CHAR		02
extern	char	idtab[];
#define	idstart(c)	(idtab[(c) & 0377] & ID_START)
#define	idchar(c)	(idtab[(c) & 0377] & ID_CHAR)

struct	sym *lookup(), *symbol();
struct	insn *findinsn();
struct	jump __far *newjump(), __far *nextjump();
char	*alloc(), *save(), *symname();
long	number();

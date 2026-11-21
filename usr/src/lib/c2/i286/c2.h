/*
 * Header for object code improver, for the 80286
 *
 *	c2 reads the NASM assembly that the compiler's second pass
 *	writes (../../ccom/i286):
 *
 *		name:
 *			mov	ax,word [bp-4]
 *
 *	A label starts its line.  Everything else follows a tab.
 */

#include <stdio.h>

#define	MAXCPS	40

#ifndef	CHECK
#define	CHECK(x)
#endif

/*
 * equop never treats two lines whose op is below MOV as the same.
 * Op 0 is a line that c2 does not know: an instruction that is not in
 * its table, or a directive.  c2 never moves code across such a line,
 * and never deletes one.
 */
#define	JBR	1
#define	CBR	2
#define	JMP	3
#define	LABEL	4
#define	DLABEL	5
#define	EROU	7		/* ret, retf */
#define	JSW	9
#define	MOV	10
#define	LEA	11
#define	PUSH	12
#define	POP	13
#define	CMP	14
#define	TEST	15
#define	ADD	16
#define	SUB	17
#define	AND	18
#define	OR	19
#define	XOR	20
#define	ADC	21
#define	SBB	22
#define	INC	23
#define	DEC	24
#define	NEG	25
#define	NOT	26
#define	SHIFT	27		/* shl, shr, sar, rcl, rcr */
#define	XCHG	28
#define	CBW	29
#define	CWD	30
#define	MUL	31		/* imul, mul, idiv, div */
#define	JSR	32
#define	LEAVE	33
#define	END	34
#define	LES	35		/* ES and a register from a far pointer */

#define	JEQ	0
#define	JNE	1
#define	JLE	2
#define	JGE	3
#define	JLT	4
#define	JGT	5
#define	JLO	6
#define	JHI	7
#define	JLOS	8
#define	JHIS	9
#define	JPL	10
#define	JMI	11

#define	LSIZE	512

struct node {
	char	op;
	char	subop;
	struct	node	*forw;
	struct	node	*back;
	struct	node	*ref;
	int	labno;
	char	*code;
	int	refc;
	int	mark;
};

struct optab {
	char	*opstring;
	int	opcode;
};
extern	struct optab optab[];

char	line[LSIZE];
struct	node	first;
char	*curlp;
int	nbrbr;
int	nsaddr;
int	redunm;
int	iaftbr;
int	njp1;
int	nrlab;
int	nxjump;
int	ncmot;
int	nrevbr;
int	loopiv;
int	nredunj;
int	nskip;
int	ncomj;
int	nfwd;
int	ndead;
int	nbool;

int	nchange;
int	isn;
int	debug;
extern	char revbr[];

/*
 * regs[] holds what each register is known to contain, written as the
 * compiler writes an operand: "word [bp-4]", "12" or "si".  An address
 * that lea computed is "&[bp-4]".  A copy of SS, which never changes,
 * is "ss".  regs[ESBX] holds the far pointer that les loaded into ES
 * and BX, such as "far [bp+6]", while they still hold it.  regs[ES]
 * holds what was moved into ES, such as "CLIST" or "word [bp-2]",
 * while ES still holds it.
 */
#define	AX	0
#define	BX	1
#define	CX	2
#define	DX	3
#define	SI	4
#define	DI	5
#define	NREG	6
#define	ESBX	6
#define	ES	7
#define	NTRACK	8
char	regs[NTRACK][MAXCPS + 1];
char	rt1[LSIZE];
char	rt2[LSIZE];
extern	char *rname[];

#define	LABHS	127
#define	OPHS	101

struct optab *ophash[OPHS];
struct	node *nonlab();
char	*copy();
struct	node *insertl();
struct	node *codemove();
char	*alloc();
char	*index();

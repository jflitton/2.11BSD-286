/*
 * Copyright (c) 1986 Regents of the University of California.
 * All rights reserved.  The Berkeley software License Agreement
 * specifies the terms and conditions for redistribution.
 *
 *	@(#)exec.h	1.2 (2.11BSD GTE) 10/31/93
 */

#ifndef _EXEC_
#define _EXEC_
/*
 * Header prepended to each a.out file.  The whole file is: this header,
 * a struct exseg for each of the a_nseg segments, the contents of each
 * segment in turn (each padded to an even length), the symbol table,
 * and the string table.
 *
 * Segments are numbered from 1.  A running program addresses segment N
 * with a selector that is fixed when the file is made (LSEL(N),
 * machine/seg.h).
 *
 * An object file, which the assembler writes and the linker reads, has
 * the same layout with A_OBJECT as its magic number.  It has three
 * segments, the text, the data and the bss (which has no contents in
 * the file), and then any named segments.  Its relocation lies between
 * the segments' contents and the symbol table (a.out.h).
 */
struct	exec {
unsigned short	a_magic;	/* magic number */
unsigned short	a_model;	/* memory model */
unsigned short	a_nseg;		/* number of segments */
unsigned short	a_eseg;		/* entry point: segment, */
unsigned short	a_entry;	/*	and offset */
unsigned short	a_dseg;		/* the segment DS and SS hold at start */
unsigned short	a_stack;	/* size of the stack, which goes below
				   that segment's data */
unsigned short	a_flags;	/* A_LOWSTACK in a program */
unsigned long	a_syms;		/* size of symbol table */
unsigned long	a_strs;		/* size of string table */
};

struct	exseg {
unsigned short	xs_type;	/* XS_CODE or XS_DATA */
unsigned short	xs_nrel;	/* in an object, its number of
				   relocation entries; else 0 */
unsigned long	xs_filesz;	/* bytes in the file */
unsigned long	xs_memsz;	/* bytes in memory: the rest are zero */
};

/*
 * The header followed by the table of segments.  (The PDP-11 has the
 * sizes of its overlays there, struct ovlhdr.)  A program reads this to
 * find the symbol table, which follows the segments (a.out.h).  A file
 * has fewer segments than a process has slots (NSEG, machine/seg.h).
 */
#define	NXSEG		31
struct	xexec {
	struct	exec	e;
	struct	exseg	x[NXSEG];
};

#define	A_MAGIC		0x0286	/* a program */
#define	A_OBJECT	0x0186	/* an object file */

/*
 * a_flags.  A program's stack is the first a_stack bytes of its data
 * segment, and the segment's contents in the file go above it.  A
 * program made before that layout lacks the flag, and is not run.
 */
#define	A_LOWSTACK	01

#define	A_SMALL		1	/* one code segment, near data */
#define	A_MEDIUM	2	/* many code segments, near data */
#define	A_LARGE		3	/* many of both: pointers are far */

#define	XS_CODE		1
#define	XS_DATA		2

#endif

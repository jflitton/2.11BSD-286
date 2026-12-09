/*-
 * Copyright (c) 1991 The Regents of the University of California.
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 * 3. All advertising materials mentioning features or use of this software
 *    must display the following acknowledgement:
 *	This product includes software developed by the University of
 *	California, Berkeley and its contributors.
 * 4. Neither the name of the University nor the names of its contributors
 *    may be used to endorse or promote products derived from this software
 *    without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE REGENTS AND CONTRIBUTORS ``AS IS'' AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED.  IN NO EVENT SHALL THE REGENTS OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
 * OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
 * HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 * LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
 * OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 *
 *	@(#)a.out.h	5.6.1 (2.11BSD GTE) 1/6/94
 */

#ifndef	_AOUT_H_
#define	_AOUT_H_

#include <sys/exec.h>

/*
 * The 286's format (sys/exec.h).  It has none of the PDP-11's magic
 * numbers or overlays.  The contents of the segments start after the
 * segment table, and the symbol table follows the last segment.  Each
 * segment is padded to an even length in the file.
 */
#define	N_BADMAG(x)	((x).a_magic != A_MAGIC && (x).a_magic != A_OBJECT)

/*
 * An object file's relocation entries follow the contents of the
 * segments.  Each segment's entries come in turn, xs_nrel of them
 * (sys/exec.h), sorted by r_addr.  An entry names a word of the segment
 * that the linker must change.  The change depends on where the
 * entry's target, a symbol or one of the file's own segments, is placed
 * when the program is linked.
 *
 * The PDP-11 has a relocation word for each word of the text and the
 * data.  A 286 instruction can have an address at any byte, and few of
 * its words are addresses.
 */
struct reloc {
	unsigned short	r_addr;	/* where the word is in its segment */
	unsigned short	r_sym;	/* with R_EXT, a symbol's index in the
				   symbol table, from 0; else the number
				   of one of this file's segments, from 1 */
	unsigned short	r_type;
};

#define	R_OFF	1	/* add the target's offset in its segment */
#define	R_SEG	2	/* the selector of the target's segment */
#define	R_PCREL	3	/* add the target's distance from the start of
			   this file's part of the word's segment.  The
			   word holds the amount to add, less the offset
			   at which the word ends */
#define	R_TYPE	0x0f
#define	R_EXT	0x10	/* r_sym is a symbol */
#define	R_CALL	0x20	/* with R_OFF: the word is the offset of a far
			   call.  The byte before it is the call's
			   opcode, and the next entry is the R_SEG of
			   the same target.  The linker makes the call
			   near when the target is in the segment the
			   call is in */

/*
 * An object has three segments, the text, the data and the bss.  It
 * may have more after them: named segments for data that is not in the
 * program's data segment, such as a far variable or the kernel's
 * network data (NET_GROUP).  A symbol of type N_SEGNAME names each
 * named segment, and its n_ovly is the segment's number.  If the
 * segment is in a group, a symbol of type N_GRPNAME with the same
 * n_ovly names the group.  These symbols come first in the symbol
 * table.  The linker joins every file's part of a named segment, in the
 * order the files are linked.  All the segments of one group become one
 * segment of the program.  Other named segments share the program's
 * segments as space allows.  A symbol in a named segment has type
 * N_DATA, and the segment's number in n_ovly.  n_ovly is 0 for a symbol
 * in one of the three standard segments.
 */

#define	N_TXTOFF(x) \
	((off_t)sizeof(struct exec) + (x).a_nseg * (off_t)sizeof(struct exseg))

/*
 * These take the header together with the segment table, a struct
 * xexec.  They call functions because they must sum the segments'
 * sizes.
 */

#include <sys/types.h>

off_t	n_stroff(), n_symoff();

#define	N_STROFF(e) (n_stroff(&e))
#define	N_SYMOFF(e) (n_symoff(&e))

#define	_AOUT_INCLUDE_
#include <nlist.h>

#endif	/* !_AOUT_H_ */

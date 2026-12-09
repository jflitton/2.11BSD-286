/*
 * The assembler for the 80286: the object file (a.out.h).
 *
 * The second pass writes the text and the data, each at its place in
 * the file, and the text's relocation after them.  The relocation of
 * the data and of the named segments goes to a temporary file until
 * the size of the text's relocation is known.  The contents of a named
 * segment, which are small, are written at their place in the file as
 * they come.
 *
 * An image (-b) is the text and nothing else.  Its addresses are those
 * of the place it is loaded at (org).
 */
#include "as.h"
#include <a.out.h>

int	sect;			/* the segment being assembled */
unsigned loc[NSECT];		/* and the address reached in each */

static	FILE	*sfp[NSECT];	/* the contents of the text and the data */
static	FILE	*nfp;		/*	and of the named segments */
static	int	nfpsect;	/* which one nfp is positioned in */
static	FILE	*rfp;		/* the text's relocation */
static	FILE	*xfp;		/* all the other segments' relocation */
static	unsigned nrel[NSECT];
static	unsigned size[NSECT];	/* as the first pass found them */
static	unsigned fsize[NSECT];	/* a named one's, up to its last byte */
static	unsigned wpos[NSECT];	/* and how much of that is written */
static	long	noff[NSECT];	/* its offset in the file */
static	char	tmpname[] = "/tmp/asXXXXXX";
static	unsigned nsym;
static	int	relflag;	/* R_CALL, for a far call's offset */

#define	even(n)	(((long)(n) + 1) & ~1L)

/*
 * Write a byte to the current segment.  In the file, a named segment
 * holds only the bytes up to the last one written.  Space reserved
 * before that byte (oskip) is written out as zeros when the byte
 * comes.
 */
ob(b)
{
	register s;

	s = sect;
	if (pass == 2) {
		if (s >= SNAMED) {
			if (nfpsect != s) {
				fseek(nfp, noff[s] + wpos[s], 0);
				nfpsect = s;
			}
			for (; wpos[s] < loc[s]; wpos[s]++)
				putc(0, nfp);
			putc(b, nfp);
			wpos[s]++;
		} else if (s != SBSS)
			putc(b, sfp[s]);
		else if (b)
			error("the bss cannot have anything in it", "");
	}
	if (loc[s]++ == 0177777)
		fatal("more than 64K in a segment", "");
	if (s >= SNAMED && loc[s] > fsize[s])
		fsize[s] = loc[s];
}

ow(w)
{
	ob(w);
	ob(w >> 8);
}

/*
 * Reserve n bytes, which are zero.
 */
oskip(n)
long n;
{
	if (n + loc[sect] > 0177777L)
		fatal("more than 64K in a segment", "");
	if (sect == SBSS || sect >= SNAMED)
		loc[sect] += (unsigned)n;
	else
		while (--n >= 0)
			ob(0);
}

/*
 * Record that the word about to be written must be relocated when the
 * program is linked.
 */
static
reloc(type, e)
register struct expr *e;
{
	struct reloc r;
	short s;

	if (sect == SBSS)
		return;
	if (flat) {
		/* an image is not linked: it can refer only to its
		   own text */
		if (type != R_OFF || e->e_sect != STEXT)
			error("an image has no segments and no other files", "");
		return;
	}
	r.r_addr = loc[sect];
	if (e->e_sect == SUNDEF) {
		if (e->e_sym == NULL || e->e_sym->s_index < 0)
			return;
		r.r_sym = e->e_sym->s_index;
		type |= R_EXT;
	} else
		r.r_sym = e->e_sect;
	r.r_type = type | relflag;
	if (sect == STEXT)
		fwrite((char *)&r, sizeof r, 1, rfp);
	else {
		s = sect;
		fwrite((char *)&s, sizeof s, 1, xfp);
		fwrite((char *)&r, sizeof r, 1, xfp);
	}
	nrel[sect]++;
}

/*
 * Write a value as a word: a number, an address, or the selector of an
 * address's segment.  In an image an address includes the load
 * address (origin).
 */
oword(e)
register struct expr *e;
{
	if (e->e_seg) {
		if (pass == 2)
			reloc(R_SEG, e);
		ow(0);
		return;
	}
	if (pass == 2 && e->e_sect != SABS)
		reloc(R_OFF, e);
	ow((int)e->e_val + (flat && e->e_sect == STEXT ? origin : 0));
}

/*
 * Write the offset of a far call, which its segment follows.  The
 * entry says that it is one, so that the linker can make the call near
 * when the function is in the segment the call is in (R_CALL, a.out.h).
 */
ocall(e)
struct expr *e;
{
	relflag = R_CALL;
	oword(e);
	relflag = 0;
}

obyte(e)
register struct expr *e;
{
	if (pass == 2 && !isnum(e))
		error("an address will not go in a byte", "");
	ob((int)e->e_val);
}

/*
 * Write a word that is the distance to the target from the end of the
 * word.
 */
orel(e)
register struct expr *e;
{
	if (pass == 2) {
		if (e->e_seg || e->e_sect == SABS)
			error("a jump or a call to what is no address", "");
		else if (e->e_sect != sect)
			reloc(R_PCREL, e);
	}
	ow((int)e->e_val - (int)(loc[sect] + 2));
}

/*
 * The same in a byte.  The target must be in this segment and within
 * reach of a signed byte.
 */
oshort(e)
register struct expr *e;
{
	long d;

	d = (e->e_val & 0177777L) - ((long)loc[sect] + 1);
	if (pass == 2 && (e->e_seg || e->e_sect != sect || d < -128 ||
	    d > 127))
		error("a short jump does not reach", "");
	ob((int)d);
}

/*
 * Does the symbol go in the object's symbol table?  Those that do are
 * the ones other files use, and this file's own labels that are not
 * compiler labels.
 */
static
wanted(sp)
register struct sym *sp;
{
	if (sp->s_flags & FCOMMON)
		return(1);
	if (sp->s_stmt == 0)
		return(sp->s_flags & FUSED);
	if (sp->s_flags & FGLOBAL)
		return(1);
	return(sp->s_sect != SABS && (sp->s_flags & FLOCAL) == 0);
}

/*
 * Before the second pass: number the symbols, and open the object file
 * once for each part of it that is written at the same time.  The
 * first symbols are the names of the named segments and of their
 * groups.
 */
outstart()
{
	register struct sym *sp;
	register i;
	long off;

	for (i = 0; i < nsect; i++)
		size[i] = loc[i];
	if (flat) {
		if (origin + (long)size[STEXT] > 0200000L)
			fatal("an image cannot go past 64K", "");
		if ((sfp[STEXT] = fopen(outfile, "w")) == NULL)
			fatal("cannot create %s", outfile);
		return;
	}
	nsym = 0;
	for (i = SNAMED; i < nsect; i++)
		nsym += sectgrp[i] ? 2 : 1;
	for (i = 0; i < NHASH; i++)
		for (sp = hashtab[i]; sp; sp = sp->s_next)
			if (wanted(sp))
				sp->s_index = nsym++;
	if ((sfp[STEXT] = fopen(outfile, "w")) == NULL ||
	    (sfp[SDATA] = fopen(outfile, "r+")) == NULL ||
	    (nfp = fopen(outfile, "r+")) == NULL ||
	    (rfp = fopen(outfile, "r+")) == NULL)
		fatal("cannot create %s", outfile);
	mktemp(tmpname);
	if ((xfp = fopen(tmpname, "w+")) == NULL)
		fatal("cannot create %s", tmpname);
	unlink(tmpname);
	off = sizeof(struct exec) + (nsect - 1) * sizeof(struct exseg);
	fseek(sfp[STEXT], off, 0);
	off += even(size[STEXT]);
	fseek(sfp[SDATA], off, 0);
	off += even(size[SDATA]);
	nfpsect = 0;
	for (i = SNAMED; i < nsect; i++) {
		noff[i] = off;
		off += even(fsize[i]);
		wpos[i] = 0;
	}
	fseek(rfp, off, 0);
}

static
put4(n, f)
long n;
register FILE *f;
{
	putc((int)n, f);
	putc((int)(n >> 8), f);
	putc((int)(n >> 16), f);
	putc((int)(n >> 24), f);
}

/*
 * Write one symbol table entry.
 */
static
putsym(f, strx, type, ovly, value)
FILE *f;
long strx;
unsigned value;
{
	struct nlist n;

	n.n_un.n_strx = strx;
	n.n_type = type;
	n.n_ovly = ovly;
	n.n_value = value;
	fwrite((char *)&n, sizeof n, 1, f);
}

/*
 * After the second pass: write the rest of the object, and its header
 * last.
 */
outfinish()
{
	register struct sym *sp;
	register FILE *f;
	register i;
	struct exec hdr;
	struct exseg seg;
	struct reloc r;
	long strx;
	int c, t;
	short s;

	if (nerr)
		return;
	for (i = STEXT; i < nsect; i++)
		if (loc[i] != size[i])
			fatal("the passes do not agree (phase error)", "");
	if (flat) {
		/* only the bytes, with no header or symbols */
		if (ferror(sfp[STEXT]))
			fatal("error writing %s", outfile);
		fclose(sfp[STEXT]);
		return;
	}
	for (i = STEXT; i <= SDATA; i++) {
		if (size[i] & 1)
			putc(0, sfp[i]);
		if (ferror(sfp[i]))
			fatal("error writing %s", outfile);
		fclose(sfp[i]);
	}
	for (i = SNAMED; i < nsect; i++)
		if (fsize[i] & 1) {
			fseek(nfp, noff[i] + fsize[i], 0);
			putc(0, nfp);
		}
	if (ferror(nfp))
		fatal("error writing %s", outfile);
	fclose(nfp);
	f = rfp;
	for (t = SDATA; t < nsect; t++) {
		rewind(xfp);
		while (fread((char *)&s, sizeof s, 1, xfp) == 1 &&
		    fread((char *)&r, sizeof r, 1, xfp) == 1)
			if (s == t)
				fwrite((char *)&r, sizeof r, 1, f);
	}
	fclose(xfp);
	strx = 4;
	for (i = SNAMED; i < nsect; i++) {
		putsym(f, strx, N_SEGNAME, i, 0);
		strx += strlen(sectname[i]) + 1;
		if (sectgrp[i]) {
			putsym(f, strx, N_GRPNAME, i, 0);
			strx += strlen(sectgrp[i]) + 1;
		}
	}
	for (i = 0; i < NHASH; i++)
		for (sp = hashtab[i]; sp; sp = sp->s_next) {
			if (sp->s_index < 0)
				continue;
			/* its type says which of the three segments it
			   is in, and n_ovly says which named one */
			c = 0;
			if (sp->s_stmt == 0) {
				t = N_UNDF | N_EXT;
				if ((sp->s_flags & FCOMMON) == 0)
					sp->s_value = 0;
			} else {
				if (sp->s_sect == SABS)
					t = N_ABS;
				else if (sp->s_sect >= SNAMED) {
					t = N_DATA;
					c = sp->s_sect;
				} else
					t = N_TEXT + sp->s_sect - STEXT;
				if (sp->s_flags & FGLOBAL)
					t |= N_EXT;
			}
			putsym(f, strx, t, c, sp->s_value);
			strx += strlen(symname(sp)) + 1;
		}
	put4(strx, f);
	for (i = SNAMED; i < nsect; i++) {
		fputs(sectname[i], f);
		putc(0, f);
		if (sectgrp[i]) {
			fputs(sectgrp[i], f);
			putc(0, f);
		}
	}
	for (i = 0; i < NHASH; i++)
		for (sp = hashtab[i]; sp; sp = sp->s_next)
			if (sp->s_index >= 0) {
				fputs(symname(sp), f);
				putc(0, f);
			}
	fseek(f, 0L, 0);
	hdr.a_magic = A_OBJECT;
	hdr.a_model = model;
	hdr.a_nseg = nsect - 1;
	hdr.a_eseg = 0;
	hdr.a_entry = 0;
	hdr.a_dseg = 0;
	hdr.a_stack = 0;
	hdr.a_flags = 0;
	hdr.a_syms = (long)nsym * sizeof(struct nlist);
	hdr.a_strs = strx;
	fwrite((char *)&hdr, sizeof hdr, 1, f);
	for (i = STEXT; i < nsect; i++) {
		seg.xs_type = i == STEXT ? XS_CODE : XS_DATA;
		seg.xs_nrel = nrel[i];
		seg.xs_filesz = i == SBSS ? 0 : i >= SNAMED ? fsize[i] :
		    size[i];
		seg.xs_memsz = size[i];
		fwrite((char *)&seg, sizeof seg, 1, f);
	}
	if (ferror(f))
		fatal("error writing %s", outfile);
	fclose(f);
}

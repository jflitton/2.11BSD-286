/*
 * Find where the symbol and string tables are in an executable in the
 * 286's format (sys/exec.h), for the macros N_SYMOFF and N_STROFF in
 * a.out.h.  The PDP-11's ../../pdp/gen/nsym.c adds up the text, data
 * and overlays.  Here the tables follow the header, the segment table
 * and the segments, each segment padded to an even length.
 */

#include <a.out.h>

off_t
n_symoff(ep)
	register struct xexec *ep;
{
	register int i;
	off_t l;

	l = N_TXTOFF(ep->e);
	for (i = 0; i < ep->e.a_nseg && i < NXSEG; i++) {
		l += (ep->x[i].xs_filesz + 1) & ~1L;
		/* an object file's relocation records */
		l += (long)ep->x[i].xs_nrel * sizeof(struct reloc);
	}
	return (l);
}

off_t
n_stroff(ep)
	register struct xexec *ep;
{
	return (n_symoff(ep) + ep->e.a_syms);
}

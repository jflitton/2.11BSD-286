# The C compiler's second pass for the 80286.
#
# ../c0, the first pass, is the PDP-11 compiler's c0.  The few 80286
# changes are under #ifdef i286.  c1, the second pass, is built from
# this directory.  It keeps ../c1's reader for the first pass's output
# and ../c1's expression optimizer.  It has its own code generator and
# tables in place of ../c1's (c10.c, and c15.c for longs).  It writes
# assembly for NASM.
#
# From the top of the repository:
#
#	make -C usr/src/lib/ccom/i286 host
#
# makes obj/host/ccom/c0 and obj/host/ccom/c1.  These are both passes
# compiled by and for the build machine, where tools/ncc runs them.
# They are for working on the compiler.  Their output goes through the
# system's assembler and linker on the build machine, and tests/ccom
# runs the result.  The target also makes the other tools needed to
# compile a program with these passes, each by its own Makefile:
# obj/host/ccom/cpp, the preprocessor (../../cpp/i286), run on c0's
# input; obj/host/ccom/c2, the object code improver (../../c2/i286),
# run on c1's output; and as and ld (../../../bin/as/i286,
# ../../../bin/ld/i286).  This Makefile needs GNU make.
#
# The passes are written for a machine whose int is 16 bits, whose long
# is 32 and whose arguments are all on the stack.  Both are given a
# type of 32 bits for their long constants (LTYPE).  The second keeps
# its other constants to 16 bits whatever it is compiled with (W, in
# c1.h).  The first does not; on this machine it may differ from itself
# on the 286 where a constant overflows.  And its outcode, and what
# prints its messages, are replaced, by hostout.c.

TOP:=	$(abspath ../../../../..)
SRC=	..
H=	$(TOP)/obj/host/ccom
HOSTCC=	cc
HOSTCFLAGS= -std=gnu89 -w -fno-strict-aliasing -fcommon -fsigned-char \
	-Wno-error=return-mismatch -Wno-error=return-type \
	-Wno-error=implicit-function-declaration -Wno-error=implicit-int \
	-Wno-error=int-conversion -Wno-error=incompatible-pointer-types \
	-Di286 -DLTYPE=int

C0=	c00.c c02.c c03.c c05.c ansi.c
C1=	c10.c c11.c c12.c c13.c c14.c c15.c

host:	$(H)/c0 $(H)/c1
	@$(MAKE) --no-print-directory -C $(SRC)/../cpp/i286 host
	@$(MAKE) --no-print-directory -C $(SRC)/../c2/i286 host
	@$(MAKE) --no-print-directory -C $(SRC)/../../bin/as/i286 host
	@$(MAKE) --no-print-directory -C $(SRC)/../../bin/ld/i286 host

$(H):
	@mkdir -p $@

$(H)/c0: $(addprefix $(SRC)/,$(C0) c01.c c04.c c0.h) hostout.c | $(H)
	@echo hostcc c0
	@sed 's/^w*error(s, p1/upstream_&/' $(SRC)/c01.c > $(H)/c01.c
	@sed 's/^outcode(s, a)/upstream_outcode(s, a)/' $(SRC)/c04.c > $(H)/c04.c
	@$(HOSTCC) $(HOSTCFLAGS) -I$(SRC) -o $@ $(addprefix $(SRC)/,$(C0)) \
	    $(H)/c01.c $(H)/c04.c hostout.c

$(H)/c1: $(C1) c1.h | $(H)
	@echo hostcc c1
	@$(HOSTCC) $(HOSTCFLAGS) -o $@ $(C1)

clean:
	rm -rf $(H)

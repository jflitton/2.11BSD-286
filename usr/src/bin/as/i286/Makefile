# The assembler for the 80286.
#
# ../as is the PDP-11 assembler, written in PDP-11 assembly.  This one
# is written in C.  It reads NASM syntax: the part of it that the C
# compiler's second pass writes (../../../lib/ccom/i286) and that the C
# library's assembly files use (../../../lib/libc/i286).  Those files
# were written for NASM before the system had its own assembler, and
# either assembler still handles them.  This assembler writes the
# system's object files (a.out.h), which ld (../../ld/i286) links into
# programs.  tests/as assembles the same files with this assembler and
# with NASM, and the two results must agree.
#
# From the top of the repository:
#
#	make -C usr/src/bin/as/i286 host
#
# builds obj/host/ccom/as.  It is compiled by and for the build machine
# (the machine the system is built on), where tools/ncc runs it on the
# compiler's output.  The host target in ../../../lib/ccom/i286 builds
# it too.  This Makefile needs GNU make.
#
# The object file header and its symbols are structures of shorts and
# longs, where a long is 32 bits (a.out.h, nlist.h, sys/exec.h).  The
# assembler writes these structures straight from memory.  On the build
# machine a long is not 32 bits, and a pointer is wider than 16 bits.
# So obj/host/ccom/include holds copies of those headers for the build
# machine, made here from the system's own with the types corrected
# (hostinc).  The build machine must also store the low byte of a
# number first, as the 286 does.

TOP:=	$(abspath ../../../../..)
H=	$(TOP)/obj/host/ccom
HI=	$(TOP)/obj/host/ccom/include
INC=	$(TOP)/usr/include
HOSTCC=	cc
HOSTCFLAGS= -std=gnu89 -w -fno-strict-aliasing -fcommon -fsigned-char \
	-fno-builtin \
	-Wno-error=return-mismatch -Wno-error=return-type \
	-Wno-error=implicit-function-declaration -Wno-error=implicit-int \
	-Wno-error=int-conversion -Wno-error=incompatible-pointer-types

SRCS=	as0.c as1.c as2.c as3.c

host:	$(H)/as

$(H) $(HI)/sys:
	@mkdir -p $@

HINC=	$(HI)/a.out.h $(HI)/nlist.h $(HI)/ar.h $(HI)/ranlib.h \
	$(HI)/sys/exec.h

hostinc: $(HINC)

$(HI)/a.out.h $(HI)/ar.h $(HI)/ranlib.h: $(HI)/%.h: $(INC)/%.h | $(HI)/sys
	@cp $< $@

$(HI)/nlist.h: $(INC)/nlist.h | $(HI)/sys
	@sed -e '/char \*n_name;.*In memory/d' \
	    -e 's/off_t n_strx/int n_strx/' \
	    -e 's/u_int	n_value/unsigned short n_value/' $< > $@

$(HI)/sys/exec.h: $(TOP)/usr/src/sys/h/exec.h | $(HI)/sys
	@sed 's/unsigned long/unsigned int/' $< > $@

$(H)/as: $(SRCS) as.h $(HINC) | $(H)
	@echo hostcc as
	@$(HOSTCC) $(HOSTCFLAGS) -I$(HI) -I. -o $@ $(SRCS)

clean:
	rm -f $(H)/as
	rm -rf $(HI)

.PHONY: host hostinc clean

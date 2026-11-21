# The link editor for the 80286.
#
# ../ld.c is the PDP-11 linker.  This one is a rewrite that follows its
# design.  Here a program is made of segments, and an object file's
# relocation is a list of the words to change (a.out.h).  The PDP-11's
# relocation has one word for each word of the file.
#
# From the top of the repository:
#
#	make -C usr/src/bin/ld/i286 host
#
# builds obj/host/ccom/ld, compiled by and for the build machine.  There
# tools/cc -ccom runs it on the assembler's output (../../as/i286).  The
# assembler's Makefile says what the build machine needs, and makes the
# headers this ld is compiled with there.  The host target in
# ../../lib/ccom/i286 builds it too.  Needs GNU make.

TOP:=	$(abspath ../../../../..)
H=	$(TOP)/obj/host/ccom
HI=	$(TOP)/obj/host/ccom/include
HOSTCC=	cc
HOSTCFLAGS= -std=gnu89 -w -fno-strict-aliasing -fcommon -fsigned-char \
	-fno-builtin \
	-Wno-error=return-mismatch -Wno-error=return-type \
	-Wno-error=implicit-function-declaration -Wno-error=implicit-int \
	-Wno-error=int-conversion -Wno-error=incompatible-pointer-types

host:	$(H)/ld

$(H):
	@mkdir -p $@

hostinc:
	@$(MAKE) --no-print-directory -C ../../as/i286 hostinc

$(H)/ld: ld.c $(TOP)/usr/include/a.out.h $(TOP)/usr/include/nlist.h \
		$(TOP)/usr/src/sys/h/exec.h | $(H) hostinc
	@echo hostcc ld
	@$(HOSTCC) $(HOSTCFLAGS) -I$(HI) -o $@ ld.c

clean:
	rm -f $(H)/ld

.PHONY: host hostinc clean

# The object code improver for the 80286.
#
# The PDP-11 c2 is in the directory above.  This is the same program
# for the code that the compiler's second pass writes here
# (../../ccom/i286).  c20.c is ../c20.c changed to read NASM assembly,
# with the 286's instructions in its table.  c21.c, which knows what
# the instructions do, is rewritten.
#
# From the top of the repository:
#
#	make -C usr/src/lib/c2/i286 host
#
# builds obj/host/ccom/c2, compiled by and for the build machine.  There
# tools/ncc -O runs it between the second pass and the assembler.  The
# host target in ../../ccom/i286 builds it too.  Needs GNU make.
#
# getline names a different function in the build machine's C library,
# so the host build renames c2's getline.

TOP:=	$(abspath ../../../../..)
H=	$(TOP)/obj/host/ccom
HOSTCC=	cc
HOSTCFLAGS= -std=gnu89 -w -fno-strict-aliasing -fcommon -fsigned-char \
	-fno-builtin \
	-Wno-error=return-mismatch -Wno-error=return-type \
	-Wno-error=implicit-function-declaration -Wno-error=implicit-int \
	-Wno-error=int-conversion -Wno-error=incompatible-pointer-types

host:	$(H)/c2

$(H):
	@mkdir -p $@

$(H)/c2: c20.c c21.c c2.h | $(H)
	@echo hostcc c2
	@sed 's/getline()/c2getline()/' c20.c > $(H)/c20.c
	@$(HOSTCC) $(HOSTCFLAGS) -I. -o $@ $(H)/c20.c c21.c

clean:
	rm -f $(H)/c2 $(H)/c20.c

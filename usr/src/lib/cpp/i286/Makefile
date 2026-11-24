# The preprocessor, /lib/cpp, built for the machine that the system is
# built on.
#
# On the 286, ../Makefile builds cpp in the small model.  cpp keeps
# everything in memory (LIBVMF=0).  The text of its macros and their
# names go in segments it gets from the system (segalloc(2)).  The rest
# is in its own data.  From the top of the repository,
#
#	make -C usr/src/lib/cpp/i286 host
#
# builds obj/host/ccom/cpp from the same source, compiled by and for
# the build machine.  tools/ncc runs it on every file that the cross
# compiler compiles there, as cc runs /lib/cpp on the 286.  The host
# target in ../../ccom/i286 builds it too.  This Makefile needs GNU make.
#
# The host cpp must write exactly what /lib/cpp writes.  So it gets the
# same settings as on the 286.  i286 is defined, so cpp predefines i286
# and none of the build machine's own names.  STDINC is the tree's
# usr/include, which is /usr/include on the 286.  CPPLONG is the 32-bit
# type for #if arithmetic: long on the 286, but here long is longer, so
# int.  NOSEGS is set because there are no segments to ask for here.
# What the 286 keeps in segments goes in ordinary memory instead.
# Because i286 is defined, the buffers and tables are those of a machine
# with a 16-bit int, and the same size as on the 286.  An #if sum that
# overflows gives the same result here as on the 286.

TOP:=	$(abspath ../../../../..)
H=	$(TOP)/obj/host/ccom
HOSTCC=	cc
HOSTCFLAGS= -std=gnu89 -w -fno-strict-aliasing -fcommon -fsigned-char \
	-fwrapv -Wno-error=return-mismatch -Wno-error=return-type \
	-Wno-error=implicit-function-declaration -Wno-error=implicit-int \
	-Wno-error=int-conversion -Wno-error=incompatible-pointer-types

host:	$(H)/cpp

$(H):
	@mkdir -p $@

$(H)/cpp: ../cpp.c ../cpc.c ../token.c ../cpp.h | $(H)
	@echo hostcc cpp
	@$(HOSTCC) $(HOSTCFLAGS) -Di286 -DLIBVMF=0 -DNOSEGS \
	    -DCPPLONG=int '-DSTDINC="$(TOP)/usr/include"' -I.. -o $@ \
	    ../cpp.c ../cpc.c ../token.c

clean:
	rm -f $(H)/cpp

.PHONY: host clean

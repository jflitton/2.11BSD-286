#
# Copyright (c) 1987 Regents of the University of California.
# All rights reserved.  The Berkeley software License Agreement
# specifies the terms and conditions for redistribution.
#
#	@(#)Makefile	5.6.3 (2.11BSD) 2026/11/26
#
# Machine dependent routines for the 286 are located here, as the
# PDP-11's are in ../pdp.  This Makefile is based on ../pdp's.  The
# routines are built for each of the 286's three models: i286lib for
# the small model, i286lib_m for the medium and i286lib_l for the large.
# i286lib_p is for profiling, which works only in the small model.
# ../Makefile puts each library into that model's C library.  In the
# large model's, it also puts gen's malloc.o in place of ../gen's.
# ../Makefile builds and installs the start-up code, csu, too.
# GNUmakefile builds the C library of each model on the machine where
# the system is built.  GNU make reads it before this file.
#
#	crt	the routines that compiled code calls for long arithmetic
#	gen	setjmp and longjmp, alloca, and the PDP-11's floating-point
#		routines; nlist's code to read this system's objects
#	net	byte order
#	sys	the system call stubs, generated from sys/syscalls.tab by
#		sys/mkstubs.c, and the calls that need more than a stub
#
ALL=	crt gen net sys
TAGSFILE=tags

i286lib i286lib_p i286lib_m i286lib_l: ${ALL}
	-mkdir tmp
	for i in ${ALL}; do (cd tmp; ar x ../$$i/$${i}lib); done
	ar cr i286lib `ls tmp/*.o | sort -t/ +1`
	rm -f tmp/*
	for i in ${ALL}; do (cd tmp; ar x ../$$i/$${i}lib_p); done
	ar cr i286lib_p `ls tmp/*.o | sort -t/ +1`
	rm -f tmp/*
	for i in ${ALL}; do (cd tmp; ar x ../$$i/$${i}lib_m); done
	ar cr i286lib_m `ls tmp/*.o | sort -t/ +1`
	rm -f tmp/*
	for i in ${ALL}; do (cd tmp; ar x ../$$i/$${i}lib_l); done
	ar cr i286lib_l `ls tmp/*.o | sort -t/ +1`
	rm -rf tmp

${ALL}:	FRC
	cd $@; make ${MFLAGS} DEFS=${DEFS}

FRC:

clean:
	for i in ${ALL} csu; do (cd $$i; make ${MFLAGS} clean); done
	rm -f i286lib i286lib_p i286lib_m i286lib_l tmp/*.o;
	-rmdir tmp

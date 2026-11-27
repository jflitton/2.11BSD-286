#
#	@(#)Makefile	1.3 (2.11BSD) 2026/11/26
#
# This is the Makefile for the 'string' functions.  New routines ported from 
# 4.4BSD's libc/string directory go here but existing libc/gen files are 
# being left where they are.
#

DEFS=
CFLAGS=	 -O ${DEFS}
CC=	cc

SRCS=	strcspn.c strpbrk.c strerror.c strsep.c strspn.c strstr.c strtok.c
OBJS=	strcspn.o strpbrk.o strerror.o strsep.o strspn.o strstr.o strtok.o

# 80286: each file is compiled once per memory model.  The small model's
# object stays here, the medium's goes in m/ and the large's in l/.  A
# profiled copy, built with cc -p, goes in profiled/ as on the PDP-11;
# profiling works only in the small model.  Each of the four sets of
# objects goes into its own library.  The PDP-11's "ld -x -r" step,
# which removed local symbols, is dropped: the 286's ld can only link a
# complete program.

.c.o:
	${CC} -p ${CFLAGS} -c $*.c
	mv $*.o profiled/$*.o
	${CC} -mm ${CFLAGS} -c $*.c
	mv $*.o m/$*.o
	${CC} -ml ${CFLAGS} -c $*.c
	mv $*.o l/$*.o
	${CC} ${CFLAGS} -c $*.c

all: stringlib stringlib_p stringlib_m stringlib_l

stringlib stringlib_p stringlib_m stringlib_l: ${OBJS}
	@echo "building profiled stringlib"
	@cd profiled; ar cru ../stringlib_p ${OBJS}
	@echo "building medium model stringlib"
	@cd m; ar cru ../stringlib_m ${OBJS}
	@echo "building large model stringlib"
	@cd l; ar cru ../stringlib_l ${OBJS}
	@echo "building small model stringlib"
	@ar cru stringlib ${OBJS}

clean:
	rm -f ${OBJS} profiled/*.o m/*.o l/*.o tags Makefile.bak stringlib stringlib_p stringlib_m stringlib_l

depend: ${SRCS}
	mkdep ${CFLAGS} ${SRCS}

tags:
	cwd=`pwd`; \
	for i in ${SRCS}; do \
		ctags -a -f ${TAGSFILE} $$cwd/$$i; \
	done

# DO NOT DELETE THIS LINE -- mkdep uses it.
# DO NOT PUT ANYTHING AFTER THIS LINE, IT WILL GO AWAY.

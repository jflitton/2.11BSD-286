#
# Public domain 1997/8/28
#
#	@(#)Makefile	1.2 (2.11BSD) 2026/11/26
#
CFLAGS=	-O ${DEFS}
SRCS= creat.c gethostid.c sethostid.c sigcompat.c \
	setregid.c setreuid.c setrgid.c setruid.c
OBJS= creat.o gethostid.o sethostid.o sigcompat.o \
	setregid.o setreuid.o setrgid.o setruid.o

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

all: compat-43lib compat-43lib_p compat-43lib_m compat-43lib_l

compat-43lib compat-43lib_p compat-43lib_m compat-43lib_l: ${OBJS}
	@echo "building profiled compat-43lib"
	@cd profiled; ar cru ../compat-43lib_p ${OBJS}
	@echo "building medium model compat-43lib"
	@cd m; ar cru ../compat-43lib_m ${OBJS}
	@echo "building large model compat-43lib"
	@cd l; ar cru ../compat-43lib_l ${OBJS}
	@echo "building small model compat-43lib"
	@ar cru compat-43lib ${OBJS}

clean:
	rm -f compat-43lib compat-43lib_p compat-43lib_m compat-43lib_l *.o profiled/*.o m/*.o l/*.o Makefile.bak tags

depend: ${SRCS}
	mkdep ${CFLAGS} ${SRCS}

tags:
	cwd=`pwd`; \
	for i in ${SRCS}; do \
		ctags -a -f ${TAGSFILE} $$cwd/$$i; \
	done

# DO NOT DELETE THIS LINE -- make depend uses it

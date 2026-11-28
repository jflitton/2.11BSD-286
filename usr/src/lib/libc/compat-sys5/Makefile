#	Makefile	1.8 (2.11BSD) 2026/11/27
#
CFLAGS=	-O ${DEFS}
# strchr and strrchr.c are not used.  The assembly versions in pdp/gen are
# used instead.
# 80286: strchr.c and strrchr.c are used.  The PDP-11's assembly index
# and rindex also define strchr and strrchr, but the 286's do not.  The
# 286's memcpy is in assembly, in ../i286/gen.
SRCS=	memccpy.c memchr.c memcmp.c memset.c strchr.c strrchr.c
OBJS=	memccpy.o memchr.o memcmp.o memset.o strchr.o strrchr.o
TAGSFILE=tags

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

compat-sys5lib compat-sys5lib_p compat-sys5lib_m compat-sys5lib_l: ${OBJS}
	@echo "building profiled compat-sys5lib"
	@cd profiled; ar cru ../compat-sys5lib_p ${OBJS}
	@echo "building medium model compat-sys5lib"
	@cd m; ar cru ../compat-sys5lib_m ${OBJS}
	@echo "building large model compat-sys5lib"
	@cd l; ar cru ../compat-sys5lib_l ${OBJS}
	@echo "building small model compat-sys5lib"
	@ar cru compat-sys5lib ${OBJS}

tags:
	cwd=`pwd`; \
	for i in ${SRCS}; do \
		ctags -a -f ${TAGSFILE} $$cwd/$$i; \
	done

clean:
	rm -f compat-sys5lib compat-sys5lib_p compat-sys5lib_m compat-sys5lib_l *.o profiled/*.o m/*.o l/*.o Makefile.bak

depend:
	mkdep ${CFLAGS} ${SRCS}

#
# The 286's general routines, based on the PDP-11's ../../pdp/gen.  Each
# is built for the three models: the small model's object stays here,
# the medium's goes in m and the large's in l.  The assembly gets -DFAR
# for medium and large, because they call far, and -DFARDATA for the
# large, because its pointers are far (../crt/DEFS.inc).  The PDP-11
# has its string routines, bcopy and the like in assembly.  The 286 has
# in assembly only those that a compile spends its time in: index,
# strcmp, strcpy, strlen and strncmp.  It also has memchr and memcpy in
# assembly, which the PDP-11 has in C (../../compat-sys5).  For the rest the 286
# uses the C in ../../gen.  The PDP-11's C files atof, ecvt and
# setjmperr serve the 286 too.
# nsym.c is nlist's code to read this system's objects.  The large
# model's malloc is lmalloc.c, which gets segments from the system;
# ../../gen's malloc.c moves the break instead.  lmalloc.c becomes
# malloc.o in the large model's library, and ../Makefile puts it there
# in place of ../../gen's.  For profiling (small model only) the C is
# compiled with cc -p into profiled, and the assembly there is the
# small model's.
#
SRCS=	alloca.s index.s ldexp.s memchr.s memcpy.s modf.s setjmp.s strcmp.s \
	strcpy.s strlen.s strncmp.s nsym.c lmalloc.c
OBJS=	alloca.o index.o ldexp.o memchr.o memcpy.o modf.o setjmp.o strcmp.o \
	strcpy.o strlen.o strncmp.o nsym.o atof.o ecvt.o setjmperr.o
CFLAGS=	-O ${DEFS}
AS=	as
PDP=	../../pdp/gen

.s.o:
	${AS} -mm -DFAR -I../crt -o m/$*.o $*.s
	${AS} -ml -DFAR -DFARDATA -I../crt -o l/$*.o $*.s
	${AS} -ms -I../crt -o $*.o $*.s
	cp $*.o profiled/$*.o

.c.o:
	${CC} -p ${CFLAGS} -c $*.c
	mv $*.o profiled/$*.o
	${CC} -mm ${CFLAGS} -c $*.c
	mv $*.o m/$*.o
	${CC} -ml ${CFLAGS} -c $*.c
	mv $*.o l/$*.o
	${CC} ${CFLAGS} -c $*.c

genlib genlib_p genlib_m genlib_l: ${OBJS} l/malloc.o
	@echo "building profiled genlib"
	@cd profiled; ar cru ../genlib_p ${OBJS}
	@echo "building medium model genlib"
	@cd m; ar cru ../genlib_m ${OBJS}
	@echo "building large model genlib"
	@cd l; ar cru ../genlib_l ${OBJS} malloc.o
	@echo "building small model genlib"
	@ar cru genlib ${OBJS}

atof.o: ${PDP}/atof.c
	${CC} -p ${CFLAGS} -c ${PDP}/atof.c
	mv atof.o profiled/atof.o
	${CC} -mm ${CFLAGS} -c ${PDP}/atof.c
	mv atof.o m/atof.o
	${CC} -ml ${CFLAGS} -c ${PDP}/atof.c
	mv atof.o l/atof.o
	${CC} ${CFLAGS} -c ${PDP}/atof.c

ecvt.o: ${PDP}/ecvt.c
	${CC} -p ${CFLAGS} -c ${PDP}/ecvt.c
	mv ecvt.o profiled/ecvt.o
	${CC} -mm ${CFLAGS} -c ${PDP}/ecvt.c
	mv ecvt.o m/ecvt.o
	${CC} -ml ${CFLAGS} -c ${PDP}/ecvt.c
	mv ecvt.o l/ecvt.o
	${CC} ${CFLAGS} -c ${PDP}/ecvt.c

setjmperr.o: ${PDP}/setjmperr.c
	${CC} -p ${CFLAGS} -c ${PDP}/setjmperr.c
	mv setjmperr.o profiled/setjmperr.o
	${CC} -mm ${CFLAGS} -c ${PDP}/setjmperr.c
	mv setjmperr.o m/setjmperr.o
	${CC} -ml ${CFLAGS} -c ${PDP}/setjmperr.c
	mv setjmperr.o l/setjmperr.o
	${CC} ${CFLAGS} -c ${PDP}/setjmperr.c

l/malloc.o: lmalloc.c
	${CC} -ml ${CFLAGS} -c lmalloc.c
	mv lmalloc.o l/malloc.o

clean:
	rm -f *.o profiled/*.o m/*.o l/*.o genlib genlib_p genlib_m genlib_l

alloca.o: alloca.s ../crt/DEFS.inc
index.o: index.s ../crt/DEFS.inc
ldexp.o: ldexp.s ../crt/DEFS.inc
memchr.o: memchr.s ../crt/DEFS.inc
memcpy.o: memcpy.s ../crt/DEFS.inc
modf.o: modf.s ../crt/DEFS.inc
setjmp.o: setjmp.s ../crt/DEFS.inc
strcmp.o: strcmp.s ../crt/DEFS.inc
strcpy.o: strcpy.s ../crt/DEFS.inc
strlen.o: strlen.s ../crt/DEFS.inc
strncmp.o: strncmp.s ../crt/DEFS.inc

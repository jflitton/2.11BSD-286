#
# The routines that compiled code calls for long arithmetic, and the
# conventions of the C library's assembly (DEFS.inc), for the 286.
# Based on the PDP-11's ../../pdp/crt.  Each routine is built for the
# three models: the small model's object stays here, the medium's goes
# in m and the large's in l.  Medium and large are assembled with -DFAR,
# because they call far.  The large model also gets -DFARDATA, because
# its pointers are far.  The large model has pia too: arithmetic on
# __huge pointers.  The profiling library (small model only) gets the
# small model's objects, copied to profiled.  Compiled code calls these
# routines with the operands in registers, and they do not count calls.
#
SRCS=	chp.s i4d.s i4m.s pia.s
OBJS=	chp.o i4d.o i4m.o
AS=	as

.s.o:
	${AS} -mm -DFAR -o m/$*.o $*.s
	${AS} -ml -DFAR -DFARDATA -o l/$*.o $*.s
	${AS} -ms -o $*.o $*.s
	cp $*.o profiled/$*.o

crtlib crtlib_p crtlib_m crtlib_l: ${OBJS} l/pia.o
	@echo "building profiled crtlib"
	@cd profiled; ar cru ../crtlib_p ${OBJS}
	@echo "building medium model crtlib"
	@cd m; ar cru ../crtlib_m ${OBJS}
	@echo "building large model crtlib"
	@cd l; ar cru ../crtlib_l ${OBJS} pia.o
	@echo "building small model crtlib"
	@ar cru crtlib ${OBJS}

l/pia.o: pia.s DEFS.inc
	${AS} -ml -DFAR -DFARDATA -o l/pia.o pia.s

clean:
	rm -f *.o profiled/*.o m/*.o l/*.o crtlib crtlib_p crtlib_m crtlib_l

chp.o: chp.s DEFS.inc
i4d.o: i4d.s DEFS.inc
i4m.o: i4m.s DEFS.inc

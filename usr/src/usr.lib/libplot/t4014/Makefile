#	Makefile	4.6	1/2/94
#
CFLAGS=	-O
OBJS=	arc.o box.o circle.o close.o dot.o erase.o label.o \
	line.o linemod.o move.o open.o point.o space.o subr.o

# 80286: each file is compiled once per memory model.  The small model's
# object stays here, the medium's goes in m/ and the large's in l/.
# Each model gets its own library (see ../Makefile).
.c.o:
	${CC} -mm ${CFLAGS} -c $*.c
	mv $*.o m/$*.o
	${CC} -ml ${CFLAGS} -c $*.c
	mv $*.o l/$*.o
	${CC} ${CFLAGS} -c $*.c

../lib4014:	${OBJS}
	ar ru ../lib4014 `lorder ${OBJS} | tsort`
	cd m; ar ru ../../lib4014_m `lorder ${OBJS} | tsort`
	cd l; ar ru ../../lib4014_l `lorder ${OBJS} | tsort`

clean:
	rm -f ${OBJS} m/*.o l/*.o errs a.out core

install:

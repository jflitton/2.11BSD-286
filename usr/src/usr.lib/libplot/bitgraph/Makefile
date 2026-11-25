# Copyright (c) 1980 Regents of the University of California.
# All rights reserved.  The Berkeley software License Agreement
# specifies the terms and conditions for redistribution.
#
#	@(#)Makefile	5.3 (2.11BSD) 2025/11/27
#
#
CFLAGS=	-O
OBJS=	box.o circle.o arc.o cont.o dot.o erase.o line.o linemod.o point.o \
	label.o move.o open.o close.o space.o

# 80286: each file is compiled once per memory model.  The small model's
# object stays here, the medium's goes in m/ and the large's in l/.
# Each model gets its own library (see ../Makefile).
.c.o:
	${CC} -mm ${CFLAGS} -c $*.c
	mv $*.o m/$*.o
	${CC} -ml ${CFLAGS} -c $*.c
	mv $*.o l/$*.o
	${CC} ${CFLAGS} -c $*.c

../libplotbg:	${OBJS}
	ar ru ../libplotbg ${OBJS}
	cd m; ar ru ../../libplotbg_m ${OBJS}
	cd l; ar ru ../../libplotbg_l ${OBJS}

${OBJS}:	bg.h

clean:
	rm -f ${OBJS} m/*.o l/*.o errs a.out core

install:

#
# Copyright (c) 1983 Regents of the University of California.
# All rights reserved.  The Berkeley software License Agreement
# specifies the terms and conditions for redistribution.
#
#	@(#)Makefile	6.6 (2.11BSD) 2026/11/26
#

OBJS=	gethnamadr.o sethostent.o

SRCS=	gethnamadr.c sethostent.c

CFLAGS= -O ${DEFS}
TAGSFILE= tags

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

hostlib hostlib_p hostlib_m hostlib_l: ${OBJS}
	@echo "building profiled hostlib"
	@cd profiled; ar cru ../hostlib_p ${OBJS}
	@echo "building medium model hostlib"
	@cd m; ar cru ../hostlib_m ${OBJS}
	@echo "building large model hostlib"
	@cd l; ar cru ../hostlib_l ${OBJS}
	@echo "building small model hostlib"
	@ar cru hostlib ${OBJS}

tags:
	cwd=`pwd`; \
	for i in ${SRCS}; do \
		ctags -a -f ${TAGSFILE} $$cwd/$$i; \
	done

clean:
	rm -f *.o errs a.out core hostlib hostlib_p hostlib_m hostlib_l profiled/*.o m/*.o l/*.o tags

depend:
	mkdep ${CFLAGS} ${SRCS}

# DO NOT DELETE THIS LINE -- mkdep uses it.
# DO NOT PUT ANYTHING AFTER THIS LINE, IT WILL GO AWAY.

gethnamadr.o: gethnamadr.c /usr/include/sys/param.h
gethnamadr.o: /usr/include/sys/localopts.h /usr/include/machine/machparam.h
gethnamadr.o: /usr/include/sys/types.h /usr/include/signal.h
gethnamadr.o: /usr/include/sys/types.h /usr/include/sys/socket.h
gethnamadr.o: /usr/include/netinet/in.h /usr/include/ctype.h
gethnamadr.o: /usr/include/netdb.h /usr/include/stdio.h /usr/include/errno.h
gethnamadr.o: /usr/include/arpa/inet.h /usr/include/arpa/nameser.h
gethnamadr.o: /usr/include/resolv.h
sethostent.o: sethostent.c /usr/include/sys/types.h /usr/include/arpa/nameser.h
sethostent.o: /usr/include/netinet/in.h /usr/include/resolv.h

# IF YOU PUT ANYTHING HERE IT WILL GO AWAY

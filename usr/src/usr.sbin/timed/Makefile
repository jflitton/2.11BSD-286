#
# Copyright (c) 1983 Regents of the University of California.
# All rights reserved.  The Berkeley software License Agreement
# specifies the terms and conditions for redistribution.
#
#	@(#)Makefile	2.2	(2.11BSD) 2025/11/25
#
# optional flags are: MEASURE TESTING DEBUG

CFLAGS= -O -DMEASURE
LDFLAGS= -i
MACHINE= i286
LIBS=
PROGRS=	timed timedc

SRCDS=	acksend.c candidate.c correct.c \
	master.c networkdelta.c readmsg.c slave.c timed.c

OBJDS=	acksend.o candidate.o correct.o \
	master.o networkdelta.o readmsg.o slave.o timed.o

SRCCS=	cmds.c cmdtab.c timedc.c

OBJCS=	cmds.o cmdtab.o timedc.o

COMMS=	byteorder.c measure.c ${MACHINE}/cksum.c

COMMO=	byteorder.o measure.o cksum.o

all:	${PROGRS}

# 80286: cksum.o is compiled straight from the C.  On the PDP-11 the
# compiler's assembly output was fixed by hand (pdp/cksum-fix).
cksum.o:
	cc ${CFLAGS} -c ${MACHINE}/$*.c
#cksum.o:
#	cc ${CFLAGS} -S ${MACHINE}/cksum.c
#	ed - < ${MACHINE}/cksum-fix > /dev/null cksum.s
#	as - -o $@ cksum.s
#	rm -f cksum.s

timed: 	${OBJDS} ${COMMO}
	cc ${LDFLAGS} ${CFLAGS} ${OBJDS} ${COMMO} ${LIBS} -o timed 

timedc: ${OBJCS} ${COMMO}
	cc ${LDFLAGS} ${CFLAGS} ${OBJCS} ${COMMO} ${LIBS} -o timedc

install: ${PROGRS}
	install -c -s -m 755 timed /usr/sbin
	install -c -s -o root -m 4555 timedc /usr/sbin

clean:
	rm -f a.out core *.o Makefile.bak errs ${PROGRS}

lint:
	lint ${SRCDS} ${COMMS}
	lint ${SRCCS} ${COMMS}

depend: ${SRCCS} ${SRCDS} ${COMMS}
	mkdep ${CFLAGS} ${SRCCS} ${SRCDS} ${COMMS}

# DO NOT DELETE THIS LINE -- mkdep uses it.
# DO NOT PUT ANYTHING AFTER THIS LINE, IT WILL GO AWAY.

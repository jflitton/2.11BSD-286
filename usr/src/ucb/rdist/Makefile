#
# Copyright (c) 1983 Regents of the University of California.
# All rights reserved.  The Berkeley software License Agreement
# specifies the terms and conditions for redistribution.
#
#	@(#)Makefile	5.1.5 (2.11BSD) 2025/11/25
#
# 80286: a program's stack size is fixed when it is linked: 8K unless ld
# is given -stack.  rdist's deepest calls are about 6.5K, and each level
# of braces nested in a name it expands takes 2K more.
LDFLAGS= -i -stack 12288
XSTR=	xstr
YACC=	yacc
SRCS =	docmd.c expand.c gram.y lookup.c main.c server.c
OBJS =	docmd.o expand.o gram.o lookup.o main.o server.o
LINT =	lint -ha
CFLAGS= -O

.c.o:
	${CC} -E ${CFLAGS} $*.c | ${XSTR} -c -
	${CC} ${CFLAGS} -c x.c
	mv -f x.o $*.o
	rm -f x.c

# 80286: the PDP-11's libstubs is not linked.  Its ctime and the related
# functions asked the ctimed program for their results.  The C
# library's own versions are linked in instead.
rdist:	${OBJS} strings.o
	${CC} ${LDFLAGS} -o rdist ${OBJS} strings.o

${OBJS}:  defs.h

strings.o: strings
	${XSTR}
	${CC} -c xs.c
	mv -f xs.o strings.o
	rm -f xs.c

gram.c: gram.y
	${YACC} gram.y
	mv y.tab.c gram.c

clean:
	rm -f ${OBJS} gram.c errs rdist strings strings.o x.c xs.c y.tab.c

install: rdist
	install -c -s -m 4751 rdist /usr/ucb/rdist

lint:	docmd.c expand.c gram.c lookup.c main.c server.c
	${LINT} docmd.c expand.c gram.c lookup.c main.c server.c

print:	${SRCS}
	lpr -p ${SRCS} defs.h

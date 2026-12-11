#
# Public Domain.  flformat's Makefile, adapted for moused.
#
#	@(#)Makefile	1.0 (2.11BSD) 2026/12/10
#
CFLAGS=	 -O
LDFLAGS= -i
SRCS=	moused.c
OBJS=	moused.o
MAN=	moused.0
MANSRC=	moused.8

all: moused moused.0

moused: ${OBJS}
	${CC} ${LDFLAGS} -o $@ ${OBJS}

moused.0: ${MANSRC}
	/usr/man/manroff ${MANSRC} > ${MAN}

clean:
	rm -f ${OBJS} ${MAN} moused tags

depend: ${SRCS}
	mkdep ${CFLAGS} ${SRCS}

install: moused
	install -c -o root -g staff -m 444 ${MAN} /usr/man/cat8
	install -c -s -o root -g staff -m 755 moused /usr/sbin/moused

lint: ${SRCS}
	lint -hax ${SRCS}

tags: ${SRCS}
	ctags ${SRCS}
# DO NOT DELETE THIS LINE -- mkdep uses it.
# DO NOT PUT ANYTHING AFTER THIS LINE, IT WILL GO AWAY.

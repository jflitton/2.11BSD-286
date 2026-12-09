#
#	@(#)Makefile	1.0 (2.11BSD) 2026/12/9
#
CFLAGS=	 -O
LDFLAGS= -i
SRCS=	swapon.c
OBJS=	swapon.o
MAN=	swapon.0
MANSRC=	swapon.8

all: swapon swapon.0

swapon: ${OBJS}
	${CC} ${CFLAGS} ${LDFLAGS} -o $@ ${OBJS}

swapon.0: ${MANSRC}
	/usr/man/manroff ${MANSRC} > ${MAN}

clean:
	rm -f ${OBJS} ${MAN} swapon tags 

depend: ${SRCS}
	mkdep ${CFLAGS} ${SRCS}

install: swapon swapon.0
	install -c -o root -g staff -m 444 ${MAN} /usr/man/cat8
	install -c -s -o root -g staff -m 755 swapon /sbin/swapon

lint: ${SRCS}
	lint -hax ${SRCS}

tags: ${SRCS}
	ctags ${SRCS}
# DO NOT DELETE THIS LINE -- mkdep uses it.
# DO NOT PUT ANYTHING AFTER THIS LINE, IT WILL GO AWAY.

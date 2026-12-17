#
# Public Domain.  ifconfig's Makefile, adapted for dhclient.
#
#	@(#)Makefile	1.0 (2.11BSD) 2026/12/16
#
CFLAGS=	 -O
LDFLAGS= -i
SRCS=	dhclient.c
OBJS=	dhclient.o
MAN=	dhclient.0
MANSRC=	dhclient.8

all: dhclient dhclient.0

dhclient: ${OBJS}
	${CC} ${CFLAGS} ${LDFLAGS} -o $@ ${OBJS}

dhclient.0: ${MANSRC}
	/usr/man/manroff ${MANSRC} > ${MAN}

clean:
	rm -f ${OBJS} ${MAN} dhclient tags

depend: ${SRCS}
	mkdep ${CFLAGS} ${SRCS}

install: dhclient
	install -c -o root -g staff -m 444 ${MAN} /usr/man/cat8
	install -c -s -o root -g staff -m 755 dhclient /sbin/dhclient

lint: ${SRCS}
	lint -hax ${SRCS}

tags: ${SRCS}
	ctags ${SRCS}
# DO NOT DELETE THIS LINE -- mkdep uses it.
# DO NOT PUT ANYTHING AFTER THIS LINE, IT WILL GO AWAY.

#
# tinyirc 1.1.1, Nathan Laredo's IRC client, with this port's changes,
# marked 80286 (README.286).  It is a small-model program.  tinyirc.1 is
# this port's own.  DEFAULTSERVER and DEFAULTPORT are what tinyirc
# connects to when neither its arguments nor IRCSERVER names a server.
#
BINDIR=	/usr/local
CFLAGS=	-O -DDO_CTCP -DDEFAULTSERVER=\"irc.libera.chat\" -DDEFAULTPORT=6667
LDFLAGS= -i
SRCS=	tinyirc.c
OBJS=	tinyirc.o
MAN=	tinyirc.0
LIBS=	-ltermcap

all:	tinyirc ${MAN}

tinyirc: ${OBJS}
	${CC} ${LDFLAGS} -o $@ ${OBJS} ${LIBS}

install: tinyirc ${MAN}
	install -c -s -m 755 tinyirc ${BINDIR}
	install -c -m 444 -o root -g staff ${MAN} /usr/local/man/cat1

${MAN}: tinyirc.1
	/usr/man/manroff tinyirc.1 > ${MAN}

clean:
	rm -f a.out core *.o ${MAN} tinyirc

depend:
	mkdep ${CFLAGS} ${SRCS}

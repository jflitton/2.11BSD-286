#
# uWeb 1.1, Alan Cox's web server, with this port's changes, marked
# 80286 (README.286).  It is a small-model program.  uweb.8 and uweb.sh,
# which starts uweb with the system, are this port's own.  The page that
# comes with uweb is installed only where there is none, so that `make
# install' does not replace yours.
#
BINDIR=	/usr/local
DOCDIR=	/var/www/docs
RCDIR=	/usr/local/etc/rc.d
CFLAGS=	-O
LDFLAGS= -i
SRCS=	uweb.c
OBJS=	uweb.o
MAN=	uweb.0

all:	uweb ${MAN}

uweb:	${OBJS}
	${CC} ${LDFLAGS} -o $@ ${OBJS}

install: uweb ${MAN}
	install -c -s -m 755 uweb ${BINDIR}
	-mkdir -p ${RCDIR} ${DOCDIR}
	-chmod 755 /usr/local/etc ${RCDIR} /var/www ${DOCDIR}
	install -c -m 644 uweb.sh ${RCDIR}
	-if [ ! -f ${DOCDIR}/index.html ]; then \
		install -c -m 644 html/index.html ${DOCDIR}; \
	fi
	install -c -m 444 -o root -g staff ${MAN} /usr/local/man/cat8

${MAN}: uweb.8
	/usr/man/manroff uweb.8 > ${MAN}

clean:
	rm -f a.out core *.o ${MAN} uweb

depend:
	mkdep ${CFLAGS} ${SRCS}

#
# bench, this port's benchmark (docs/performance.md).
#
BINDIR=	/usr/local
CFLAGS=	-O
LDFLAGS= -i
PROGRAM= bench
SRCS=	bench.c
OBJS=	bench.o
MAN=	bench.0

all:	${PROGRAM} ${MAN}

${PROGRAM}: ${OBJS}
	${CC} ${LDFLAGS} ${CFLAGS} -o $@ ${OBJS}

install: ${PROGRAM} ${MAN}
	install -c -s -m 755 ${PROGRAM} ${BINDIR}
	install -c -m 444 -o root -g staff ${MAN} /usr/local/man/cat1

${MAN}: bench.1
	/usr/man/manroff bench.1 > ${MAN}

clean:
	rm -f a.out core *.o ${MAN} ${PROGRAM}

depend:
	mkdep ${CFLAGS} ${SRCS}

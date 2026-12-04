#
# gunzip, this port's own (gunzip.1), with the part of zlib 1.4 that it
# uses: inflateBack and what that needs, unchanged, with zlib's LICENSE.
# zlib is built with Z_SOLO, its switch for a system without the
# standard C library's headers.  This one has no stddef.h, and its cpp
# cannot read the 64-bit constants in zutil.h.  gunzip gives zlib its
# malloc and free.
#
BINDIR=	/usr/local
CFLAGS=	-O -DZ_SOLO
LDFLAGS= -i
PROGRAM= gunzip
SRCS=	gunzip.c infback.c inffast.c inftrees.c zutil.c
OBJS=	gunzip.o infback.o inffast.o inftrees.o zutil.o
MAN=	gunzip.0

all:	${PROGRAM} ${MAN}

${PROGRAM}: ${OBJS}
	${CC} ${LDFLAGS} ${CFLAGS} -o $@ ${OBJS}

${OBJS}: zlib.h zconf.h
infback.o inffast.o inftrees.o zutil.o: zutil.h inftrees.h
infback.o inffast.o: inflate.h inffast.h
infback.o: inffixed.h

install: ${PROGRAM} ${MAN}
	install -c -s -m 755 ${PROGRAM} ${BINDIR}
	rm -f ${BINDIR}/gzcat
	ln ${BINDIR}/gunzip ${BINDIR}/gzcat
	install -c -m 444 -o root -g staff ${MAN} /usr/local/man/cat1
	rm -f /usr/local/man/cat1/gzcat.0
	ln /usr/local/man/cat1/gunzip.0 /usr/local/man/cat1/gzcat.0

${MAN}: gunzip.1
	/usr/man/manroff gunzip.1 > ${MAN}

clean:
	rm -f a.out core *.o ${MAN} ${PROGRAM}

depend:
	mkdep ${CFLAGS} ${SRCS}

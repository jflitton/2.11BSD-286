#
# pkg, the port's package manager: it installs software from package
# files, or from servers whose signed lists say what they have.  It
# began as pkg 0.6 for A/UX, in aux-3-forge.  Packages are unpacked by
# the system's gunzip, in a process of its own, whose window would not
# fit beside pkg's data.  pkg keeps its records in /var/db/pkg.
#
BINDIR=	/usr/local
MAN=	pkg.0
CFLAGS=	-O
LDFLAGS= -i
SRCS=	main.c db.c install.c repo.c http.c tar.c sha.c blake2s.c ed25519.c util.c
OBJS=	main.o db.o install.o repo.o http.o tar.o sha.o blake2s.o b2s.o ed25519.o fe.o \
	util.o

all:	pkg ${MAN}

pkg:	${OBJS}
	${CC} ${LDFLAGS} ${CFLAGS} -o $@ ${OBJS}

${OBJS}: pkg.h sys.h sha.h blake2s.h
repo.o: defaults.h ed25519.h http.h
http.o: http.h
install.o tar.o: tar.h
ed25519.o: ed25519.h

# BLAKE2s's compression function, and Ed25519's field multiplication, in
# assembly
b2s.o: b2s.s
	${CC} -c b2s.s

fe.o: fe.s
	${CC} -c fe.s

install: pkg ${MAN}
	install -c -s -m 755 pkg ${BINDIR}
	install -c -m 444 -o root -g staff ${MAN} /usr/local/man/cat8

${MAN}: pkg.8
	/usr/man/manroff pkg.8 > ${MAN}

clean:
	rm -f a.out core *.o ${MAN} pkg

depend:
	mkdep ${CFLAGS} ${SRCS}

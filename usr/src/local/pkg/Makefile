#
# pkg, the port's package manager: it installs software from package
# files, or from servers whose signed lists say what they have.  It
# began as pkg 0.6 for A/UX, in aux-3-forge.  Packages are unpacked by
# the system's gunzip, in a process of its own, whose window would not
# fit beside pkg's data.  pkg keeps its records in /var/db/pkg.
#
BINDIR=	/usr/local
CFLAGS=	-O
LDFLAGS= -i
SRCS=	main.c db.c install.c repo.c http.c tar.c sha.c ed25519.c util.c
OBJS=	main.o db.o install.o repo.o http.o tar.o sha.o sha256.o ed25519.o fe.o util.o

all:	pkg

pkg:	${OBJS}
	${CC} ${LDFLAGS} ${CFLAGS} -o $@ ${OBJS}

${OBJS}: pkg.h sys.h sha.h
repo.o: defaults.h ed25519.h http.h
http.o: http.h
install.o tar.o: tar.h
ed25519.o: ed25519.h

# SHA-256's block function, and Ed25519's field multiplication, in assembly
sha256.o: sha256.s
	${CC} -c sha256.s

fe.o: fe.s
	${CC} -c fe.s

install: pkg
	install -c -s -m 755 pkg ${BINDIR}

clean:
	rm -f a.out core *.o pkg

depend:
	mkdep ${CFLAGS} ${SRCS}

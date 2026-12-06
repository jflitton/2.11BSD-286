#
# gzip and gunzip, this port's own (gzip.1), with the parts of zlib 1.4
# that they use, unchanged, and zlib's LICENSE.  gunzip expands with
# inflateBack, whose window and tables fit in the small model's data.
# gzip compresses with deflate, whose window and three tables are 64K
# each, so it is built for the large model, and gets them in segments
# of their own.  Each has its own zutil.o, for its own model.
#
# zlib is built with Z_SOLO, its switch for a system without the
# standard C library's headers.  This one has no stddef.h, and its cpp
# cannot read the 64-bit constants in zutil.h.  gzip and gunzip give
# zlib its memory.  gzip's zlib has MAXSEG_64K, for 64K segments, and
# NO_GZIP, because gzip writes the header and trailer itself.  -w
# quiets the system's compiler on trees.h, whose tables are unions.
# With ASMV, deflate's search for matches is match.s, in assembly.
# HAVE_MEMCPY has zlib copy with the C library's memcpy, which moves a
# word at a time, where its own copies a byte.  gunzip's inflate_fast is
# fastinf.c, with its loop in assembly (fastloop.s), and zlib's
# inffast.c is built as inflate_fast_c, for what the loop does not
# take.  crcblock.s is gunzip's CRC-32.
#
BINDIR=	/usr/local
CFLAGS=	-O -DZ_SOLO
LCFLAGS= -O -ml -DZ_SOLO -DMAXSEG_64K -DNO_GZIP -DASMV -DHAVE_MEMCPY
LDFLAGS= -i
SRCS=	gunzip.c infback.c inffast.c inftrees.c zutil.c fastinf.c \
	fastloop.s crcblock.s \
	gzip.c deflate.c trees.c adler32.c match.s
OBJS=	gunzip.o infback.o inffast.o inftrees.o zutil.o fastinf.o \
	fastloop.o crcblock.o
GZOBJS=	gzip.o deflate.o trees.o adler32.o gzutil.o match.o
MAN=	gzip.0

all:	gzip gunzip ${MAN}

gzip:	${GZOBJS}
	${CC} ${LDFLAGS} -ml -o $@ ${GZOBJS}

gunzip: ${OBJS}
	${CC} ${LDFLAGS} ${CFLAGS} -o $@ ${OBJS}

gzip.o: gzip.c
	${CC} ${LCFLAGS} -c gzip.c
deflate.o: deflate.c
	${CC} ${LCFLAGS} -c deflate.c
trees.o: trees.c
	${CC} ${LCFLAGS} -w -c trees.c
adler32.o: adler32.c
	${CC} ${LCFLAGS} -c adler32.c
gzutil.o: zutil.c
	${CC} ${LCFLAGS} -c -o gzutil.o zutil.c
match.o: match.s
	${CC} -ml -c match.s
inffast.o: inffast.c
	${CC} ${CFLAGS} -Dinflate_fast=inflate_fast_c -c inffast.c
fastloop.o: fastloop.s
	${CC} -c fastloop.s
crcblock.o: crcblock.s
	${CC} -c crcblock.s

${OBJS} ${GZOBJS}: zlib.h zconf.h
infback.o inffast.o inftrees.o zutil.o gzutil.o fastinf.o: zutil.h
deflate.o trees.o adler32.o: zutil.h
infback.o inffast.o inftrees.o: inftrees.h
infback.o inffast.o fastinf.o: inflate.h inffast.h
fastinf.o: inftrees.h
infback.o: inffixed.h
deflate.o trees.o: deflate.h
trees.o: trees.h

install: gzip gunzip ${MAN}
	install -c -s -m 755 gzip ${BINDIR}
	install -c -s -m 755 gunzip ${BINDIR}
	rm -f ${BINDIR}/gzcat
	ln ${BINDIR}/gunzip ${BINDIR}/gzcat
	install -c -m 444 -o root -g staff ${MAN} /usr/local/man/cat1
	rm -f /usr/local/man/cat1/gunzip.0 /usr/local/man/cat1/gzcat.0
	ln /usr/local/man/cat1/gzip.0 /usr/local/man/cat1/gunzip.0
	ln /usr/local/man/cat1/gzip.0 /usr/local/man/cat1/gzcat.0

${MAN}: gzip.1
	/usr/man/manroff gzip.1 > ${MAN}

clean:
	rm -f a.out core *.o ${MAN} gzip gunzip

depend:
	mkdep ${CFLAGS} ${SRCS}

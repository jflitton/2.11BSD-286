#
# Public Domain.  1996/3/20 - Steven Schultz
#
#	@(#)Makefile	1.1 (2.11BSD) 2025/11/27
#
# 80286: the library is built once for each of the three memory models
# and installed where cc looks for that model: /usr/lib, /usr/lib/m and
# /usr/lib/l.  On the PDP-11 the library is the one object that
# "ld -r -X" makes.  The 286's ld can only link a complete program, so
# here the library is an ar archive with a ranlib table, which the
# 286's ld searches.
#
CFLAGS=-O
TAGSFILE=tags

all: liberrlst.a liberrlst_m.a liberrlst_l.a

liberrlst.a: errlst.c
	${CC} -c ${CFLAGS} errlst.c
	ar cr liberrlst.a errlst.o
	ranlib liberrlst.a
	rm -f errlst.o

liberrlst_m.a: errlst.c
	${CC} -mm -c ${CFLAGS} errlst.c
	ar cr liberrlst_m.a errlst.o
	ranlib liberrlst_m.a
	rm -f errlst.o

liberrlst_l.a: errlst.c
	${CC} -ml -c ${CFLAGS} errlst.c
	ar cr liberrlst_l.a errlst.o
	ranlib liberrlst_l.a
	rm -f errlst.o

install: all
	install -c -m 644 liberrlst.a /usr/lib
	install -c -m 644 liberrlst_m.a /usr/lib/m/liberrlst.a
	install -c -m 644 liberrlst_l.a /usr/lib/l/liberrlst.a

tags:
	ctags -a -f ${TAGSFILE} `pwd`/errlst.c

clean:
	rm -f *.o liberrlst.a liberrlst_m.a liberrlst_l.a

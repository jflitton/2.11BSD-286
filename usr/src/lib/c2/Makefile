#       Makefile        2.0 (2.11BSD) 2025/11/25

LDFLAGS=-i
CFLAGS=	-O

LIB=	/lib

# 80286: the 80286 c2 is in i286.  c20.c and c21.c here are the PDP-11
# version.  The 80286 c2 is built in two memory models: c2 in the small
# model and c2l in the large.  c2 holds a whole function in its 64K of
# data.  When a function does not fit, cc gives the file to c2l, which
# has more memory (bin/cc.c).  The large model's objects are built in l,
# as a library's are.
OBJS=	c20.o c21.o

all: c2 c2l

c2 c2l: ${OBJS}
	cc ${CFLAGS} ${LDFLAGS} -o c2 ${OBJS}
	cd l; cc -ml ${LDFLAGS} -o ../c2l ${OBJS}

c20.o: i286/c20.c i286/c2.h
	cc ${CFLAGS} -ml -c i286/c20.c
	mv c20.o l/c20.o
	cc ${CFLAGS} -c i286/c20.c

c21.o: i286/c21.c i286/c2.h
	cc ${CFLAGS} -ml -c i286/c21.c
	mv c21.o l/c21.o
	cc ${CFLAGS} -c i286/c21.c

install: c2 c2l
	-mv ${LIB}/c2 ${LIB}/oc2
	install -s c2 ${LIB}
	-mv ${LIB}/c2l ${LIB}/oc2l
	install -s c2l ${LIB}

restore:
	mv ${LIB}/oc2 ${LIB}/c2
	mv ${LIB}/oc2l ${LIB}/c2l

clean:
	rm -f *.o l/*.o c2 c2l

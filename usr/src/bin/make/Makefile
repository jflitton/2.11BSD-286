#       @(#)Makefile    4.6 (2.11BSD) 2025/11/26

OBJECTS=ident.o main.o doname.o misc.o files.o dosys.o gram.o 
LIBES= 
LINT=	lint -ps
XSTR=   /usr/ucb/xstr
# 80286: make uses the large model, so its data can grow past one
# 64K segment.  make needs a big stack because it keeps the lines it
# reads and the commands it runs on the stack (see defs).
MODEL=	-ml
CFLAGS=	-O ${MODEL} -I. -I../ar
LDFLAGS= -i ${MODEL} -stack 30000

# Special massaging of C files for sharing of strings
.c.o:
	${CC} -E ${CFLAGS} $*.c | ${XSTR} -c -
	${CC} -c ${CFLAGS} x.c 
	mv -f x.o $*.o
	rm -f x.c

all:	make

make:	${OBJECTS} strings.o
	${CC} -o make ${LDFLAGS} ${OBJECTS} strings.o ${LIBES}

${OBJECTS}:  defs

clean:
	-rm -f *.o gram.c make a.out errs x.c xs.c strings

install: make
	install -c -s -m 755 -o root make /bin/make

lint :  dosys.c doname.c files.c main.c misc.c ident.c gram.c
	${LINT} dosys.c doname.c files.c main.c misc.c ident.c gram.c
	rm -f gram.c

gram.c: gram.y
	yacc gram.y
	fgrep -v "static char yaccpar_sccsid" y.tab.c >gram.c
	rm -f y.tab.c

strings.o: strings
	${XSTR}
	${CC} ${MODEL} -c xs.c
	mv -f xs.o strings.o
	rm -f xs.c

#       @(#)Makefile    2.3 (2.11BSD) 2025/11/26

# The linker built here is the 80286 one, from i286.  ld.c in this
# directory is the PDP-11 linker, which keeps its tables in a file
# (libvmf).
SRCS=	i286/ld.c
OBJS=	ld.o
MAN=	ld.0
MANSRC=	i286/ld.1
CFLAGS=	-O

all:	ld ld.0

ld: ${OBJS}
	cc -i -o ld ${OBJS}

ld.o: i286/ld.c
	${CC} ${CFLAGS} -c i286/ld.c

install: all
	install -c -s -o root -g staff -m 755 ld /bin/ld
	install -c -o root -g staff -m 444 ${MAN} /usr/man/cat1

lint:
	lint -havx ${SRCS}

clean:
	rm -f ${OBJS} ${MAN} ld

${MAN}: ${MANSRC}
	/usr/man/manroff ${MANSRC} > ${MAN}

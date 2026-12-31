#
#	@(#)Makefile	1.0 (2.11BSD) 2026/12/30
#
CFLAGS=	 -O
LDFLAGS= -i
SRCS=	fdisk.c
OBJS=	fdisk.o
MAN=	fdisk.0
MANSRC=	fdisk.8

all: fdisk fdisk.0

fdisk: ${OBJS}
	${CC} ${CFLAGS} ${LDFLAGS} -o $@ ${OBJS}

fdisk.0: ${MANSRC}
	/usr/man/manroff ${MANSRC} > ${MAN}

clean:
	rm -f ${OBJS} ${MAN} fdisk tags 

depend: ${SRCS}
	mkdep ${CFLAGS} ${SRCS}

install: fdisk fdisk.0
	install -c -o root -g staff -m 444 ${MAN} /usr/man/cat8
	install -c -s -o root -g staff -m 755 fdisk /sbin/fdisk

lint: ${SRCS}
	lint -hax ${SRCS}

tags: ${SRCS}
	ctags ${SRCS}
# DO NOT DELETE THIS LINE -- mkdep uses it.
# DO NOT PUT ANYTHING AFTER THIS LINE, IT WILL GO AWAY.

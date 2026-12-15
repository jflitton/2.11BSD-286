#
# adduser, this port's own program (adduser.c).  It does what
# upstream's adduser(8) says to do by hand.  Also installed here are
# the files it gives a new user, which it copies from /usr/skel:
# .cshrc, .exrc, .login and .profile (dot.*).
#
BINDIR=	/usr/local
CFLAGS=	-O
LDFLAGS= -i
PROGRAM= adduser
SRCS=	adduser.c
OBJS=	adduser.o

all:	${PROGRAM}

${PROGRAM}: ${OBJS}
	${CC} ${LDFLAGS} ${CFLAGS} -o $@ ${OBJS}

install: ${PROGRAM}
	install -c -s -m 755 ${PROGRAM} ${BINDIR}
	-mkdir -p /usr/skel
	install -c -m 644 dot.cshrc /usr/skel/.cshrc
	install -c -m 644 dot.exrc /usr/skel/.exrc
	install -c -m 644 dot.login /usr/skel/.login
	install -c -m 644 dot.profile /usr/skel/.profile

clean:
	rm -f a.out core *.o ${PROGRAM}

depend:
	mkdep ${CFLAGS} ${SRCS}

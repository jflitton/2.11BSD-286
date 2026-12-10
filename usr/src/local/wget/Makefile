#
# wget 1.6, GNU's, with this port's config.h, for what configure would
# find here, and two changes for 16-bit sizes, marked 80286.  wget is a
# large-model program: in the small or medium model its messages leave
# it 16K of data.  Its FTP calls go 10K deep, so it has a 16K stack.
# It is installed as /usr/local/lib/wget/wget, and is run by wrapper.c,
# this port's own, installed as /usr/local/wget.  When a proxy is set,
# the wrapper passes an https URL to wget as http, for the proxy to
# fetch.  wget.1 is this port's own; wget 1.6 has only its
# Texinfo manual.  wget reads /etc/wgetrc (usr/src/etc/wgetrc).
#
BINDIR=	/usr/local
LIBDIR=	/usr/local/lib/wget
CFLAGS=	-O -ml -I. -DHAVE_CONFIG_H -DSYSTEM_WGETRC=\"/etc/wgetrc\"
LDFLAGS= -i
SRCS=	cmpt.c connect.c fnmatch.c ftp-basic.c ftp-ls.c ftp.c getopt.c \
	headers.c host.c html.c http.c init.c log.c main.c md5.c netrc.c \
	rbuf.c recur.c retr.c url.c utils.c version.c
OBJS=	cmpt.o connect.o fnmatch.o ftp-basic.o ftp-ls.o ftp.o getopt.o \
	headers.o host.o html.o http.o init.o log.o main.o md5.o netrc.o \
	rbuf.o recur.o retr.o url.o utils.o version.o
MAN=	wget.0

all:	wget wrapper ${MAN}

wget:	${OBJS}
	${CC} ${LDFLAGS} -ml -stack 16384 -o $@ ${OBJS}

wrapper: wrapper.c
	${CC} ${LDFLAGS} -O -DWGET=\"${LIBDIR}/wget\" -o $@ wrapper.c

${OBJS}: config.h wget.h options.h sysdep.h utils.h

# The wrapper is installed first: the build keeps each program with its
# symbols under the name it is installed by, and checks wget's stack.
install: wget wrapper ${MAN}
	-mkdir -p ${LIBDIR}
	install -c -s -m 755 wrapper ${BINDIR}/wget
	install -c -s -m 755 wget ${LIBDIR}
	install -c -m 444 -o root -g staff ${MAN} /usr/local/man/cat1

${MAN}: wget.1
	/usr/man/manroff wget.1 > ${MAN}

clean:
	rm -f a.out core *.o ${MAN} wget wrapper

depend:
	mkdep ${CFLAGS} ${SRCS}

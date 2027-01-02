#
# sudo 1.7.10p9, from www.sudo.ws, with this port's config.h,
# pathnames.h and sudo_usage.h, for what configure would set here, and
# changes marked 80286 (README.286).  sudo and visudo are large-model
# programs: their code is more than 64K, and their heap needs segments
# of its own.  The objects the two share go in libsudo.a, so that each
# takes only what it uses.  gram.c and toke.c are made from gram.y and
# toke.l by byacc and flex, and come with sudo; they are not made again
# here, even when gram.y or toke.l is newer.  The manual pages are
# sudo's own, with this system's paths and settings filled in.
# /etc/sudoers is usr/src/etc/sudoers.
#
BINDIR=	/usr/local
MANDIR=	/usr/local/man
CFLAGS=	-O -ml -I. -Iauth -DHAVE_CONFIG_H \
	-DSUDOERS_UID=0 -DSUDOERS_GID=0 -DSUDOERS_MODE=0440
LDFLAGS= -i
LIB=	libsudo.a
LIBOBJS= alias.o alloc.o closefrom.o compat.o defaults.o error.o \
	fileops.o find_path.o fnmatch.o getcwd.o getline.o gettime.o \
	glob.o goodpath.o gram.o list.o match.o memrchr.o mkstemps.o \
	pwutil.o redblack.o secure_path.o setsid.o snprintf.o strlcat.o \
	strlcpy.o term.o timestr.o toke.o toke_util.o zero_bytes.o
SUDOOBJS= audit.o boottime.o check.o env.o exec.o getspwuid.o \
	interfaces.o lbuf.o logging.o logwrap.o parse.o parse_args.o \
	passwd.o set_perms.o sudo.o sudo_auth.o sudo_edit.o sudo_nss.o \
	tgetpass.o ttyname.o
SRCS=	alias.c alloc.c audit.c boottime.c check.c closefrom.c \
	compat.c defaults.c env.c error.c exec.c fileops.c \
	find_path.c fnmatch.c getcwd.c getline.c getspwuid.c \
	gettime.c glob.c goodpath.c gram.c interfaces.c lbuf.c list.c \
	logging.c logwrap.c match.c memrchr.c mkstemps.c parse.c \
	parse_args.c pwutil.c redblack.c secure_path.c set_perms.c \
	setsid.c snprintf.c strlcat.c strlcpy.c sudo.c sudo_edit.c \
	sudo_nss.c term.c tgetpass.c timestr.c toke.c toke_util.c \
	ttyname.c visudo.c zero_bytes.c auth/passwd.c \
	auth/sudo_auth.c
MAN=	sudo.0 visudo.0 sudoers.0

all:	sudo visudo ${MAN}

sudo:	${SUDOOBJS} ${LIB}
	${CC} ${LDFLAGS} -ml -stack 12288 -o $@ ${SUDOOBJS} ${LIB}

visudo:	visudo.o ${LIB}
	${CC} ${LDFLAGS} -ml -stack 12288 -o $@ visudo.o ${LIB}

gram.c toke.c:
	@:

${LIB}:	${LIBOBJS}
	rm -f ${LIB}
	ar cr ${LIB} ${LIBOBJS}
	ranlib ${LIB}

passwd.o: auth/passwd.c
	${CC} ${CFLAGS} -c auth/passwd.c

sudo_auth.o: auth/sudo_auth.c
	${CC} ${CFLAGS} -c auth/sudo_auth.c

${LIBOBJS} ${SUDOOBJS} visudo.o: config.h pathnames.h missing.h

# sudoedit is sudo under another name.  sudo is setuid root, readable
# by no one, as FreeBSD installs it.
install: sudo visudo ${MAN}
	install -c -s -o root -g wheel -m 4111 sudo ${BINDIR}/sudo
	rm -f ${BINDIR}/sudoedit
	ln ${BINDIR}/sudo ${BINDIR}/sudoedit
	install -c -s -o root -g wheel -m 755 visudo ${BINDIR}/visudo
	-mkdir -p ${MANDIR}/cat5 ${MANDIR}/cat8
	install -c -m 444 -o root -g staff sudo.0 ${MANDIR}/cat8
	install -c -m 444 -o root -g staff visudo.0 ${MANDIR}/cat8
	install -c -m 444 -o root -g staff sudoers.0 ${MANDIR}/cat5
	rm -f ${MANDIR}/cat8/sudoedit.0
	ln ${MANDIR}/cat8/sudo.0 ${MANDIR}/cat8/sudoedit.0

sudo.0: sudo.8
	/usr/man/manroff sudo.8 > sudo.0

visudo.0: visudo.8
	/usr/man/manroff visudo.8 > visudo.0

sudoers.0: sudoers.5
	/usr/man/manroff sudoers.5 > sudoers.0

clean:
	rm -f a.out core *.o ${LIB} ${MAN} sudo visudo

depend:
	mkdep ${CFLAGS} ${SRCS}

#
# 	#(@)Makefile	2.2 (2.11BSD) 2026/5/13
#
CFLAGS=	-O
LDFLAGS= -i

# Programs that live in subdirectories, and have makefiles of their own.
# 80286: UPSTREAM lists upstream's programs, without mkovmake, which is
# for the PDP-11's overlays.  PORT lists this port's own programs, which
# `make port' makes alone.
UPSTREAM= afio cxref ddd less mtools welcome qterm zmodem
PORT=	adduser bench gzip pkg sudo tinyirc unfsd uweb ve wget
SUBDIR=	${UPSTREAM} ${PORT}

# C programs that live in the current directory and do not need
# explicit make lines.

# Manpage directory
MANDIR= /usr/local/man

all:	${SUBDIR}

port:	${PORT}

${SUBDIR}: FRC
	cd $@; make

FRC:

install: FRC
	-mkdir -p ${MANDIR}/cat1 ${MANDIR}/cat5 ${MANDIR}/cat8
	-chmod 755 ${MANDIR} ${MANDIR}/cat1 ${MANDIR}/cat5 ${MANDIR}/cat8
	-for i in ${SUBDIR}; do \
		(cd $$i; make install); done
	-sh /usr/sbin/makewhatis ${MANDIR}

clean:
	for i in ${SUBDIR}; do (cd $$i; make clean); done

depend:

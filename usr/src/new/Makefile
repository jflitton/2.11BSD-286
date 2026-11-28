#       @(#)Makefile    2.2   (2.11BSD)  2026/11/27

MANDIR= /usr/new/man

CFLAGS=	-O

#
# Default programs that are installed
#
# 80286: l11 and m11 are left out.  They are the PDP-11's linker and
# assembler, written in Macro-11.
STDINST= ansi jove la rcs vmsbackup
SUBDIR= ansi jove la rcs vmsbackup

#
# Special purpose software that requires custom installation or may not
# be needed by all sites.
#
OPTDIR=	kermit5.188 rn nntp

# 80286: build and install kermit, rn and inews from OPTDIR.  inews is
# the NNTP client that rn uses to post.  The NNTP server programs are not
# built: this system reads news from a server on another machine
# (nntp/README).
OPTINST= kermit5.188 nntp/inews rn

all:	${STDINST} ${OPTINST}

${STDINST}: FRC
	cd $@; make

kermit5.188: FRC
	cd $@; make bsd211

nntp/inews rn: FRC
	cd $@; make

FRC:

install:
	-mkdir ${MANDIR}
	-chmod a+r ${MANDIR}
	-for i in 1 2 3 4 5 6 7 8; do \
		(mkdir ${MANDIR}/cat$$i; chmod a+r ${MANDIR}/cat$$i); done
	-for i in ${STDINST} ${OPTINST}; do \
		(cd $$i; make install); done
	-/usr/sbin/makewhatis ${MANDIR}

clean:
	for i in ${SUBDIR} ${OPTINST}; do (cd $$i; make clean); done

depend:
tags:
lint:

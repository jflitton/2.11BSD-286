#
#	@(#)Makefile	1.1 (2.11BSD) 2026/12/22
#
MAN=	netsetup.0
MANSRC=	netsetup.8

all: ${MAN}

${MAN}: ${MANSRC}
	/usr/man/manroff ${MANSRC} > ${MAN}

install: ${MAN}
	install -c -o root -g staff -m 444 ${MAN} /usr/man/cat8
	install -c -o root -g staff -m 755 netsetup.sh /sbin/netsetup

clean:
	rm -f ${MAN}

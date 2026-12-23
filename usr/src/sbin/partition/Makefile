#
#	@(#)Makefile	1.1 (2.11BSD) 2026/12/22
#
MAN=	partition.0
MANSRC=	partition.8

all: ${MAN}

${MAN}: ${MANSRC}
	/usr/man/manroff ${MANSRC} > ${MAN}

install: ${MAN}
	install -c -o root -g staff -m 444 ${MAN} /usr/man/cat8
	install -c -o root -g staff -m 755 partition.sh /sbin/partition

clean:
	rm -f ${MAN}

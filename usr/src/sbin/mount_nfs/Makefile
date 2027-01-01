#
# mount_nfs, the NFS client.  mntopts.h is mount's.
#
CFLAGS=	-O -I../mount
LDFLAGS= -i
SRCS=	mount_nfs.c nfs.c rpc.c
OBJS=	mount_nfs.o nfs.o rpc.o
MAN=	mount_nfs.0
MANSRC=	mount_nfs.8

all:	mount_nfs ${MAN}

mount_nfs: ${OBJS}
	${CC} ${CFLAGS} ${LDFLAGS} -o $@ ${OBJS}

${OBJS}: mount_nfs.h

mount_nfs.0: ${MANSRC}
	/usr/man/manroff ${MANSRC} > ${MAN}

clean:
	rm -f ${OBJS} ${MAN} mount_nfs tags

depend: ${SRCS}
	mkdep ${CFLAGS} ${SRCS}

install: all
	install -c -o root -g staff -m 444 ${MAN} /usr/man/cat8
	install -c -s -o root -g staff -m 755 mount_nfs /sbin/mount_nfs

#
# unfsd, the NFS server, and portmap, which tells a client its port.
# unfsd is UNFS3 0.11.0.  portmap and the RPC library in rpc, which both
# are linked with, are OpenBSD's.  All have this port's changes, marked
# 80286 (README.286).  Both are small-model programs.
#
BINDIR=	/usr/local
MANDIR=	/usr/local/man
RCDIR=	/usr/local/etc/rc.d
LIBDIR=	/usr/local/lib/unfsd
CFLAGS=	-O -I.
LDFLAGS= -i
LIB=	rpc/librpc.a
SRCS=	attr.c daemon.c error.c exports.c fd_cache.c fh.c fh_cache.c \
	mount.c nfs.c readdir.c user.c xdr.c
OBJS=	attr.o daemon.o error.o exports.o fd_cache.o fh.o fh_cache.o \
	mount.o nfs.o readdir.o user.o xdr.o
HDRS=	attr.h config.h daemon.h error.h exports.h fd_cache.h fh.h \
	fh_cache.h mount.h nfs.h readdir.h user.h xdr.h
RPCHDRS= rpc/auth.h rpc/auth_unix.h rpc/pmap_clnt.h rpc/pmap_prot.h \
	rpc/rpc.h rpc/rpc_msg.h rpc/svc.h rpc/svc_auth.h rpc/types.h \
	rpc/xdr.h
RPCSRCS= rpc/authunix_prot.c rpc/pmap_clnt.c rpc/pmap_prot.c \
	rpc/pmap_prot2.c rpc/rpc_callmsg.c rpc/rpc_commondata.c \
	rpc/rpc_prot.c rpc/svc.c rpc/svc_auth.c rpc/svc_auth_unix.c \
	rpc/svc_tcp.c rpc/svc_udp.c rpc/xdr.c rpc/xdr_array.c \
	rpc/xdr_mem.c rpc/xdr_reference.c
MAN=	unfsd.0 exports.0 portmap.0
LICENSES= LICENSE rpc/LICENSE portmap/LICENSE

all:	unfsd portmap/portmap ${MAN}

unfsd:	${OBJS} ${LIB}
	${CC} ${LDFLAGS} -o $@ ${OBJS} ${LIB}

portmap/portmap: portmap/portmap.o ${LIB}
	${CC} ${LDFLAGS} -o $@ portmap/portmap.o ${LIB}

portmap/portmap.o: portmap/portmap.c ${RPCHDRS}
	cd portmap; ${CC} ${CFLAGS} -I.. -c portmap.c

${LIB}:	${RPCSRCS} ${RPCHDRS}
	cd rpc; make

${OBJS}: ${HDRS} ${RPCHDRS}

install: unfsd portmap/portmap ${MAN}
	install -c -s -m 755 unfsd ${BINDIR}
	install -c -s -m 755 portmap/portmap ${BINDIR}
	-mkdir -p ${RCDIR} ${MANDIR}/cat5 ${MANDIR}/cat8
	-chmod 755 /usr/local/etc ${RCDIR}
	install -c -m 644 unfsd.sh ${RCDIR}
	-mkdir -p ${LIBDIR}
	-chmod 755 /usr/local/lib ${LIBDIR}
	(for i in ${LICENSES}; do cat $$i; echo; done) > ${LIBDIR}/LICENSE
	-chmod 444 ${LIBDIR}/LICENSE
	install -c -m 444 -o root -g staff unfsd.0 ${MANDIR}/cat8
	install -c -m 444 -o root -g staff portmap.0 ${MANDIR}/cat8
	install -c -m 444 -o root -g staff exports.0 ${MANDIR}/cat5

unfsd.0: unfsd.8
	/usr/man/manroff unfsd.8 > unfsd.0

exports.0: exports.5
	/usr/man/manroff exports.5 > exports.0

portmap.0: portmap/portmap.8
	/usr/man/manroff portmap/portmap.8 > portmap.0

clean:
	rm -f a.out core *.o ${MAN} unfsd portmap/*.o portmap/portmap
	cd rpc; make clean

depend:
	mkdep ${CFLAGS} ${SRCS}

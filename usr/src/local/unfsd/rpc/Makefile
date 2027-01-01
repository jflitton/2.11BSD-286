#
# The RPC library, which unfsd and portmap are linked with
#
CFLAGS=	-O -I..
LIB=	librpc.a
OBJS=	authunix_prot.o pmap_clnt.o pmap_prot.o pmap_prot2.o \
	rpc_callmsg.o rpc_commondata.o rpc_prot.o svc.o svc_auth.o \
	svc_auth_unix.o svc_tcp.o svc_udp.o xdr.o xdr_array.o xdr_mem.o \
	xdr_reference.o
HDRS=	auth.h auth_unix.h pmap_clnt.h pmap_prot.h rpc.h rpc_msg.h \
	svc.h svc_auth.h types.h xdr.h

${LIB}:	${OBJS}
	rm -f ${LIB}
	ar cr ${LIB} ${OBJS}
	ranlib ${LIB}

${OBJS}: ${HDRS}

clean:
	rm -f *.o ${LIB}

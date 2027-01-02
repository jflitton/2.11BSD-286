#
# Copyright (c) 1987 Regents of the University of California.
# All rights reserved.
#
# Redistribution and use in source and binary forms are permitted
# provided that the above copyright notice and this paragraph are
# duplicated in all such forms and that any documentation,
# advertising materials, and other materials related to such
# distribution and use acknowledge that the software was developed
# by the University of California, Berkeley.  The name of the
# University may not be used to endorse or promote products derived
# from this software without specific prior written permission.
# THIS SOFTWARE IS PROVIDED ``AS IS'' AND WITHOUT ANY EXPRESS OR
# IMPLIED WARRANTIES, INCLUDING, WITHOUT LIMITATION, THE IMPLIED
# WARRANTIES OF MERCHANTIBILITY AND FITNESS FOR A PARTICULAR PURPOSE.
#
#	@(#)Makefile	5.4.7 (2.11BSD) 2026/12/22
#
# 80286: the pages for the PDP-11's devices are left out.
MDIR=	/usr/man/cat4
SRCS=	aha.4 arp.4 com.4 cons.4 ec.4 ep.4 fd.4 fl.4 icmp.4 inet.4 intro.4 \
	ip.4 lo.4 lp.4 mem.4 mtio.4 ne.4 networking.4 nfs.4 npx.4 null.4 \
	psm.4 pty.4 rd.4 sd.4 st.4 tcp.4 tty.4 udp.4 wd.4
OBJS=	aha.0 arp.0 com.0 cons.0 ec.0 ep.0 fd.0 fl.0 icmp.0 inet.0 intro.0 \
	ip.0 lo.0 lp.0 mem.0 mtio.0 ne.0 networking.0 nfs.0 npx.0 null.0 \
	psm.0 pty.0 rd.0 sd.0 st.0 tcp.0 tty.0 udp.0 wd.0

.SUFFIXES: .4 .0

.4.0:
	/usr/man/manroff $*.4 > $*.0

all: ${OBJS}

clean: FRC
	rm -f ${OBJS}

install: all
	install -c -o root -g staff -m 444 ${OBJS} ${MDIR}
	rm -f ${MDIR}/kbd.0
	ln ${MDIR}/cons.0 ${MDIR}/kbd.0
	rm -f ${MDIR}/kmem.0
	ln ${MDIR}/mem.0 ${MDIR}/kmem.0
	rm -f ${MDIR}/zero.0
	ln ${MDIR}/null.0 ${MDIR}/zero.0
	rm -f ${MDIR}/stdin.0 ${MDIR}/stdout.0 ${MDIR}/stderr.0
	ln ${MDIR}/fd.0 ${MDIR}/stdin.0
	ln ${MDIR}/fd.0 ${MDIR}/stdout.0
	ln ${MDIR}/fd.0 ${MDIR}/stderr.0

FRC:

OPTS= -DUCB_METER -DFPSIM -DINET -DNFS
#
# Copyright (c) 1988 Regents of the University of California.
# All rights reserved.
#
# Redistribution and use in source and binary forms are permitted
# provided that this notice is preserved and that due credit is given
# to the University of California at Berkeley. The name of the University
# may not be used to endorse or promote products derived from this
# software without specific prior written permission. This software
# is provided ``as is'' without express or implied warranty.
#
#	2.13	(2.11BSD) 2026/11/27
#
#########################################################
# Networking kernel for the 286				#
#########################################################
#
# config writes the OPTS line above this one.  It also copies Make.sys,
# Make.i286, Make.i286at, Make.net and Make.i286net into this directory.
# Each of those compiles the objects of its own source directory here.
#
#	make		build the kernel, unix, and the linker's map of
#			it, unix.map
#	make install	install unix as /unix and keep the old one as
#			/unix.old, to give to /boot if the new one does
#			not start
#	make depend	record what each object is made from, so make
#			knows when to rebuild it
#
# The kernel's version string gives the day it was built, or DATE from
# the environment if that is set (../conf/newvers.sh).

H=	../h
M=	../machine
CRT=	../../lib/libc/i286/crt

# -I.. finds headers that are named relative to sys/ and are not in
# /usr/include: pdpif/if_uba.h.
DEFS=	-DKERNEL ${OPTS} -I. -I${H} -I..
CFLAGS=	-O -mm ${DEFS}
AS=	as -mm -DFAR -I${M}/ -I${CRT}/

SUB=	sys i286 i286at net i286net

# GENERAL RULES:
# mch_start.o must be linked first, because the kernel starts at the
# beginning of it.  The kernel's segments use GDT selectors from slot 16
# on (docs/boot.md).  Its stacks are in its data segment (uslot,
# param.c).
#
# CONF	The assembly code, and the long arithmetic routines from the C
#	library's crt.
# BASE	The kernel's C code.  A driver whose device count is 0
#	compiles to nothing.
# NETOBJ The network code.  It has its own data segment, NET_GROUP, and
#	runs on the kernel's stacks (docs/network.md).  cc -nd=NET
#	puts its data in that segment.

CONF=	mch_start.o mch_trap.o mch_copy.o mch_swtch.o mch_xxx.o mch_net.o \
	mch_fpsim.o i4m.o i4d.o

BASE=	clock.o conf.o cons.o fpsim.o machdep.o mem.o rd.o trap.o \
	aha.o com.o fl.o kbd.o lp.o npx.o pcdisk.o psm.o sd.o st.o vt.o \
	wd.o \
	init_main.o init_sysent.o kern_acct.o kern_clock.o \
	kern_descrip.o kern_exec.o kern_exit.o kern_fork.o kern_mman.o \
	kern_proc.o kern_prot.o kern_prot2.o kern_resource.o kern_sig.o \
	kern_sig2.o kern_subr.o kern_synch.o kern_sysctl.o kern_time.o \
	kern_xxx.o quota_kern.o quota_subr.o quota_sys.o quota_ufs.o \
	subr_log.o subr_prf.o subr_rmap.o subr_xxx.o \
	sys_generic.o sys_inode.o sys_kern.o sys_pipe.o sys_process.o \
	syscalls.o tty.o tty_conf.o tty_pty.o tty_subr.o tty_tty.o \
	uipc_syscalls.o \
	ufs_alloc.o ufs_bio.o ufs_bmap.o ufs_disksubr.o ufs_dsort.o \
	ufs_fio.o ufs_inode.o ufs_mount.o ufs_namei.o ufs_subr.o \
	ufs_syscalls.o ufs_syscalls2.o vfs_vnops.o vm_proc.o vm_sched.o \
	vm_swap.o vm_swp.o vm_text.o

NETOBJ=	af.o if.o if_loop.o if_sl.o raw_cb.o raw_usrreq.o route.o \
	if_ether.o in.o mch_cksum.o in_pcb.o in_proto.o ip_icmp.o \
	ip_input.o ip_output.o raw_ip.o tcp_input.o tcp_output.o \
	tcp_debug.o tcp_subr.o tcp_timer.o tcp_usrreq.o udp_usrreq.o \
	net_data.o net_sys.o sys_socket.o uipc_domain.o uipc_mbuf.o \
	uipc_proto.o uipc_socket.o uipc_socket2.o uipc_usrreq.o \
	if_eth.o if_ep.o dp8390.o if_ec.o if_ne.o

KERNOBJ=${CONF} ${BASE} ${NETOBJ} sys_nfs.o vers.o param.o

all: unix

unix: ${SUB} vers.o param.o
	ld -mm -gdt 16 -stack 0 -M -o unix ${KERNOBJ} > unix.map

vers.o: FRC
	sh ../conf/newvers.sh
	${CC} ${CFLAGS} -c vers.c

param.o: param.c
	${CC} ${CFLAGS} -c param.c

sys i286 i286at:
	make -f Make.$@ AS="${AS}" CFLAGS="${CFLAGS}"

net i286net:
	make -f Make.$@ AS="${AS}" CFLAGS="${CFLAGS} -DSUPERVISOR -nd=NET"

clean:
	rm -f unix unix.map *.o vers.c

install:
	-cp /unix /unix.old
	install -c -o root -g kmem -m 744 unix /unix

depend: FRC
	for i in ${SUB}; do \
		make -f Make.$$i CFLAGS="${CFLAGS}" depend; done
	mkdep ${CFLAGS} param.c

FRC:

# DO NOT DELETE THIS LINE -- mkdep uses it.
# DO NOT PUT ANYTHING AFTER THIS LINE, IT WILL GO AWAY.

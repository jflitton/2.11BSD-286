#
# Public domain - 1996/10/26 - sms
#
#	@(#)Makefile	1.4 (2.11BSD) 2025/11/25
#
CFLAGS=	-O

SUBDIR= badsect clri dcheck dhclient dmesg dump fdisk fsck icheck \
	ifconfig init mkfs mknod mkpasswd mount mount_nfs ncheck \
	netsetup newfs partition quotacheck reboot restor route routed savecore \
	shutdown slattach swapon testnet umount

all:	${SUBDIR}

${SUBDIR}: FRC
	cd $@; make ${MFLAGS} all

FRC:

install: FRC
	-for i in ${SUBDIR}; do \
		(cd $$i; make ${MFLAGS} install); done

clean:
	for i in ${SUBDIR}; do (cd $$i; make ${MFLAGS} clean); done

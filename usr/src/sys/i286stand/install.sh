#!/bin/sh
#
# install: install the system over the network onto one of this
# machine's disks.  buildmini puts it on the install diskette as
# /sbin/install.  It asks for the machine's name and network settings
# (netsetup), and which disk and how to divide it (partition).  Then,
# asking nothing more, it swaps on the disk's swap partition (swapon),
# makes the file systems, checks that the package server answers,
# installs the system's packages there (pkg), makes the devices
# (MAKEDEV), writes the settings and /etc/fstab, and gives the disk the
# boot block (disklabel -B).  Last, it asks for root's password (passwd).
# docs/install.md has the steps around it.  A server other than the
# project's can be named in /etc/pkg.conf here, and the new system gets
# the same file.
#
PATH=/bin:/sbin:/usr/local
export PATH
umask 022
net=/tmp/net

echo "Install 2.11BSD over the network.  Enter takes the default in brackets."
echo ""
# The answers are kept in $net, so that install run again offers them.
if test ! -d $net
then
	mkdir $net $net/etc || exit 1
fi
oldgateway=
if test -f $net/etc/rc.conf
then
	oldgateway=`sed -n 's/^gateway=//p' $net/etc/rc.conf`
fi
netsetup $net || exit 1
. $net/etc/rc.conf
cp $net/etc/resolv.conf /etc/resolv.conf || exit 1
ifconfig ne0 inet $address netmask $netmask up || exit 1
if test -n "$oldgateway"
then
	route delete default $oldgateway > /dev/null 2>&1
fi
route add default $gateway 1 > /dev/null || exit 1

echo ""
echo -n "Install the sources too (about 30 MB)? [n] "
read src || exit 1
case "$src" in
y|yes)	sets="base src" ;;
*)	sets=base ;;
esac
# The disks there are, and the first of them, to offer.
disks=
for d in wd0 wd1 sd0 sd1
do
	if disklabel $d > /dev/null 2>&1
	then
		disks="$disks $d"
	fi
done
if test -z "$disks"
then
	echo "install: there is no disk to install on" >&2
	exit 1
fi
first=`expr "$disks" : ' \([^ ]*\)'`
while :
do
	echo -n "Disk to install on [$first]: "
	read disk || exit 1
	if test -z "$disk"
	then
		disk=$first
	fi
	case " $disks " in
	*" $disk "*)	break ;;
	esac
	echo "The disks here are$disks."
done
partition $disk || exit 1

echo ""
echo "Installing.  This takes up to 45 minutes on a 10 MHz 286.  At the end"
echo "it asks for a password for root."
# The disk is named in the new system's /etc/fstab as the first of its
# kind, wd0 or sd0: the disk it will start from.
kind=`expr $disk : '\(..\)'`
# From a run that stopped part way.
umount /dev/${disk}d > /dev/null 2>&1
umount /dev/${disk}a > /dev/null 2>&1
# The diskette's swap is 256K of memory, too little for pkg on a machine
# with less than 4 MB.  Swap on the disk's as well.  Run again, install
# adds the line again, and swapon -a passes over what it swaps on already.
echo "/dev/${disk}b	none	swap	sw	0	0" >> /etc/fstab
swapon -a || exit 1
newfs ${disk}a > /dev/null || exit 1
mount /dev/${disk}a /mnt || exit 1
src=`disklabel $disk | sed -n '/^  d:/p'`
if test -n "$src"
then
	newfs ${disk}d > /dev/null || exit 1
	mkdir /mnt/usr /mnt/usr/src || exit 1
	mount /dev/${disk}d /mnt/usr/src || exit 1
fi
if test -f /etc/pkg.conf
then
	mkdir /mnt/etc || exit 1
	cp /etc/pkg.conf /mnt/etc/pkg.conf || exit 1
fi
# The package lists go on the new disk: the miniroot has no room.
echo -n "Checking the network... "
if pkg -r /mnt update > /tmp/update 2>&1
then
	echo "ok"
else
	echo "failed:"
	cat /tmp/update
	echo "Check the addresses and the cable, then type install again."
	exit 1
fi
pkg -r /mnt install -U -y $sets || exit 1
echo ""
echo "Making the devices..."
# The new system's MAKEDEV, run there: it needs that system's awk.
chroot /mnt sh -c "cd /dev; sh MAKEDEV all" > /dev/null || exit 1
echo "Writing the settings..."
netsetup -f $net /mnt || exit 1
sed "s/wd0/${kind}0/" /mnt/etc/fstab > /tmp/fstab || exit 1
if test -n "$src"
then
	echo "/dev/${kind}0d	/usr/src	ufs	rw		1	2" >> /tmp/fstab
fi
cp /tmp/fstab /mnt/etc/fstab || exit 1
if test -n "$src"
then
	umount /dev/${disk}d || exit 1
fi
umount /dev/${disk}a || exit 1
echo "Making the disk bootable..."
disklabel -B $disk || exit 1
# The password last, so that once it is typed the install is done.
# passwd reads the terminal, so it writes there too.  It finishes the
# password files after it exits: wait for that.
echo ""
echo "Choose a password for root, the system's administrator: six or more"
echo "characters, not all lower case.  Type it twice; it does not show."
echo "Enter alone leaves root without one."
mount /dev/${disk}a /mnt || exit 1
chroot /mnt sh -c 'passwd root > /dev/tty 2>&1
	while test -f /etc/ptmp; do /usr/bin/sleep 1; done'
umount /dev/${disk}a || exit 1
echo ""
echo "Done.  Remove the diskette and type reboot."
echo "Then pkg search lists the other software you can add."

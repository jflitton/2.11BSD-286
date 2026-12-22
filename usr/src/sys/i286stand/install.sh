#!/bin/sh
#
# install: install the system over the network onto one of this
# machine's disks.  buildmini puts it on the install diskette as
# /sbin/install.  It asks for the machine's name and network settings
# (netsetup), and gets the addresses from the network's DHCP server
# (dhclient) unless they are typed.  It asks whether to install the
# sources, which serial port a mouse is on, if one is, and which disk
# and how to divide it (partition).
# A PS/2 mouse needs no answer: /etc/rc starts moused for it.  Then,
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

echo "2.11BSD for the 286: installation over the network"
echo ""
echo "Press Enter to take the answer in brackets.  Your disk is not changed"
echo "until you say so."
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
interface=
. $net/etc/rc.conf
test -n "$interface" || exit 1
if test -n "$oldgateway"
then
	route delete default $oldgateway > /dev/null 2>&1
fi
if test "$address" = dhcp
then
	# The DHCP server gives the address, the router and the name
	# server.  dhclient stays, to renew the lease while the system
	# installs.  Run again, it says that it has the address already.
	if dhclient -1 -h $hostname $interface
	then
		echo dhcp > $net/dhcp
	else
		echo "Check the network cable, then type \`install' to try again."
		echo "To type the addresses yourself, answer n to DHCP."
		exit 1
	fi
elif test -f $net/dhcp
then
	# dhclient has the interface, and the miniroot has no kill.
	echo "install: $interface already has an address from DHCP" >&2
	echo "To type the addresses yourself, start again from the diskette." >&2
	exit 1
else
	cp $net/etc/resolv.conf /etc/resolv.conf || exit 1
	ifconfig $interface inet $address netmask $netmask up || exit 1
	route add default $gateway 1 > /dev/null || exit 1
fi

echo ""
echo -n "Install the system's source code (35 MB)? [n] "
read src || exit 1
case "$src" in
y|yes)	sets="base src"; srcsize=64 ;;
*)	sets=base; srcsize=0 ;;
esac
while :
do
	echo -n "Serial mouse port (com1, com2 or none)? [none] "
	read mouse || exit 1
	case "$mouse" in
	com1)		mouse=tty00; break ;;
	com2)		mouse=tty01; break ;;
	""|none)	mouse=; break ;;
	esac
	echo "Please answer com1, com2 or none."
done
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
	echo "install: no hard disk found" >&2
	echo "Check its cables, and its settings in the BIOS setup." >&2
	exit 1
fi
first=`expr "$disks" : ' \([^ ]*\)'`
echo ""
echo "Hard disks found:$disks"
echo "(wd is an IDE, MFM or RLL disk; sd is a SCSI disk.)"
while :
do
	echo -n "Install on which disk? [$first] "
	read disk || exit 1
	if test -z "$disk"
	then
		disk=$first
	fi
	case " $disks " in
	*" $disk "*)	break ;;
	esac
	echo "$disk: no such disk"
done
# With the sources, offer them a partition with room to build in.  On a
# disk with no room for them, partition exits with 2: install the
# system without them.
partition $disk $srcsize
case $? in
0)	;;
2)	echo "Installing without the source code."
	sets=base
	partition $disk 0 || exit 1 ;;
*)	exit 1 ;;
esac

echo ""
echo "Installing the system.  This takes up to an hour."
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
case "`sed -n '$p' /etc/fstab`" in
"/dev/${disk}b	"*)	;;
*)	echo "install: can't write /etc/fstab" >&2
	exit 1 ;;
esac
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
echo -n "Contacting the package server... "
if pkg -r /mnt update > /tmp/update 2>&1
then
	echo "done."
else
	echo "failed."
	cat /tmp/update
	echo "Check the network cable and your answers, then type \`install' to"
	echo "try again."
	exit 1
fi
pkg -r /mnt install -U -y $sets || exit 1
echo ""
echo "Creating device files."
# The new system's MAKEDEV, run there: it needs that system's awk.
chroot /mnt sh -c "cd /dev; sh MAKEDEV all" > /dev/null || exit 1
echo "Creating /etc/fstab, /etc/rc.conf and /etc/hosts."
netsetup -f $net /mnt || exit 1
# The copy is made on the new disk: the miniroot has no room.
sed "s/wd0/${kind}0/" /mnt/etc/fstab > /mnt/tmp/fstab || exit 1
if test -n "$src"
then
	echo "/dev/${kind}0d	/usr/src	ufs	rw		1	2" >> /mnt/tmp/fstab
fi
cp /mnt/tmp/fstab /mnt/etc/fstab && rm /mnt/tmp/fstab || exit 1
# A serial mouse: moused reads its port, so no one logs in there.  The
# edited ttys is made on the new disk: the miniroot has no room.
if test -n "$mouse"
then
	echo "mouse=$mouse" >> /mnt/etc/rc.conf || exit 1
	sed "s/^\($mouse[ 	].*[ 	]\)on\([ 	]\)/\1off\2/" /mnt/etc/ttys > /mnt/tmp/ttys &&
	    cp /mnt/tmp/ttys /mnt/etc/ttys && rm /mnt/tmp/ttys || exit 1
fi
if test -n "$src"
then
	umount /dev/${disk}d || exit 1
fi
umount /dev/${disk}a || exit 1
echo "Installing the boot block on $disk."
disklabel -B $disk || exit 1
# The password last, so that once it is typed the install is done.
# passwd reads the terminal, so it writes there too.  It finishes the
# password files after it exits: wait for that.
echo ""
echo "Choose a password for root, the system administrator."
echo "It is not shown as you type."
mount /dev/${disk}a /mnt || exit 1
chroot /mnt sh -c 'passwd root > /dev/tty 2>&1
	while test -f /etc/ptmp; do /usr/bin/sleep 1; done'
umount /dev/${disk}a || exit 1
echo ""
echo "Installation complete.  Remove the diskette and type \`reboot'."
echo ""
echo "When the system is up, log in as root.  Type \`adduser' to add an"
echo "account for yourself, and \`pkg search' to list more software."

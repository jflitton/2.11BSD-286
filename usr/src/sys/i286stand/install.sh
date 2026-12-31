#!/bin/sh
#
# install: install the system onto one of this machine's disks, over the
# network or from the base diskettes.  buildmini puts it on the install
# diskette as /sbin/install.  If the machine has an Ethernet card, it
# asks which of the two to install from.  For the network it also asks
# whether to install the server's kernel or the install diskette's.
#
# For the network it asks for the machine's name and network settings
# (netsetup), and gets the addresses from the network's DHCP server
# (dhclient) unless they are typed.  It asks whether to install the
# sources.  For diskettes it asks for the machine's name alone, and
# leaves the sources out, as they would take many more diskettes.
#
# It asks whether to install the C compiler and nroff, which are packages
# a system can do without (cc and text).
#
# It asks which serial port a mouse is on, if one is, and which disk to
# install on.  A PS/2 mouse needs no answer: /etc/rc starts moused for
# it.  It prints the disk's PC partition table and asks whether to use
# the whole disk, to use the 2.11BSD partition if the table has one, or
# to edit the table (fdisk), as OpenBSD's install does (md_prep_fdisk in
# its distrib/i386/common/install.md).  Then it asks how to divide the
# disk or the partition (partition), swaps on the disk's swap partition
# (swapon) and makes the file systems.
#
# Next, it checks that the package server answers.  Or it asks for each
# base diskette in turn, and copies its packages to the new disk's
# /distrib, which pkg then uses as its server.  The last base diskette
# holds the compiler alone, and install does not ask for it when the
# compiler is not wanted.  From here on it asks nothing.  It installs the
# system's packages (pkg), makes the devices (MAKEDEV), writes the
# settings and /etc/fstab, and gives the disk the boot block (disklabel
# -B).  Last, it asks for root's password (passwd).
#
# The install diskette's kernel is one that starts on this machine, and a
# diskette made to try a fix has a kernel the server does not have.  pkg
# installs the server's kernel all the same, with the packages.  The
# diskette's /unix and /boot are then copied over the server's, whose
# kernel stays as /unix.old.
#
# docs/install.md has the steps around it.  A server other than the
# project's, or the key of base diskettes other than the project's, can
# be named in /etc/pkg.conf here, and the new system gets the same file.
# tools/pkg-diskettes.py makes the base diskettes.
#
PATH=/bin:/sbin:/usr/local
export PATH
umask 022

echo "2.11BSD for the 286: installation"
echo ""
echo "Press Enter to take the answer in brackets.  Your disk is not changed"
echo "until you say so."
echo ""
from=d
for i in ep0 ec0 ne0
do
	if ifconfig $i > /dev/null 2>&1
	then
		from=n
	fi
done
if test $from = d
then
	echo "No Ethernet card found: installing from the base diskettes."
fi
while test $from = n
do
	echo -n "Install from the network or from diskettes (n or d)? [n] "
	read from || exit 1
	case "$from" in
	n|network|"")	from=n; break ;;
	d|diskettes)	from=d; break ;;
	esac
	echo "Please answer n or d."
	from=n
done
kernel=n
while test $from = n
do
	echo -n "Install the kernel from the network or from this diskette (n or d)? [n] "
	read kernel || exit 1
	case "$kernel" in
	n|network|"")	kernel=n; break ;;
	d|diskette)	;;
	*)	echo "Please answer n or d."
		continue ;;
	esac
	# The machine started from the diskette through the BIOS.  The
	# kernel may not be able to read it, as on a PicoMEM.  buildmini
	# writes the second sector, which is read before the diskette is
	# mounted, as the kernel mounts any diskette, whatever is on it.
	dd if=/dev/rfl0 of=/tmp/label bs=512 skip=1 count=1 2> /dev/null
	if test $? != 0
	then
		echo "The diskette can't be read.  The kernel will come from the network."
		kernel=n
		break
	fi
	label=`sed -n '/^2\.11BSD-286 install diskette$/p' /tmp/label`
	if test -n "$label"
	then
		kernel=d
		break
	fi
	echo "That is not the install diskette."
done
# The answers are kept in $net, so that install run again offers them.
# The name given for diskettes has its own place: what an earlier run left
# in /tmp/net would have the new system wait for a network as it starts.
net=/tmp/net
if test $from = d
then
	net=/tmp/name
fi
if test ! -d $net
then
	mkdir $net $net/etc || exit 1
fi
oldgateway=
if test -f $net/etc/rc.conf
then
	oldgateway=`sed -n 's/^gateway=//p' $net/etc/rc.conf`
fi
interface=
if test $from = d
then
	netsetup -h $net || exit 1
else
	netsetup $net || exit 1
	. $net/etc/rc.conf
	test -n "$interface" || exit 1
fi
if test -n "$oldgateway"
then
	route delete default $oldgateway > /dev/null 2>&1
fi
if test $from = d
then
	:
elif test "$address" = dhcp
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
sets=base
srcsize=0
if test $from = d
then
	# mtools reads MS-DOS diskettes, which is how more software gets
	# to a machine without a network.
	sets="base mtools"
else
	while :
	do
		echo -n "Install the system's source code (35 MB)? [n] "
		read src || exit 1
		case "$src" in
		y|yes)		srcsize=64; break ;;
		n|no|"")	break ;;
		esac
		echo "Please answer y or n."
	done
fi
while :
do
	echo -n "Install the C compiler (3 MB)? [y] "
	read cc || exit 1
	case "$cc" in
	y|yes|"")	cc=y; sets="$sets cc"; break ;;
	n|no)		cc=n; break ;;
	esac
	echo "Please answer y or n."
done
while :
do
	echo -n "Install nroff, which formats documents (1 MB)? [y] "
	read text || exit 1
	case "$text" in
	y|yes|"")	sets="$sets text"; break ;;
	n|no)		break ;;
	esac
	echo "Please answer y or n."
done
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
# Which part of the disk.  -w has partition take the whole disk, also
# when the table has a 2.11BSD partition.  fdisk exits with 2, and says
# to reboot, if the kernel still uses another table than the disk has:
# the table was changed while the disk was in use, as it is once an
# earlier run of install swaps on it.  The system would be installed
# where the old table has the 2.11BSD partition.
whole=
while :
do
	fdisk -l $disk > /tmp/mbr 2>&1
	status=$?
	cat /tmp/mbr
	if test $status = 2
	then
		exit 1
	fi
	area=whole
	also=
	case "`cat /tmp/mbr`" in
	*"  b9  "*)
		area=BSD
		also=", use the (B)SD area" ;;
	esac
	echo -n "Use (W)hole disk$also or (E)dit the MBR? [$area] "
	read answer || exit 1
	case "$answer" in
	"")	answer=$area ;;
	esac
	case "$answer" in
	[wW]*)	whole=-w
		break ;;
	[bB]*)	test $area = BSD && break ;;
	[eE]*)	fdisk $disk
		if test $? = 2
		then
			exit 1
		fi
		case "`fdisk -l $disk 2> /dev/null`" in
		*"  b9  "*)
			break ;;
		esac
		echo "No 2.11BSD partition in MBR, try again." ;;
	esac
done
rm -f /tmp/mbr
# With the sources, offer them a partition with room to build in.  On a
# disk with no room for them, partition exits with 2: install the
# system without them.
partition $whole $disk $srcsize
case $? in
0)	;;
2)	echo "Installing without the source code."
	srcsize=0
	partition $whole $disk 0 || exit 1 ;;
*)	exit 1 ;;
esac
if test $srcsize != 0
then
	sets="$sets src"
fi

echo ""
echo "Installing the system.  This takes up to an hour."
# The disk is named in the new system's /etc/fstab as the first of its
# kind, wd0 or sd0: the disk it will start from.
kind=`expr $disk : '\(..\)'`
# From a run that stopped part way.
umount /dev/fl0 > /dev/null 2>&1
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
if test $kernel = d
then
	# Now, while the diskette is still in the drive.  The copies are put
	# in place once pkg has installed the server's.
	mkdir /mnt/fd /mnt/kernel || exit 1
	copied=n
	if mount -r /dev/fl0 /mnt/fd
	then
		if cp /mnt/fd/unix /mnt/fd/boot /mnt/kernel 2> /dev/null
		then
			copied=y
		fi
		umount /dev/fl0 || exit 1
	fi
	if test $copied = n
	then
		echo "The diskette's kernel can't be read.  Type \`install' to try again."
		exit 1
	fi
	rm -r /mnt/fd || exit 1
fi
if test $from = d
then
	# Copy the base diskettes to the new disk, where together they are
	# a package server's directory.
	fd=/mnt/distrib/fd
	mkdir /mnt/distrib /mnt/distrib/All $fd || exit 1
	echo ""
	n=1
	count=
	release=
	while test -z "$count" || test $n -le $count
	do
		echo -n "Insert base diskette $n in drive A and press Enter: "
		read answer || exit 1
		# The second sector says which diskette it is.  It is read
		# before mounting, as the kernel mounts any diskette, whatever
		# is on it.
		dd if=/dev/rfl0 of=/tmp/label bs=512 skip=1 count=1 2> /dev/null
		if test $? != 0
		then
			echo "The diskette can't be read.  Check that it is in the drive.  If it"
			echo "is, make it again from its image, on another diskette."
			continue
		fi
		# The release, which diskette it is, how many there are, and
		# how many without the compiler's, which are the last.
		set x `sed -n 's/^2\.11BSD-286 \([^ ]*\) base diskette \([0-9]*\) of \([0-9]*\), \([0-9]*\) without the compiler$/\1 \2 \3 \4/p' /tmp/label`
		if test -z "$5"
		then
			echo "That is not a base diskette."
			continue
		fi
		if test -n "$count" && test "$2" != "$release"
		then
			echo "That diskette is from release $2, and base diskette 1 is from"
			echo "release $release."
			continue
		fi
		if test $3 != $n
		then
			echo "That is base diskette $3."
			continue
		fi
		last=$4
		if test $cc = n
		then
			last=$5
		fi
		echo "Copying base diskette $n of $last."
		copied=n
		if mount -r /dev/fl0 $fd
		then
			# The kernel says what it can't read or write, and the
			# miniroot has not the file of error messages cp needs.
			if cp $fd/index $fd/index.sig /mnt/distrib 2> /dev/null &&
			    cp $fd/All/* /mnt/distrib/All 2> /dev/null
			then
				copied=y
			fi
			umount /dev/fl0 || exit 1
		fi
		if test $copied = n
		then
			echo "Base diskette $n can't be read.  Try it again.  If it still can't be"
			echo "read, make it again from its image, on another diskette."
			continue
		fi
		release=$2
		count=$last
		n=`expr $n + 1`
	done
	echo "That was the last diskette.  You can take it out."
	echo ""
	test -d /mnt/etc || mkdir /mnt/etc || exit 1
	echo "server file:///mnt/distrib/" >> /mnt/etc/pkg.conf || exit 1
	echo -n "Checking the list of packages... "
	again="Make the base diskettes again from their images"
else
	echo -n "Contacting the package server... "
	again="Check the network cable and your answers"
fi
# The package lists go on the new disk: the miniroot has no room.
if pkg -r /mnt update > /tmp/update 2>&1
then
	echo "done."
else
	echo "failed."
	cat /tmp/update
	echo "$again, then type \`install' to"
	echo "try again."
	exit 1
fi
pkg -r /mnt install -U -y $sets || exit 1
if test $kernel = d
then
	echo ""
	echo "Installing the diskette's kernel.  The server's is kept as /unix.old."
	# Each file keeps its owner and mode, as it is there already.
	cp /mnt/unix /mnt/unix.old || exit 1
	cp /mnt/kernel/unix /mnt/unix || exit 1
	cp /mnt/kernel/boot /mnt/boot || exit 1
	rm -r /mnt/kernel || exit 1
fi
if test $from = d
then
	# The new system gets its packages from the server.  pkg asks for
	# its list again once the old one is gone.
	rm -rf /mnt/distrib /mnt/var/db/pkg/servers /mnt/var/db/pkg/lists/* ||
	    exit 1
	if test -f /etc/pkg.conf
	then
		cp /etc/pkg.conf /mnt/etc/pkg.conf || exit 1
	else
		rm -f /mnt/etc/pkg.conf
	fi
fi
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
if test $from = d
then
	echo "account for yourself."
else
	echo "account for yourself, and \`pkg search' to list more software."
fi

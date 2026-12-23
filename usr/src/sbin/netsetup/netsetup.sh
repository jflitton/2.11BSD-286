#!/bin/sh
#
# netsetup [ -f from ] [ -h ] [ root ]
#
# Set this machine's name and network address.  It asks for each, with
# the value it has now in brackets, and writes them to /etc/rc.conf,
# /etc/hosts and /etc/resolv.conf, with the Ethernet card the system
# found.  /etc/netstart uses them when the
# system starts.  root is the top of the system to set, / if not given.
# It asks first whether the network's DHCP server, most often its
# router, is to give the address.  If so it asks for no addresses and
# writes address=dhcp, for which /etc/netstart runs dhclient.
# Last it asks whether the system is to set the clock from the Internet
# each time it starts, and writes ntpdate=YES or NO, for /etc/rc.
# With -f, it asks nothing and copies the settings of the system at
# from: the install diskette's install uses it.
# With -h, it asks for the hostname alone and leaves the rest as it is.
# install uses that when it installs from diskettes: the system then has
# a name and no address, until someone runs netsetup.
#
PATH=/bin:/sbin:/usr/bin
export PATH
from=
ask="hostname dhcp address netmask gateway nameserver ntpdate"
put="hostname interface address netmask gateway ntpdate"
if test "$1" = -f
then
	from=$2
	shift
	shift
fi
if test "$1" = -h
then
	ask=hostname
	put=hostname
	shift
fi
root=${1-/}
case "$root" in
*/)	;;
*)	root=$root/ ;;
esac
if test ! -d ${root}etc
then
	echo "netsetup: ${root}etc is not a directory" >&2
	exit 1
fi
# The edits are made in root's /tmp.  The install diskette's own /tmp
# has too little room for rc.conf: sed wrote part of it, and said
# nothing.
t=/tmp/ns$$
if test -d ${root}tmp
then
	t=${root}tmp/ns$$
fi

# The settings now, from root's files, or from's.
get=$root
if test -n "$from"
then
	get=$from/
fi
hostname=
address=
netmask=
gateway=
nameserver=
ntpdate=
if test -f ${get}etc/rc.conf
then
	ntpdate=`sed -n 's/^ntpdate=//p' ${get}etc/rc.conf`
	hostname=`sed -n 's/^hostname=//p' ${get}etc/rc.conf`
	address=`sed -n 's/^address=//p' ${get}etc/rc.conf`
	netmask=`sed -n 's/^netmask=//p' ${get}etc/rc.conf`
	gateway=`sed -n 's/^gateway=//p' ${get}etc/rc.conf`
fi
if test -f ${get}etc/resolv.conf
then
	nameserver=`sed -n 's/^nameserver[ 	]*//p' ${get}etc/resolv.conf | sed 1q`
fi
oldaddress=
oldhostname=
if test -f ${root}etc/rc.conf
then
	oldaddress=`sed -n 's/^address=//p' ${root}etc/rc.conf`
	oldhostname=`sed -n 's/^hostname=//p' ${root}etc/rc.conf`
fi
# DHCP is the answer offered until an address has been typed.
dhcp=n
case "$address" in
dhcp)	dhcp=y
	address= ;;
"")	if test -n "$from"
	then
		# No address: the machine is on no network.
		put="hostname interface"
	elif test "$ask" != hostname
	then
		dhcp=y
	fi ;;
esac
# The clock is set from the Internet unless the answer has been no.
# With -f, a system that has no answer is given none.
case "$ntpdate" in
YES)	ntpdate=y ;;
NO)	ntpdate=n ;;
*)	ntpdate=
	if test -z "$from"
	then
		ntpdate=y
	fi ;;
esac
if test -z "$hostname"
then
	hostname=pc286
fi
if test -z "$netmask"
then
	netmask=255.255.255.0
fi

# The Ethernet card: the first the system found, in the order it looks
# for them.
interface=
for i in ep0 ec0 ne0
do
	if ifconfig $i > /dev/null 2>&1
	then
		interface=$i
		break
	fi
done
if test -z "$interface" && expr "$put" : '.*address' > /dev/null
then
	echo "netsetup: no Ethernet card found" >&2
fi

if test -z "$from"
then
	for q in $ask
	do
		# The DHCP server gives the addresses.
		if test $dhcp = y
		then
			case $q in
			address|netmask|gateway|nameserver)	continue ;;
			esac
		fi
		case $q in
		hostname)	p="Hostname" ;;
		dhcp)		p="Get the address by DHCP (y or n)" ;;
		address)	p="IP address" ;;
		netmask)	p="Netmask" ;;
		gateway)	p="Default router"
				# Most often the network's first address.
				if test -z "$gateway"
				then
					gateway=`expr "$address" : '\(.*\)\.'`.1
				fi
				# Never this machine's own address.
				if test "$gateway" = "$address"
				then
					gateway=
				fi ;;
		nameserver)	p="Name server (DNS)"
				if test -z "$nameserver"
				then
					nameserver=$gateway
				fi ;;
		ntpdate)	p="Set the clock from the Internet at start-up (y or n)" ;;
		esac
		while :
		do
			eval v=\$$q
			if test -n "$v"
			then
				echo -n "$p [$v]: "
			else
				echo -n "$p: "
			fi
			read a || exit 1
			if test -n "$a"
			then
				v=$a
			fi
			case $q in
			hostname)
				if expr "$v" : '[A-Za-z0-9][-A-Za-z0-9.]*$' > /dev/null
				then
					break
				fi
				echo "Please use only letters, digits, - and . in the hostname." ;;
			dhcp)
				case "$v" in
				y|yes|Y)	v=y; break ;;
				n|no|N)		v=n; break ;;
				esac
				echo "Please answer y if your router gives out addresses, or n to type one." ;;
			ntpdate)
				case "$v" in
				y|yes|Y)	v=y; break ;;
				n|no|N)		v=n; break ;;
				esac
				echo "Please answer y or n." ;;
			*)
				if expr "$v" : '[0-9][0-9]*\.[0-9][0-9]*\.[0-9][0-9]*\.[0-9][0-9]*$' > /dev/null
				then
					if test $q != gateway || test "$v" != "$address"
					then
						break
					fi
					echo "$v is this machine's own address.  Please type the router's."
				else
					echo "Please type four numbers with dots, such as 192.168.1.50."
				fi ;;
			esac
		done
		eval $q=\$v
	done
fi

if test $dhcp = y
then
	address=dhcp
fi
case "$ntpdate" in
y)	ntpdate=YES ;;
n)	ntpdate=NO ;;
esac

# rc.conf: each setting replaces its line, or its line commented out,
# or goes at the end.
f=${root}etc/rc.conf
if test ! -f $f
then
	cp /dev/null $f
fi
for k in $put
do
	eval v=\$$k
	if test -z "$v"
	then
		continue
	fi
	line=`sed -n "/^#* *$k=/p" $f`
	if test -n "$line"
	then
		sed "s/^#* *$k=.*/$k=$v/" $f > $t || exit 1
		if test "`sed -n '$=' $t`" != "`sed -n '$=' $f`"
		then
			echo "netsetup: can't write $t" >&2
			rm -f $t
			exit 1
		fi
		cp $t $f || exit 1
	else
		echo "$k=$v" >> $f
	fi
done

# hosts: one line for this machine, by its full name and its short one.
# With DHCP the line has 127.0.0.1 until dhclient has the address and
# puts it there.  With no address it has 127.0.0.1 too.  The line the
# machine had goes: the one with its old address, or the one with its old
# name if the address was or is now one of those, as the name is all that
# says whose it is.  localhost's own line always stays.
f=${root}etc/hosts
short=`expr "$hostname" : '\([^.]*\)'`
hostaddr=$address
case "$address" in
""|dhcp)	hostaddr=127.0.0.1 ;;
esac
if test -f $f
then
	sed -e "/^$address[ 	]/d" $f > $t || exit 1
	if test -n "$oldaddress"
	then
		sed -e "/^$oldaddress[ 	]/d" $t > $t.2 && mv $t.2 $t
	fi
	for n in $oldhostname $hostname
	do
		if test "$oldaddress" = dhcp || test -z "$oldaddress" ||
		    test $hostaddr = 127.0.0.1
		then
			sed -e '/[ 	]localhost/b' -e "/[ 	]$n[ 	]/d" \
			    -e "/[ 	]$n\$/d" $t > $t.2 && mv $t.2 $t
		fi
	done
else
	cp /dev/null $t
fi
if test "$short" = "$hostname"
then
	echo "$hostaddr	$hostname" >> $t
else
	echo "$hostaddr	$hostname	$short" >> $t
fi
cp $t $f || exit 1

# resolv.conf: the DNS server, and the domain the name is in, if any.
# With DHCP dhclient writes it, from what the DHCP server says.
if test $dhcp = n && expr "$put" : '.*address' > /dev/null
then
	f=${root}etc/resolv.conf
	if test -f $f
	then
		sed -e '/^nameserver/d' -e '/^domain/d' $f > $t || exit 1
	else
		cp /dev/null $t
	fi
	domain=`expr "$hostname" : '[^.]*\.\(.*\)'`
	if test -n "$domain"
	then
		echo "domain $domain" >> $t
	fi
	echo "nameserver $nameserver" >> $t
	cp $t $f || exit 1
fi
rm -f $t

if test -z "$from" && test "$root" = /
then
	if test $dhcp = y || test "$ask" = hostname
	then
		echo "Settings written to /etc/rc.conf and /etc/hosts."
	else
		echo "Settings written to /etc/rc.conf, /etc/hosts and /etc/resolv.conf."
	fi
	echo "Type \`reboot' to start the system again with the new settings."
fi
exit 0

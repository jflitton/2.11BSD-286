#!/bin/sh
#
# netsetup [ -f from ] [ root ]
#
# Set this machine's name and network address.  It asks for each, with
# the value it has now in brackets, and writes them to /etc/rc.conf,
# /etc/hosts and /etc/resolv.conf, with the Ethernet card the system
# found.  /etc/netstart uses them when the
# system starts.  root is the top of the system to set, / if not given.
# With -f, it asks nothing and copies the settings of the system at
# from: the install diskette's install uses it.
#
PATH=/bin:/sbin:/usr/bin
export PATH
from=
if test "$1" = -f
then
	from=$2
	shift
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
if test -f ${get}etc/rc.conf
then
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
if test -f ${root}etc/rc.conf
then
	oldaddress=`sed -n 's/^address=//p' ${root}etc/rc.conf`
fi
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
if test -z "$interface"
then
	echo "netsetup: no Ethernet card found" >&2
fi

if test -z "$from"
then
	for q in hostname address netmask gateway nameserver
	do
		case $q in
		hostname)	p="Hostname" ;;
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
				echo "netsetup: a hostname is letters, digits, - and ." ;;
			*)
				if expr "$v" : '[0-9][0-9]*\.[0-9][0-9]*\.[0-9][0-9]*\.[0-9][0-9]*$' > /dev/null
				then
					if test $q != gateway || test "$v" != "$address"
					then
						break
					fi
					echo "netsetup: $v is this machine's own address"
				else
					echo "netsetup: an IP address is four numbers with dots, such as 192.168.1.50"
				fi ;;
			esac
		done
		eval $q=\$v
	done
fi

# rc.conf: each setting replaces its line, or its line commented out,
# or goes at the end.
f=${root}etc/rc.conf
if test ! -f $f
then
	cp /dev/null $f
fi
for k in hostname interface address netmask gateway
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
f=${root}etc/hosts
short=`expr "$hostname" : '\([^.]*\)'`
if test -f $f
then
	sed -e "/^$address[ 	]/d" $f > $t || exit 1
	if test -n "$oldaddress"
	then
		sed -e "/^$oldaddress[ 	]/d" $t > $t.2 && mv $t.2 $t
	fi
else
	cp /dev/null $t
fi
if test "$short" = "$hostname"
then
	echo "$address	$hostname" >> $t
else
	echo "$address	$hostname	$short" >> $t
fi
cp $t $f || exit 1

# resolv.conf: the DNS server, and the domain the name is in, if any.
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
rm -f $t

if test -z "$from" && test "$root" = /
then
	echo "Written to /etc/rc.conf, /etc/hosts and /etc/resolv.conf."
	echo "They take effect when the system starts again: type \`reboot'."
fi
exit 0

#!/bin/sh
#
# partition disk [ srcsize ]
#
# Give a disk a label for the system: the root file system in partition
# a, swap in b, and, if asked for, a partition d for the sources.  It
# asks the sizes of swap and d, shows the partitions, and writes the
# label only when told to.  The root gets the rest of the disk.  What
# was on the disk is lost.  A srcsize other than 0 says that the
# sources will be installed.  d is then offered at srcsize MB, or at 40
# if that leaves the root less than 40 MB.  The sources must have 40
# MB: about 35, and room to work.  So d must be 40 MB or more, or, with
# no d, the root 80 MB or more.  docs/install.md has the steps around
# it.
#
PATH=/bin:/sbin:/usr/bin
export PATH
case "$1" in
wd[0-9]|sd[0-9])
	disk=$1 ;;
*)
	echo "usage: partition disk [srcsize], such as partition wd0" >&2
	exit 1 ;;
esac
l=/tmp/part$$
disklabel $disk > $l || exit 1

# The disk's size, or the size of the system's PC partition on it.
size=`sed -n 's/^sectors\/unit: *//p' $l`
if expr "$size" : '[0-9][0-9]*$' > /dev/null
then
	:
else
	echo "partition: disklabel does not give $disk's size" >&2
	rm -f $l
	exit 1
fi
echo "$disk: $size sectors, `expr $size / 2048` MB"

echo -n "Swap size in MB (1-32) [16]: "
read swap
case "$swap" in
"")	swap=16 ;;
esac
want=${2-0}
# The size of d to offer.  A swap size that is not a number is refused
# below.
defsrc=0
if test "$want" != 0
then
	for d in $want 40
	do
		left=`expr $size - \( "$swap" + $d \) \* 2048 2> /dev/null`
		if expr "$left" \< 81920 > /dev/null 2>&1
		then
			:
		else
			defsrc=$d
			break
		fi
	done
fi
echo -n "Size of /usr/src in MB (0 for none) [$defsrc]: "
read src
case "$src" in
"")	src=$defsrc ;;
esac
if expr "$swap" : '[0-9][0-9]*$' > /dev/null && expr "$src" : '[0-9][0-9]*$' > /dev/null
then
	:
else
	echo "partition: sizes are whole numbers of MB" >&2
	rm -f $l
	exit 1
fi
# The kernel uses no more than 65535 sectors of swap (init_main.c).
if expr $swap \< 1 > /dev/null || expr $swap \> 32 > /dev/null
then
	echo "partition: swap is 1 to 32 MB" >&2
	rm -f $l
	exit 1
fi
bs=`expr $swap \* 2048`
ds=`expr $src \* 2048`
as=`expr $size - $bs - $ds`
if expr $as \< 81920 > /dev/null
then
	echo "partition: that leaves the root less than 40 MB" >&2
	rm -f $l
	exit 1
fi
if test "$want" != 0
then
	if test $src = 0 && expr $as \< 163840 > /dev/null
	then
		echo "partition: with the sources, the root needs 80 MB" >&2
		rm -f $l
		exit 1
	elif test $src != 0 && expr $src \< 40 > /dev/null
	then
		echo "partition: the sources need a /usr/src of 40 MB" >&2
		rm -f $l
		exit 1
	fi
fi

echo ""
echo "  a  root        `expr $as / 2048` MB"
echo "  b  swap        $swap MB"
if test $src != 0
then
	echo "  d  sources     $src MB"
fi
echo "  c  whole disk  `expr $size / 2048` MB"
echo ""
echo -n "Write label to $disk?  ALL DATA ON $disk WILL BE LOST. [n] "
read ok
case "$ok" in
y|yes)	;;
*)	echo "$disk: not changed"
	rm -f $l
	exit 1 ;;
esac

sed '/partitions:/,$d' $l > $l.new || { rm -f $l $l.new; exit 1; }
# The new label: the old one's lines up to its partitions, then these.
n=`sed -n '/partitions:/=' $l`
last="  c: $size 0 unused 0 0"
n=`expr $n + 3`
if test $src != 0
then
	echo "4 partitions:" >> $l.new
else
	echo "3 partitions:" >> $l.new
fi
echo "  a: $as 0 2.11BSD 1024 1024" >> $l.new
echo "  b: $bs $as swap" >> $l.new
echo "$last" >> $l.new
if test $src != 0
then
	last="  d: $ds `expr $as + $bs` 2.11BSD 1024 1024"
	n=`expr $n + 1`
	echo "$last" >> $l.new
fi
# On the install diskette /tmp is short of room.  A label cut short
# must not be written.
if test "`sed -n '$=' $l.new`" != "$n" || test "`sed -n '$p' $l.new`" != "$last"
then
	echo "partition: can't write $l.new" >&2
	rm -f $l $l.new
	exit 1
fi
disklabel -W $disk && disklabel -R -r $disk $l.new && disklabel -N $disk
st=$?
rm -f $l $l.new
if test $st != 0
then
	echo "$disk: the label was not written" >&2
	exit 1
fi
echo "$disk: labeled"

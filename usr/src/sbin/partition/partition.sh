#!/bin/sh
#
# partition [ -w ] disk [ srcsize ]
#
# Give a disk a label for the system: the root file system in partition
# a, swap in b, and, if asked for, a partition d for the sources.  It
# asks the sizes of swap and d, asks again if they do not fit, shows the
# partitions, and writes the label only when told to.  The root gets the
# rest of the disk, and must have 18 MB: the system takes about 14.  It
# gets at most 2047 MB, as a file system must be smaller than 2 GB
# (newfs(8)).  What was on the disk is lost.  A srcsize other than 0
# says that the sources will be installed.  d is then offered at srcsize
# MB, or at 40 if that leaves the root less than 18 MB.  The sources must
# have 40 MB: about 35, and room to work.  So d must be 40 MB or more,
# or, with no d, the root 80 MB or more.  A disk under 59 MB has no room
# for them: partition says so and exits with 2.  docs/install.md has the
# steps around it.
#
# If the disk has a PC partition for the system (fdisk), the label
# divides that partition.  -w takes the whole disk all the same: the
# disk's partition table is emptied before the label is written, which
# makes the whole disk the system's.
#
PATH=/bin:/sbin:/usr/bin
export PATH
whole=
case "$1" in
-w)	whole=y
	shift ;;
esac
case "$1" in
wd[0-9]|sd[0-9])
	disk=$1 ;;
*)
	echo "usage: partition [-w] disk [srcsize]" >&2
	echo "where disk is a name such as wd0 or sd0" >&2
	exit 1 ;;
esac
want=${2-0}
l=/tmp/part$$
get='s/^sectors\/unit: *//p'

# The disk's partition table, as fdisk prints it: the lines of its
# partitions.  fdisk says so, and exits with 2, if the kernel still uses
# another table than the disk has, as it does until the system is
# restarted when the table was changed while the disk was in use.  The
# label would then go where the old table has the system's partition.
fdisk -l $disk > $l 2> $l.e
if test $? = 2
then
	cat $l.e >&2
	rm -f $l $l.e
	exit 1
fi
rows=`sed -n '/^  [1-4] /p' $l`
rm -f $l.e
# An entry's flag is 0 or 80, for which fdisk prints nothing or a star.
# A first sector that ends in 55 AA with anything else there is not a
# table: a DOS partition's first sector has text there.
case "$rows" in
*"   ? "*)
	rows= ;;
esac
disklabel $disk > $l || exit 1

# The size of the system's part of the disk: its PC partition, if the
# table gives it one, or the whole disk.  Then the size of the whole
# disk, which the device for the whole disk gives.  -w takes the whole
# disk.
size=`sed -n "$get" $l`
all=`disklabel /dev/r$disk 2> /dev/null | sed -n "$get"`
if test -n "$whole"
then
	size=$all
fi
if expr "$size" : '[0-9][0-9]*$' > /dev/null
then
	:
else
	echo "partition: $disk: size of the disk unknown" >&2
	rm -f $l
	exit 1
fi
echo "$disk: $size sectors, `expr $size / 2048` MB"

# Say so if the system takes the whole disk and the table has other
# systems' partitions.
if test "$size" = "$all"
then
	case "$rows" in
	*"  b9  "*)
		theirs=`echo "$rows" | sed '/  b9  /d'`
		none= ;;
	*)	theirs=$rows
		none=", but none for 2.11BSD (type 0xB9)" ;;
	esac
	if test -n "$theirs"
	then
		echo "This disk has other partitions$none."
		echo "2.11BSD will use the whole disk, and erase them."
	fi
fi

# Sizes in sectors.  expr does arithmetic on numbers of 0 or more
# only: none of these may go below 0.  The root's least, and the least
# disk: that root, 1 MB of swap, and a d of 40 MB if the sources are
# wanted.  Then the most swap, in MB, that leaves them that.
minroot=36864
if test "$want" != 0
then
	need=120832
else
	need=38912
fi
if expr $size \< $need > /dev/null
then
	if test "$want" != 0
	then
		echo "partition: $disk: too small for the source code, which needs a 59 MB disk" >&2
		rm -f $l
		exit 2
	fi
	echo "partition: $disk: too small for the system, which needs a 19 MB disk" >&2
	rm -f $l
	exit 1
fi
maxswap=`expr \( $size - $need \) / 2048 + 1`
defswap=16
if expr $maxswap \< 16 > /dev/null
then
	defswap=$maxswap
fi

echo "Swap is disk space that the system uses as extra memory."
while :
do
	echo -n "Swap size in MB (1-32) [$defswap]: "
	read swap || { rm -f $l; exit 1; }
	case "$swap" in
	"")	swap=$defswap ;;
	esac
	if expr "$swap" : '[0-9][0-9]*$' > /dev/null
	then
		:
	else
		echo "Please type a whole number." >&2
		continue
	fi
	# The kernel uses no more than 65535 sectors of swap (init_main.c).
	if expr $swap \< 1 > /dev/null || expr $swap \> 32 > /dev/null
	then
		echo "Please type a number from 1 to 32." >&2
		continue
	fi
	# The size of d to offer.
	defsrc=0
	if test "$want" != 0
	then
		for d in $want 40
		do
			if expr $size \>= `expr \( $swap + $d \) \* 2048 + $minroot` > /dev/null
			then
				defsrc=$d
				break
			fi
		done
	fi
	echo -n "Source code partition (/usr/src) size in MB (0 for none) [$defsrc]: "
	read src || { rm -f $l; exit 1; }
	case "$src" in
	"")	src=$defsrc ;;
	esac
	if expr "$src" : '[0-9][0-9]*$' > /dev/null
	then
		:
	else
		echo "Please type a whole number." >&2
		continue
	fi
	if expr $src \> 2047 > /dev/null
	then
		echo "Please type a number from 0 to 2047." >&2
		continue
	fi
	bs=`expr $swap \* 2048`
	ds=`expr $src \* 2048`
	if expr $size \< `expr $bs + $ds + $minroot` > /dev/null
	then
		echo "That leaves less than 18 MB for the root partition." >&2
		continue
	fi
	as=`expr $size - $bs - $ds`
	if expr $as \> 4192256 > /dev/null
	then
		as=4192256
	fi
	if test "$want" != 0
	then
		if test $src = 0 && expr $as \< 163840 > /dev/null
		then
			echo "With the source code on it, the root partition needs 80 MB." >&2
			continue
		elif test $src != 0 && expr $src \< 40 > /dev/null
		then
			echo "The source code needs a partition of at least 40 MB." >&2
			continue
		fi
	fi
	break
done

echo ""
echo "  a  root        `expr $as / 2048` MB"
echo "  b  swap        $swap MB"
if test $src != 0
then
	echo "  d  source code $src MB"
fi
echo "  c  whole disk  `expr $size / 2048` MB"
echo ""
left=`expr \( $size - $as - $bs - $ds \) / 2048`
if test $left != 0
then
	echo "A partition can be at most 2047 MB, so $left MB is not used."
	echo ""
fi
echo -n "Write label to $disk?  ALL DATA ON $disk WILL BE LOST. [n] "
read ok
case "$ok" in
y|yes)	;;
*)	echo "$disk: not changed"
	rm -f $l
	exit 1 ;;
esac

if test -n "$whole" && test -n "$rows"
then
	# Empty the partition table.  The kernel reads it again when
	# disklabel opens the disk, and then gives the size of the whole
	# disk.  If the disk is in use the kernel cannot, and fdisk says
	# that the system must be restarted.
	(echo o; echo w) | fdisk $disk > /dev/null 2> $l.e &&
	    disklabel $disk > $l
	if test $? != 0 || test "`sed -n "$get" $l`" != $size
	then
		sed -n '/^Re-read/,$p' $l.e >&2
		echo "partition: $disk: can't empty the partition table" >&2
		rm -f $l $l.e
		exit 1
	fi
	rm -f $l.e
fi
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
	echo "partition: $disk: label not written" >&2
	exit 1
fi
echo "$disk: labeled"

# The checks of tests/bigdisk (run.sh), run by root on the emulated
# system.  wd1 is the big disk.
PATH=/bin:/sbin:/usr/sbin:/usr/ucb:/usr/bin
export PATH
d=/usr/src
cd /tmp

echo "== other"
(echo; echo; echo n) | partition wd1
echo "status $?"
for i in $d/empty $d/dos /mdec/wduboot
do
	echo "== $i"
	dd if=$i of=/dev/rwd1a 2> /dev/null
	(echo; echo; echo n) | partition wd1 | sed -n '/whole disk/,$p'
done

echo "== root"
(echo; echo; echo y) | partition wd1
echo "status $?"

echo "== newfs"
newfs wd1a
mount /dev/wd1a /mnt
n=0
while test $n != 30
do
	n=`expr $n + 1`
	mkdir /mnt/d$n || break
done
echo "$n directories"
umount /dev/wd1a
fsck -n -f /dev/rwd1a

echo "== limit"
disklabel wd1 | sed '/^  a:/s/4192256/4194304/' > l
sed -n '/^  b:/s/.*/  b: 32768 4194304 swap/p' l > b
sed -e '/^  b:/d' -e '/^  a:/r b' l > l2
disklabel -R wd1 l2
newfs wd1a
echo "status $?"
newfs -s 4194302 wd1a
echo "status $?"
fsck -n -f /dev/rwd1a | sed '/^\*\* /d'
mkfs -s 2097152 /dev/rwd1a
echo "status $?"
(echo; echo 2048; echo; echo 40; echo n) | partition wd1 | sed -n '/2047/p'

echo "== ours"
dd if=$d/ours of=/dev/rwd1a 2> /dev/null
(echo; echo; echo n) | partition wd1
echo "status $?"
echo "== end"

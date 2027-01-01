# The checks of tests/fdisk (run.sh), run by root on the emulated
# system.  wd1 is the shared disk.  $d/sector.* are the first sectors
# the disk must have after each step, which run.sh made.
PATH=/bin:/sbin:/usr/sbin:/usr/ucb:/usr/bin
export PATH
d=/usr/src
cd /tmp

# Compare the disk's first sector with a file.
same="dd if=/dev/rwd1 count=1 2> /dev/null | cmp - $d/sector"
size="sed -n 's/^sectors\/unit: *//p'"

echo "== list"
fdisk -l wd1
echo "status $?"
fdisk -l wd0 | sed -n '/^ Nr/,$p'

echo "== new"
(echo n; echo 2; echo; echo; echo a; echo 1; echo a; echo 2; echo p; echo w) |
	fdisk wd1
echo "status $?"
eval "$same.new"; echo "first sector $?"
disklabel wd1 | eval "$size"
disklabel /dev/rwd1 | eval "$size"

echo "== bsd"
(echo; echo; echo; echo; echo wd1; echo; echo; echo; echo n) |
	sh $d/install.sh | sed -n '/^Hard disks/,$p'
echo "== whole"
(echo; echo; echo; echo; echo wd1; echo w; echo; echo; echo n) |
	sh $d/install.sh | sed -n '/^Use/,$p'
eval "$same.new"; echo "first sector $?"

echo "== label"
(echo; echo; echo y) | partition wd1 | sed -n '$p'
eval "$same.new"; echo "first sector $?"
(echo; echo; echo y) | partition -w wd1
echo "status $?"
eval "$same.empty"; echo "first sector $?"
fdisk -l wd1

echo "== edit"
(echo; echo; echo; echo; echo wd1; echo e; echo q; echo w; echo; echo; echo n) |
	sh $d/install.sh 2>&1 | sed -n '/^Use/,$p'

echo "== mbr"
(echo n; echo 1; echo; echo +100M; echo t; echo 1; echo l; echo a5
 echo t; echo 1; echo 0; echo t; echo 1; echo 5; echo a; echo 1
 echo u; echo p; echo n; echo 2; echo; echo +2048K; echo u; echo v
 echo x; echo p; echo r; echo w; echo y) | fdisk wd1
echo "status $?"
eval "$same.mbr"; echo "first sector $?"

echo "== blank"
dd if=/dev/zero of=/dev/rwd1 count=2 2> /dev/null
fdisk -l wd1
(echo n; echo 1; echo; echo; echo n; echo 2; echo w) | fdisk wd1
echo "status $?"
eval "$same.blank"; echo "first sector $?"

echo "== errors"
(echo n; echo 1; echo d; echo 3; echo t; echo 3; echo n; echo 5; echo 2
 echo z; echo q) | fdisk wd1
echo "status $?"
eval "$same.blank"; echo "first sector $?"
fdisk
fdisk -l wd7

echo "== device"
rm /dev/rwd1
fdisk -l wd1 > /dev/null
ls -lg /dev/rwd1 | sed 's/  */ /g' | sed 's/ [A-Z][a-z][a-z] .*//'
dd if=/dev/rwd1 of=/dev/null skip=1032190 2>&1 | sed -n 1p
dd if=/dev/wd1a of=/dev/null count=1 2>&1 | sed -n 1p

# What partition says before its first question.
said="sed -n '/^Swap is/q;p'"

echo "== geometry"
(echo x; echo h; echo 64; echo s; echo 32; echo r; echo d; echo 1
 echo n; echo 1; echo; echo; echo p
 echo x; echo c; echo 2000; echo r; echo d; echo 1
 echo n; echo 1; echo; echo; echo p; echo w) | fdisk wd1
echo "status $?"
disklabel wd1 | eval "$size"

echo "== warn"
dd if=$d/sector.new of=/dev/rwd1 count=1 2> /dev/null
dd if=$d/sector.new of=/dev/rwd1 seek=204624 count=1 2> /dev/null
partition wd1 < /dev/null 2>&1 | eval "$said"
partition -w wd1 < /dev/null 2>&1 | eval "$said"
dd if=$d/sector.dos of=/dev/rwd1 count=1 2> /dev/null
partition wd1 < /dev/null 2>&1 | eval "$said"

echo "== empty"
(echo; echo; echo y) | partition -w wd1 | sed -n '$p'
eval "$same.empty"; echo "first sector $?"

echo "== bootblock"
dd if=$d/sector.hdboot of=/dev/rwd1 count=1 2> /dev/null
(echo a; echo 1; echo w) | fdisk wd1 > /dev/null 2>&1
echo "status $?"
eval "$same.flag"; echo "first sector $?"
(echo o; echo w) | fdisk wd1 > /dev/null
eval "$same.hdboot"; echo "first sector $?"

echo "== entire"
sh $d/entire.sh wd1
dd if=/dev/zero of=/dev/rwd1 count=1 2> /dev/null
fdisk -l wd1
dd if=$d/sector.hdboot of=/dev/rwd1 count=1 2> /dev/null
(echo n; echo 1; echo; echo; echo w; echo y) | fdisk wd1 | sed -n '$p'
eval "$same.blank"; echo "first sector $?"
fdisk -l wd1 | sed -n '$p'

echo "== wide"
dd if=$d/sector.wide of=/dev/rwd1 count=1 2> /dev/null
(echo x; echo p; echo r; echo q) | fdisk wd1 | sed -n '/^Nr AF/p;/^ [12] /p'
(echo x; echo h; echo 1; echo s; echo 1; echo r; echo p; echo q) | fdisk wd1 |
	sed -n '/^Disk/p'

echo "== busy"
dd if=$d/sector.new of=/dev/rwd1 count=1 2> /dev/null
sleep 300 < /dev/rwd1a &
(echo a; echo 2; echo a; echo 1; echo w) | fdisk wd1 > /dev/null
echo "status $?"
(echo; echo; echo; echo; echo wd1; echo e; echo d; echo 2; echo n; echo 2
 echo; echo +100M; echo w) | sh $d/install.sh 2>&1 | sed -n '/^Use/,$p'
fdisk -l wd1 > /dev/null
echo "status $?"
partition wd1 < /dev/null
echo "status $?"
(echo; echo; echo; echo; echo wd1; echo; echo; echo; echo n) |
	sh $d/install.sh 2>&1 | sed -n '/^Hard disks/,$p'
kill $!
wait
fdisk -l wd1 > /dev/null
echo "status $?"
disklabel wd1 | eval "$size"
echo "== end"

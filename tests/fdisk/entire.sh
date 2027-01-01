# sh entire.sh DISK: check fdisk and install on a disk that is all
# 2.11BSD's, with a label and an empty partition table.  Nothing may be
# written to DISK.  tests/fdisk/run.sh runs this on an IDE disk and on
# the SCSI disk that the system started from.
d=/usr/src
dd if=/dev/r$1 of=/tmp/was count=2 2> /dev/null
fdisk -l $1
echo "status $?"
# An answer of n, and then of only Enter, goes back to fdisk's prompt.
(echo; echo; echo; echo; echo $1; echo e; echo n; echo 1; echo; echo; echo w
 echo n; echo x; echo w; echo; echo r; echo d; echo 1; echo p; echo q
 echo w; echo; echo; echo n) |
	sh $d/install.sh 2>&1 | sed -n '/^Use/,$p'
dd if=/dev/r$1 count=2 2> /dev/null | cmp - /tmp/was; echo "disk $?"
rm /tmp/was

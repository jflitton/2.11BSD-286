#!/bin/sh
# Test that the system can make diskettes, including boot diskettes, as
# 2.11BSD makes an RX02 (rx(4), rxformat(8)), and an MS-DOS diskette
# with mtools.  The test boots the machine five times.
#
# The first boot is from the emulated hard disk, disk.img, with a
# never-formatted 1.44 MB diskette in the second diskette drive, a 3.5
# inch drive.  The system makes that diskette a boot diskette with its
# own programs:
#
#	format the diskette (flformat);
#	make a file system on it (newfs, which learns the diskette's
#	    type from the driver's label), copy /boot and /unix to the
#	    file system, and check it (fsck);
#	write the boot block to the diskette (dd).
#
# The diskette's file system must check clean (tools/fsck.py).  The
# diskette must begin with the boot block, and its /boot and /unix must
# be identical to the root's.  Every sector must have been formatted:
# none may still hold the 0xA5 bytes the test filled it with.
#
# The second boot is from the 1.44 MB diskette.  The BIOS finds nothing
# to start on the hard disk.  At /boot's prompt the test types
# wd(0,3)unix: the root is partition d of the hard disk, which holds a
# second copy of the root.  The system must come up with that root, and
# with its swap area on partition b.  The system then makes a 1.2 MB
# boot diskette in a 5.25 inch drive, in the same way as the first boot
# made the 1.44 MB one.
#
# The third boot is from the 1.2 MB diskette, with /boot's default
# root, wd(0,0), which is partition a.  The system formats a 720K double
# density diskette in a 3.5 inch drive.  The diskette driver must find
# that this diskette is not a 1.44 MB one.  The system writes the kernel
# and the boot programs to the 720K diskette with tar and reads them
# back unchanged.  Then it makes a file system on the 720K diskette and
# puts a file there.
#
# The fourth boot is from the 1.44 MB diskette again, with /boot's
# default root, and with a 5.25 inch 360K drive as the second drive,
# which the CMOS memory gives type 1.  The PS/2's BIOS takes only 3.5
# inch drives: it stops with error 162 until F1 is pressed.  The driver
# reads the drive's type from the CMOS memory itself, and must report the
# drive as 360K; it used to refuse to open it.  The system formats a 360K
# diskette, which has 40 cylinders, makes a file system on it and puts a
# file there.  The file system must check clean, and every sector must
# have been formatted.
#
# The fifth boot is the fourth again, with a second 360K diskette.  The
# system formats it, and mtools makes it an MS-DOS diskette (mformat,
# with no geometry given, so it must take the driver's) and copies a
# file to it (mcopy), then reads the file back (mread).  Then root
# tries to mount the MS-DOS diskette.  It holds no file system of the
# system's, so mount must refuse it, and the diskette's first 8K, where
# its FATs are, must be as it was: mount used to take any diskette, and
# write its second kilobyte back changed.  Read on the
# host as MS-DOS would, the diskette's boot sector must describe a 360K
# diskette, and its root directory must hold the file.
#
# TOOLS, TOOLS_KERNEL, TOOLS_PROGRAMS and TOOLS_BOOT are as in
# tests/system (tests/harness/system.sh).
#
# Run from the top of the repository after `. tools/env.sh`.
set -e
if [ "$EMU" = qemu ]; then
    echo "tests/floppy needs 86Box: the kernel is for a 286" >&2
    exit 2
fi
top=$(cd "$(dirname "$0")/../.." && pwd)
. "$top/tests/harness/system.sh"
name=floppy$case
out=$top/obj/tests/$name
mkdir -p "$out"
buildsys

cd "$out"
cp "$top/obj/root/root.fs" root.fs
rm -rf fs
mkdir fs

# make.sh makes a boot diskette in the second diskette drive, fl1.  Its
# first argument is the diskette's size in kilobytes, which newfs must
# report.  Its second argument is given only when the system was started
# from a diskette: the device of that diskette, fl0.  make.sh then
# checks that the kernel on that diskette is identical to /unix.
# more.sh does the third boot's work on the 720K diskette, small.sh the
# fourth boot's on the 360K diskette, and dos.sh the fifth boot's on
# the MS-DOS diskette.  flformat's
# input is /dev/null because flformat asks before it formats when its
# input is a terminal.
cat > fs/make.sh <<'EOF'
PATH=/bin:/sbin:/usr/sbin:/usr/ucb:/usr/bin
export PATH
mkdir /tmp/f
if test $# = 2
then
	mount /dev/$2 /tmp/f || exit 1
	cmp /unix /tmp/f/unix || exit 1
	umount /tmp/f || exit 1
fi
flformat /dev/rfl1 < /dev/null || exit 1
newfs /dev/rfl1 > /tmp/newfs || exit 1
cat /tmp/newfs
grep " -s $1 /dev/rfl1" /tmp/newfs > /dev/null || exit 1
mount /dev/fl1 /tmp/f || exit 1
cp /boot /unix /tmp/f || exit 1
umount /tmp/f || exit 1
dd if=/mdec/fluboot of=/dev/rfl1 count=1 || exit 1
fsck -y /dev/rfl1
EOF
cat > fs/more.sh <<'EOF'
PATH=/bin:/sbin:/usr/sbin:/usr/ucb:/usr/bin
export PATH
mkdir /tmp/f /tmp/x
mount /dev/fl0 /tmp/f || exit 1
cmp /unix /tmp/f/unix || exit 1
umount /tmp/f || exit 1
flformat -f 720 /dev/rfl1 < /dev/null || exit 1
(cd / && tar cf /dev/rfl1 unix boot mdec) || exit 1
(cd /tmp/x && tar xpf /dev/rfl1) || exit 1
for f in unix boot mdec/wduboot mdec/fluboot
do
	cmp /$f /tmp/x/$f || exit 1
done
newfs /dev/rfl1 > /tmp/newfs || exit 1
cat /tmp/newfs
grep " -s 720 /dev/rfl1" /tmp/newfs > /dev/null || exit 1
mount /dev/fl1 /tmp/f || exit 1
cp /etc/services /tmp/f || exit 1
umount /tmp/f || exit 1
fsck -y /dev/rfl1
EOF
cat > fs/small.sh <<'EOF'
PATH=/bin:/sbin:/usr/sbin:/usr/ucb:/usr/bin
export PATH
mkdir /tmp/f
flformat -f 360 /dev/rfl1 < /dev/null || exit 1
newfs /dev/rfl1 > /tmp/newfs || exit 1
cat /tmp/newfs
grep " -s 360 /dev/rfl1" /tmp/newfs > /dev/null || exit 1
mount /dev/fl1 /tmp/f || exit 1
cp /etc/services /tmp/f || exit 1
umount /tmp/f || exit 1
fsck -y /dev/rfl1
EOF
cat > fs/dos.sh <<'EOF'
PATH=/bin:/sbin:/usr/sbin:/usr/ucb:/usr/bin:/usr/local
export PATH
flformat -f 360 /dev/rfl1 < /dev/null || exit 1
mformat b: || exit 1
mcopy /mnt/words.txt b:words.txt || exit 1
mdir b:
mread b:words.txt /tmp/words || exit 1
cmp /mnt/words.txt /tmp/words || exit 1
mkdir /tmp/f
dd if=/dev/rfl1 of=/tmp/before bs=1k count=8 2> /dev/null || exit 1
if mount /dev/fl1 /tmp/f
then
	umount /tmp/f
	echo "floppy: mount took the MS-DOS diskette"
	exit 1
fi
dd if=/dev/rfl1 of=/tmp/after bs=1k count=8 2> /dev/null || exit 1
if cmp /tmp/before /tmp/after
then
	:
else
	echo "floppy: mount wrote to the MS-DOS diskette"
	exit 1
fi
EOF
# words.txt is several clusters long, so that the file's cluster chain
# in the FAT is checked too.
python3 -I -c 'import sys
open(sys.argv[1], "w").write("".join("line %d of words.txt\n" % i
    for i in range(300)))' fs/words.txt
{
    echo "f /make.sh 644 fs/make.sh"
    echo "f /more.sh 644 fs/more.sh"
    echo "f /small.sh 644 fs/small.sh"
    echo "f /dos.sh 644 fs/dos.sh"
    echo "f /words.txt 644 fs/words.txt"
} > want.proto
python3 -I "$top/tools/mkfs.py" want.proto want.fs >/dev/null

# The emulated hard disk, disk.img, with no partition table, and the
# five diskettes: high.img (1.44 MB), five.img (1.2 MB), double.img
# (720K), and small.img and dos.img (360K).  Partition a of the hard disk is the root for the first and
# third boots.  Partition d is a second copy of the root, for the second
# boot.  The hard disk is 81 MB, to hold both copies.  Every byte of
# each diskette is 0xA5, which is neither what formatting writes nor
# anything a file system contains.
shape=977,10,17
geometry=$(python3 -I "$top/tools/mkdisk.py" -g $shape \
    -b "$stand/hdboot.bin" disk.img a=root.fs b=swap:8000 d=root.fs \
    e=want.fs | tail -1)
blank() {
    python3 -I -c 'import sys
open(sys.argv[1], "wb").write(b"\xa5" * int(sys.argv[2]))' "$1" "$2"
}
blank high.img 1474560
blank five.img 1228800
blank double.img 737280
blank small.img 368640
blank dos.img 368640

# The first boot: from disk.img, with high.img in the second diskette
# drive.
TIMEOUT=${TIMEOUT:-3600} python3 -I "$top/tests/harness/runtest.py" \
    --hd disk.img,$geometry,xtide --fdb high.img --until halting \
    --type "login: " "root" \
    --type "# " 'mount /dev/wd0e /mnt; sh /mnt/make.sh 1440 > /tmp/out 2>&1; echo "floppy: ma""de $?"' \
    --type "floppy: made" 'sed "s/^#/:/" /tmp/out; umount /mnt; echo "@ex""it 00"; shutdown -h now going down' \
    --boot $name

if ! grep -q "^floppy: made 0" "$out/serial.txt"; then
    echo "$name: the first boot did not make the 1.44 MB diskette" >&2
    exit 1
fi
python3 -I "$top/tools/fsck.py" -l root.fs | grep '^/boot \|^/unix ' |
    awk '{ print $1, $5, $6 }' > boot.want
# sectors IMAGE prints two counts: the sectors of IMAGE that still hold
# only 0xA5, as the test filled them, and the sectors that hold only
# 0xF6, which formatting writes.
sectors() {
    python3 -I -c 'import sys
d = open(sys.argv[1], "rb").read()
s = [d[i:i + 512] for i in range(0, len(d), 512)]
print(s.count(b"\xa5" * 512), s.count(b"\xf6" * 512))' "$1"
}
# check NAME checks the boot diskette NAME.img: its file system checks
# clean, it begins with the boot block, its /boot and /unix are
# identical to the root's, and every sector was formatted.
check() {
    python3 -I "$top/tools/fsck.py" $1.img
    if ! dd if=$1.img bs=512 count=1 2>/dev/null |
        cmp -s - "$stand/flboot.bin"; then
        echo "$name: $1.img does not begin with the boot block" >&2
        exit 1
    fi
    python3 -I "$top/tools/fsck.py" -l $1.img | grep '^/boot \|^/unix ' |
        awk '{ print $1, $5, $6 }' > $1.got
    if ! cmp -s boot.want $1.got; then
        echo "$name: $1.img's /boot and /unix differ from the root's" >&2
        exit 1
    fi
    set -- $1 $(sectors $1.img)
    if [ "$2" != 0 ] || [ "$3" -lt 1000 ]; then
        echo "$name: $1.img was not formatted: $2 sectors still hold" \
            "0xA5, and $3 hold formatting's 0xF6" >&2
        exit 1
    fi
}
check high

# The second boot: from the 1.44 MB diskette, with the hard disk's
# first sector cleared so the BIOS has nothing to start there.  Typing
# wd(0,3)unix checks two fixes.  The diskette has no label, so /boot must
# read the kernel file from the diskette's file system and pass
# partition d only to the kernel; it used to refuse any partition but a.
# The kernel must swap on partition b; it used to take the root's
# partition with its low bit set, which for d is d itself, and panic
# (swtyp).
dd if=/dev/zero of=disk.img bs=512 count=1 conv=notrunc 2>/dev/null
TIMEOUT=${TIMEOUT:-3600} python3 -I "$top/tests/harness/runtest.py" \
    --hd "$out/disk.img",$geometry,xtide --fda "$out/high.img" \
    --fdb "$out/five.img" --until halting \
    --type "Boot from" "wd(0,3)unix" \
    --type "login: " "root" \
    --type "# " 'mount /dev/wd0e /mnt; sh /mnt/make.sh 1200 fl0 > /tmp/out 2>&1; echo "floppy: fi""ve $?"' \
    --type "floppy: five" 'sed "s/^#/:/" /tmp/out; umount /mnt; echo "@ex""it 00"; shutdown -h now going down' \
    --boot $name-2
if ! grep -q "^floppy: five 0" "$top/obj/tests/$name-2/serial.txt"; then
    echo "$name: the second boot, from the 1.44 MB diskette, did not come" \
        "up, or did not make the 1.2 MB diskette" >&2
    exit 1
fi
# The second boot ran make.sh, which wrote /tmp/newfs on its root.
# Nothing else mounts partition d, so /tmp/newfs there shows that the
# second boot's root was partition d.
python3 -I "$top/tools/fsck.py" -p d disk.img
if ! python3 -I "$top/tools/fsck.py" -p d -l disk.img |
    grep -q '^/tmp/newfs f '; then
    echo "$name: the second boot, from the 1.44 MB diskette, did not have" \
        "its root on partition d" >&2
    exit 1
fi
check five

# The third boot: from the 1.2 MB diskette the second boot made, with
# /boot's default root, wd(0,0).
TIMEOUT=${TIMEOUT:-1800} python3 -I "$top/tests/harness/runtest.py" \
    --hd "$out/disk.img",$geometry,xtide --fda "$out/five.img" \
    --fdb "$out/double.img",1474560 --until halting \
    --type "login: " "root" \
    --type "# " 'mount /dev/wd0e /mnt; sh /mnt/more.sh > /tmp/out 2>&1; echo "floppy: mo""re $?"' \
    --type "floppy: more" 'sed "s/^#/:/" /tmp/out; umount /mnt; echo "@ex""it 00"; shutdown -h now going down' \
    --boot $name-3
if ! grep -q "^floppy: more 0" "$top/obj/tests/$name-3/serial.txt"; then
    echo "$name: the third boot, from the 1.2 MB diskette, did not come" \
        "up, or more.sh failed on the 720K diskette" >&2
    exit 1
fi
python3 -I "$top/tools/fsck.py" double.img
if ! python3 -I "$top/tools/fsck.py" -l double.img | grep -q '^/services f '; then
    echo "$name: the 720K diskette's file system lacks /services, the" \
        "file the third boot put there" >&2
    exit 1
fi
set -- $(sectors double.img)
if [ "$1" != 0 ]; then
    echo "$name: double.img was not formatted: $1 sectors still hold" \
        "0xA5" >&2
    exit 1
fi

# The fourth boot: from the 1.44 MB diskette, with /boot's default
# root, and the 360K diskette in a 360K drive.
TIMEOUT=${TIMEOUT:-1800} python3 -I "$top/tests/harness/runtest.py" \
    --hd "$out/disk.img",$geometry,xtide --fda "$out/high.img" \
    --fdb "$out/small.img" --until halting \
    --key "*162" "{F1}" \
    --type "login: " "root" \
    --type "# " 'mount /dev/wd0e /mnt; sh /mnt/small.sh > /tmp/out 2>&1; echo "floppy: sma""ll $?"' \
    --type "floppy: small" 'sed "s/^#/:/" /tmp/out; umount /mnt; echo "@ex""it 00"; shutdown -h now going down' \
    --boot $name-4
if ! grep -q "^floppy: small 0" "$top/obj/tests/$name-4/serial.txt"; then
    echo "$name: the fourth boot, from the 1.44 MB diskette, did not come" \
        "up, or small.sh failed on the 360K diskette" >&2
    exit 1
fi
if ! grep -q "^fl1: 360K" "$top/obj/tests/$name-4/serial.txt"; then
    echo "$name: the driver did not report the second drive as 360K" >&2
    exit 1
fi
python3 -I "$top/tools/fsck.py" small.img
if ! python3 -I "$top/tools/fsck.py" -l small.img | grep -q '^/services f '; then
    echo "$name: the 360K diskette's file system lacks /services, the" \
        "file the fourth boot put there" >&2
    exit 1
fi
set -- $(sectors small.img)
if [ "$1" != 0 ]; then
    echo "$name: small.img was not formatted: $1 sectors still hold" \
        "0xA5" >&2
    exit 1
fi

# The fifth boot: as the fourth, with dos.img in the 360K drive.
TIMEOUT=${TIMEOUT:-1800} python3 -I "$top/tests/harness/runtest.py" \
    --hd "$out/disk.img",$geometry,xtide --fda "$out/high.img" \
    --fdb "$out/dos.img" --until halting \
    --key "*162" "{F1}" \
    --type "login: " "root" \
    --type "# " 'mount /dev/wd0e /mnt; sh /mnt/dos.sh > /tmp/out 2>&1; echo "floppy: d""os $?"' \
    --type "floppy: dos" 'sed "s/^#/:/" /tmp/out; umount /mnt; echo "@ex""it 00"; shutdown -h now going down' \
    --boot $name-5
if grep "^floppy: mount " "$top/obj/tests/$name-5/serial.txt" >&2; then
    echo "$name: in the fifth boot, mount did not refuse a diskette that" \
        "holds no file system" >&2
    exit 1
fi
if ! grep -q "^floppy: dos 0" "$top/obj/tests/$name-5/serial.txt"; then
    echo "$name: the fifth boot, from the 1.44 MB diskette, did not come" \
        "up, or dos.sh failed on the 360K MS-DOS diskette" >&2
    exit 1
fi
# Read the MS-DOS diskette using the layout in its boot sector, which
# must be MS-DOS's for a 360K diskette: 2 sectors a cluster, 112 root
# directory entries, 720 sectors, media byte 0xFD, a FAT of 2 sectors, 9
# sectors a track and 2 heads.  The root directory must have WORDS.TXT,
# and the file's cluster chain in the first FAT must hold words.txt.
python3 -I - dos.img fs/words.txt <<'EOF2'
import struct, sys
d = open(sys.argv[1], "rb").read()
bpb = struct.unpack_from("<HBHBHHBHHH", d, 11)
if bpb != (512, 2, 1, 2, 112, 720, 0xFD, 2, 9, 2):
    sys.exit("floppy: dos.img's boot sector is not a 360K diskette's: %s"
             % (bpb,))
bps, spc, rsv, nfat, nroot, tot, media, spf = bpb[:8]
root = (rsv + nfat * spf) * bps
data = root + nroot * 32
fat = d[rsv * bps:(rsv + spf) * bps]
for i in range(nroot):
    e = d[root + 32 * i:root + 32 * i + 32]
    if e[:11] == b"WORDS   TXT":
        c, size = struct.unpack_from("<HI", e, 26)
        got = b""
        while 2 <= c < 0xff8:
            got += d[data + (c - 2) * spc * bps:data + (c - 1) * spc * bps]
            v = struct.unpack_from("<H", fat, c * 3 // 2)[0]
            c = v >> 4 if c & 1 else v & 0xfff
        if got[:size] == open(sys.argv[2], "rb").read():
            sys.exit(0)
sys.exit("floppy: dos.img has not WORDS.TXT as mtools wrote it")
EOF2

python3 -I "$top/tools/fsck.py" high.img
python3 -I "$top/tools/fsck.py" five.img
echo "$name: the system formatted 1.44 MB and 1.2 MB boot diskettes and" \
    "started from each, formatted a 720K diskette and used it with tar" \
    "and as a file system, formatted a 360K diskette and used it as a" \
    "file system, and made a 360K MS-DOS diskette with mtools"

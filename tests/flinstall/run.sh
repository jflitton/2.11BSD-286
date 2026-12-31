#!/bin/sh
# Test that a machine with an empty hard disk and no network card can be
# installed from diskettes alone.  The test boots the machine three times.
#
# The first boot is from the emulated hard disk disk.img, with a blank
# diskette, mini.img, in the second diskette drive.  The system makes
# mini.img the install diskette, as in tests/netinstall.
#
# The test then makes the packages on the host, as tests/netinstall does,
# and the base diskettes from them (tools/pkg-diskettes.py), signed with a
# key made for the test.
#
# The second boot is from mini.img.  The machine has no network card.  Its
# hard disk, new.img, is one that another system has part of: the disk's
# partition table gives that system the first 2.7 MB, flagged bootable,
# and the rest, 20 MB, is free.  20 MB is about the smallest that install
# takes.  So the packages of all the base diskettes and the system
# installed from them must fit there together.  In the miniroot's shell,
# the test puts the key in /etc/pkg.conf and runs install.  install must
# see that there is no card, and ask for the hostname and for no address.
# It must print the disk's partition table and offer the whole disk.  The
# test answers e, and in fdisk makes a 2.11BSD partition of the free
# space and moves the bootable flag to it.  install asks whether to
# install the C compiler and nroff.  The test answers N to nroff, which
# install must not take for an answer, and then n.  It answers yes
# to the compiler, or no with SIZE=1.2.  The last base diskette holds the
# compiler alone, so with no install must not ask for it.  As it asks for the
# base diskettes, the test changes the diskette in drive A.  Before the
# right ones it puts in each of these, which install must refuse, saying
# why, and then ask again:
#
#	the install diskette, which is still in the drive;
#	no diskette;
#	base diskette 2 when install asks for base diskette 1;
#	a copy of base diskette 2 with one sector that cannot be read, in
#	    the middle of a package.  It is an ImageDisk file, which can say
#	    that a sector's checksum is wrong;
#	base diskette 3 of another release.
#
# The checks after the second boot:
#
#	new.img's file system checks clean, and is marked clean, so the
#	    third boot does not check it;
#	new.img's first sector has the program it had, and a table with
#	    the other system's partition as it was but for the flag, and
#	    the 2.11BSD partition, flagged.  The 2.11BSD partition begins
#	    with the boot block.  Nothing before the 2.11BSD partition
#	    has changed;
#	everything on new.img is in the build's root too, with the same
#	    contents.  So the copies of the packages are gone from it;
#	/etc/pkg.conf is the miniroot's, so pkg uses its server again, and
#	    pkg has no package list;
#	/etc/rc.conf and /etc/hosts have the hostname, and the rest of
#	    /etc/rc.conf is the build's.
#
# The third boot is from new.img alone, so the first sector's program
# must start the boot block of the 2.11BSD partition.  The system must
# come up with the name given.  Root must log in with the password given.  pkg check must
# find every file of the base packages and mtools as installed.  pkg info
# must list those, and with the compiler cc and the two packages that cc
# needs, include and clibs, but not text, which has nroff.  The system must
# have the compiler, a header and a library, or none of them.  The name
# given and localhost must be found with no name server to ask.  Then the
# test puts an MS-DOS diskette that holds the package less, as LESS.PKG,
# in drive A, and adds less as docs/install.md says to, with mcopy and pkg
# add.
#
# SIZE=1.2 in the environment uses 1.2 MB diskettes in a 5.25 inch drive
# instead of 1.44 MB ones, and installs without the compiler.
#
# NETCARD=ne2k8 in the environment puts an NE2000 in the machine.  install
# must then ask where to install from, and the test answers diskettes.  The
# new system has a card and no address, and must start without waiting for
# a network.
#
# DISKETTES=PREFIX in the environment tests diskettes made already, whose
# names are PREFIXinstall-SIZE.img and PREFIXbaseN-SIZE.img, instead of
# making them, and there is no first boot.  tools/release.py tests a
# release's so.  If pkg does not trust the key that signed them, PKGKEY is
# the public key.
#
# obj/tests/flinstall-2/marks.txt has the time at which each of install's
# steps, and each package, began.
#
# TOOLS, TOOLS_KERNEL, TOOLS_PROGRAMS and TOOLS_BOOT are as in
# tests/system (tests/harness/system.sh).
#
# Run from the top of the repository after `. tools/env.sh`.
set -e
if [ "$EMU" = qemu ]; then
    echo "tests/flinstall needs 86Box: the kernel is for a 286" >&2
    exit 2
fi
size=${SIZE:-1.44}
case $size in
1.44) bytes=1474560 track=18 cc=y ;;
1.2) bytes=1228800 track=15 cc=n ;;
*) echo "tests/flinstall: SIZE is 1.44 or 1.2" >&2; exit 2 ;;
esac
top=$(cd "$(dirname "$0")/../.." && pwd)
. "$top/tests/harness/system.sh"
case $DISKETTES in
""|/*) ;;
*) DISKETTES=$PWD/$DISKETTES ;;
esac
name=flinstall$case
out=$top/obj/tests/$name
mkdir -p "$out"
buildsys
proto=$top/obj/build/root.proto
if [ "$TOOLS_PROGRAMS" = native ]; then
    proto=$top/obj/nbuild/root.proto
fi

cd "$out"
cp "$top/obj/root/root.fs" root.fs
rm -rf repo base key
mkdir -p repo
# Version 2, because a package may need a base- package of a 1.x version or
# later (NEEDS in pkg-base.py).
python3 -I "$top/tools/pkg-base.py" packages "$proto" 2 repo >/dev/null
if [ -n "$DISKETTES" ]; then
    install=${DISKETTES}install-$size.img
    base=${DISKETTES}base
    pub=$PKGKEY
else
    rm -rf fs
    mkdir fs
    cat > fs/make.sh <<'EOF'
PATH=/bin:/sbin:/usr/sbin:/usr/ucb:/usr/bin
export PATH
flformat /dev/rfl1 < /dev/null || exit 1
sh /tmp/w/buildmini fl1 || exit 1
EOF
    {
        echo "f /make.sh 644 fs/make.sh"
        echo "f /buildmini 755 $top/usr/src/sys/i286stand/buildmini"
        echo "f /install.sh 755 $top/usr/src/sys/i286stand/install.sh"
    } > want.proto
    python3 -I "$top/tools/mkfs.py" want.proto want.fs >/dev/null
    shape=977,5,17
    geometry=$(python3 -I "$top/tools/mkdisk.py" -g $shape \
        -b "$stand/hdboot.bin" disk.img a=root.fs b=swap:8000 e=want.fs | tail -1)
    # A diskette that was never formatted: every byte is 0xA5.
    python3 -I -c 'import sys
open("mini.img", "wb").write(b"\xa5" * int(sys.argv[1]))' $bytes

    # The first boot: from disk.img, making mini.img.
    TIMEOUT=${TIMEOUT:-3600} python3 -I "$top/tests/harness/runtest.py" \
        --hd disk.img,$geometry,xtide --fdb mini.img --until halting \
        --type "login: " "root" \
        --type "# " 'mkdir /tmp/w; mount /dev/wd0e /tmp/w; sh /tmp/w/make.sh > /tmp/out 2>&1; echo "flinstall: ma""de $?"' \
        --type "flinstall: made" 'sed "s/^#/:/" /tmp/out; umount /tmp/w; echo "@ex""it 00"; shutdown -h now going down' \
        --boot $name
    if ! grep -q "^flinstall: made 0" serial.txt; then
        echo "$name: the first boot did not make the install diskette" >&2
        exit 1
    fi
    install=$out/mini.img
    base=$out/base/base
    pub=$(python3 -I "$top/tools/pkg-repo.py" keygen key)
    python3 -I "$top/tools/pkg-self.py" package "$(dirname "$proto")/dest" \
        repo >/dev/null
    python3 -I "$top/tools/pkg-diskettes.py" 1 "$stand/flboot.bin" key base \
        repo/*.pkg
fi
python3 -I "$top/tools/fsck.py" "$install"
python3 -I "$top/tools/fsck.py" -x /miniroot "$install" > miniroot.fs
python3 -I "$top/tools/fsck.py" miniroot.fs

# The diskettes that install must refuse, and the MS-DOS diskette.
python3 -I - "$base" $size $track repo/less-*.pkg <<'EOF'
import re, struct, sys
base, size, track, less = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4]

def diskette(n):
    return open("%s%d-%s.img" % (base, n, size), "rb").read()

# other.img: base diskette 3 of another release.
data = diskette(3)
label = re.sub(rb"(?<=286 )\S+", b"0.1", data[512:1024].rstrip(b"\0"))
open("other.img", "wb").write(data[:512] + label.ljust(512, b"\0") + data[1024:])

# bad.imd: base diskette 2, with a sector in its middle that has a checksum
# that is wrong.  An ImageDisk file has, for each track: the data rate and
# encoding (3 is 500 kbps MFM), the cylinder, the head, the number of
# sectors and their size (2 is 512 bytes); each sector's number; then each
# sector's type and data.  Type 1 is a sector as it was read.  Type 6 is one
# that had an error, and is all one byte, which follows.
data = diskette(2)
bad = len(data) // 1024
assert any(data[bad * 512:bad * 512 + 512])
with open("bad.imd", "wb") as f:
    f.write(b"IMD 1.18: 01/01/2026 00:00:00\r\n\x1a")
    for t in range(len(data) // 512 // track):
        f.write(bytes([3, t // 2, t % 2, track, 2]) + bytes(range(1, track + 1)))
        for s in range(t * track, (t + 1) * track):
            f.write(b"\x06\0" if s == bad else b"\1" + data[s * 512:s * 512 + 512])

# dos.img: an MS-DOS diskette with one file, LESS.PKG.  After the boot
# sector come two copies of the table that chains the clusters of each file
# together, 12 bits for each cluster, then the root directory, then the
# clusters, numbered from 2.
fat, root, cluster, media = {18: (9, 224, 1, 0xF0), 15: (7, 224, 1, 0xF9)}[track]
total = len(data) // 512
boot = struct.pack("<3s8sHBHBHHBHHHLL", b"\xeb\x3c\x90", b"MSDOS5.0", 512, cluster,
                   1, 2, root, total, media, fat, track, 2, 0, 0)
boot += b"\0\0\x29" + struct.pack("<L", 0x286) + b"NO NAME    FAT12   "
body = open(less, "rb").read()
count = (len(body) + 511) // 512
chain = [0xF00 | media, 0xFFF] + [n + 3 for n in range(count - 1)] + [0xFFF]
table = bytearray(fat * 512)
for n, v in enumerate(chain):
    at = n * 3 // 2
    v = v << 4 if n & 1 else v
    table[at] |= v & 0xFF
    table[at + 1] |= v >> 8
entry = struct.pack("<11sB10sHHHL", b"LESS    PKG", 0x20, b"", 0, 0x5C21, 2, len(body))
image = boot.ljust(510, b"\0") + b"\x55\xaa" + bytes(table) * 2 + \
    entry.ljust(root * 32, b"\0") + body
open("dos.img", "wb").write(image.ljust(total * 512, b"\0"))
EOF

# The second boot: from the install diskette, installing onto new.img.  As
# in tests/netinstall, the test types one command at the console keyboard to
# start a second shell on the serial port, and types the rest of the
# commands at the second shell.  new.img is a drive of 697 cylinders, 4
# heads and 17 sectors.  The other system has the first 82 cylinders, and
# its partition is full of its data.  The program in the first sector is
# mbr.bin, which starts the partition flagged bootable, as DOS's does.
# shared.want is what must be before the 2.11BSD partition after the
# install.  The test accepts the partitions install offers.
shape=697,4,17
ours=82
rm -f new.img
python3 -I - "$stand/mbr.bin" $shape $ours <<'EOF'
import struct, sys

cyls, heads, sects = (int(n) for n in sys.argv[2].split(","))
cyl = heads * sects
ours = int(sys.argv[3]) * cyl

def chs(n):
    """Sector N as an entry of the table stores it."""
    c, h, s = n // cyl, n // sects % heads, n % sects + 1
    return bytes([h, s | c >> 2 & 0xC0, c & 0xFF])

def entry(flag, kind, start, size):
    return (bytes([flag]) + chs(start) + bytes([kind]) + chs(start + size - 1) +
            struct.pack("<II", start, size))

code = open(sys.argv[1], "rb").read()[:446]
theirs = (b"The other system's data. " * 21)[:512] * (ours - sects)
was = code + entry(0x80, 6, sects, ours - sects) + bytes(48) + b"\x55\xaa"
now = (code + entry(0, 6, sects, ours - sects) +
       entry(0x80, 0xB9, ours, cyls * cyl - ours) + bytes(32) + b"\x55\xaa")
with open("new.img", "wb") as f:
    f.write(was + bytes(512 * (sects - 1)) + theirs)
    f.truncate(cyls * cyl * 512)
with open("shared.want", "wb") as f:
    f.write(now + bytes(512 * (sects - 1)) + theirs)
EOF
conf='rm -f /etc/pkg.conf'
if [ -n "$pub" ]; then
    conf="echo key $pub > /etc/pkg.conf"
fi
net=
where="^No Ethernet card found: installing from the base diskettes"
set -- --type "flinstall: conf" 'date; install; echo "flinstall: in""stall $?"; date'
if [ -n "$NETCARD" ]; then
    net="--net $NETCARD:300:3"
    where="^Install from the network or from diskettes (n or d)"
    set -- "$@" --type "(n or d)? [n] " "d"
fi
set -- "$@" \
    --type "Hostname [pc286]: " "attic286" \
    --type "(3 MB)? [y] " "$cc" \
    --type "(1 MB)? [y] " "N" \
    --type "(1 MB)? [y] " "n" \
    --type "[none] " "" \
    --type "[wd0] " "" \
    --type "MBR? [whole] " "e" \
    --type "(m for help): " "n" \
    --type "(1-4): " "2" \
    --type "default $((ours + 1))): " "" \
    --type "default ${shape%%,*}): " "" \
    --type "(m for help): " "a" \
    --type "(1-4): " "1" \
    --type "(m for help): " "a" \
    --type "(1-4): " "2" \
    --type "(m for help): " "w" \
    --type "[2]: " "" \
    --type "none) [0]: " "" \
    --type "LOST. [n] " "y"
prompt=" in drive A and press Enter: "
set -- "$@" \
    --type "diskette 1$prompt" "" \
    --diskette "diskette 1$prompt" none \
    --type "diskette 1$prompt" "" \
    --diskette "diskette 1$prompt" "${base}2-$size.img" \
    --type "diskette 1$prompt" "" \
    --diskette "diskette 1$prompt" "${base}1-$size.img" \
    --type "diskette 1$prompt" "" \
    --diskette "diskette 2$prompt" bad.imd \
    --type "diskette 2$prompt" "" \
    --diskette "diskette 2$prompt" "${base}2-$size.img" \
    --type "diskette 2$prompt" "" \
    --diskette "diskette 3$prompt" other.img \
    --type "diskette 3$prompt" ""
# The diskettes install must ask for: all of them, or without the compiler
# those before the compiler's, as each diskette's second sector says.
count=$(ls "$base"*-$size.img | wc -l | tr -d ' ')
system=$(dd if="${base}1-$size.img" bs=512 skip=1 count=1 2>/dev/null | tr -d '\0' |
    sed -n 's/.* of [0-9]*, \([0-9]*\) without the compiler$/\1/p')
if [ -z "$system" ] || [ "$system" -ge "$count" ]; then
    echo "$name: base diskette 1 does not say which diskettes hold the" \
        "compiler, or none does" >&2
    exit 1
fi
if [ $cc = n ]; then
    count=$system
fi
if [ $count -lt 3 ]; then
    echo "$name: the test needs three base diskettes or more" >&2
    exit 1
fi
n=3
while [ $n -le $count ]; do
    set -- "$@" --diskette "diskette $n$prompt" "$base$n-$size.img" \
        --type "diskette $n$prompt" ""
    n=$((n + 1))
done
TIMEOUT=${TIMEOUT:-10800} python3 -I "$top/tests/harness/runtest.py" \
    --hd "$out/new.img",$shape,xtide --fda "$install" \
    --until halting $net --mark "..." \
    --key "# " 'sh < /dev/tty00 > /dev/tty00 2>&1' \
    --type "# " "$conf; echo \"flinstall: con\"\"f \$?\"" \
    "$@" \
    --key "New password:" "Root286x" \
    --key "Retype new password:" "Root286x" \
    --type "flinstall: install" 'fsck -n -f /dev/rwd0a; echo "flinstall: ch""eck $?"' \
    --type "flinstall: check" 'echo "@ex""it 00"; sync; reboot -h' \
    --boot $name-2
serial=$top/obj/tests/$name-2/serial.txt
for step in "conf 0" "install 0" "check 0"; do
    if ! grep -q "^flinstall: $step" "$serial"; then
        echo "$name: on the miniroot, the step that should print" \
            "\"flinstall: $step\" did not" >&2
        exit 1
    fi
done
# What install must say, in this order.
tr -d '\r' < "$serial" > said
echo "$where
^That is not a base diskette
^The diskette can't be read
^That is base diskette 2
^Copying base diskette 1 of $count
^Copying base diskette 2 of $count
^Base diskette 2 can't be read
^Copying base diskette 2 of $count
^That diskette is from release 0.1, and base diskette 1 is from
^Copying base diskette 3 of $count
^Copying base diskette $count of $count
^That was the last diskette
^Installation complete" | uniq > say.want
line=0
while read -r want; do
    at=$(sed "1,${line}d" said | grep -n "$want" | head -1 | cut -d: -f1)
    if [ -z "$at" ]; then
        if [ $count = 3 ] && [ "$want" = "^Copying base diskette 3 of 3" ]; then
            continue
        fi
        echo "$name: install did not say \"${want#^}\" where it should" >&2
        exit 1
    fi
    line=$((line + at))
done < say.want
if grep -q 'IP address\|DHCP\|source code (\|Install the kernel' said; then
    echo "$name: install asked something that needs a network" >&2
    exit 1
fi
if grep -q 'file system full' said; then
    echo "$name: a file system filled up during the install" >&2
    exit 1
fi
if grep -q '?  no$' said; then
    echo "$name: fsck -n found something to fix on new.img" >&2
    exit 1
fi
python3 -I "$top/tools/fsck.py" new.img
python3 -I - "$top/tools/fsck.py" new.img "$name" <<'EOF' || exit 1
import importlib.util, sys
spec = importlib.util.spec_from_file_location("fsck", sys.argv[1])
fsck = importlib.util.module_from_spec(spec)
spec.loader.exec_module(fsck)
if not fsck.Fs(fsck.partition(sys.argv[2], "a")).flags & 0x2000:
    sys.exit("%s: new.img's file system is not marked clean, so the "
             "third boot would check it" % sys.argv[3])
EOF
start=$((ours * 4 * 17))
if ! dd if=new.img bs=512 count=$start 2>/dev/null | cmp - shared.want; then
    echo "$name: new.img's partition table is not the one fdisk was told" \
        "to make, or the install changed the other system's part" >&2
    exit 1
fi
if ! dd if=new.img bs=512 skip=$start count=1 2>/dev/null |
    cmp -s - "$stand/hdboot.bin"; then
    echo "$name: new.img's 2.11BSD partition does not begin with the" \
        "boot block" >&2
    exit 1
fi
# Everything on new.img must be in the build's root, except pkg's records,
# and /etc/pkg.conf, which is checked below; and with the same contents,
# except the settings install wrote and the password files.
wrote='^/etc/rc\.conf \|^/etc/hosts \|^/etc/master\.passwd \|^/etc/passwd '
wrote="$wrote"'\|^/etc/passwd\.dir \|^/etc/passwd\.pag '
python3 -I "$top/tools/fsck.py" -l new.img > new.list
python3 -I "$top/tools/fsck.py" -l root.fs | sort > root.want
grep -v "$wrote"'\|^/var/db/pkg/\|^/etc/pkg\.conf ' new.list | sort > root.got
comm -13 root.want root.got > root.diff
if [ -s root.diff ]; then
    head -20 root.diff >&2
    echo "$name: the root on new.img has what the build's root has not:" \
        "$(wc -l < root.diff | tr -d ' ') lines of $out/root.diff" >&2
    exit 1
fi
if grep '^/var/db/pkg/servers \|^/var/db/pkg/lists/\|^/var/db/pkg/download/' new.list; then
    echo "$name: install left a package list or a package on new.img" >&2
    exit 1
fi
if [ -n "$pub" ]; then
    echo "key $pub" > conf.want
    python3 -I "$top/tools/fsck.py" -x /etc/pkg.conf new.img > conf.got
    if ! cmp conf.want conf.got; then
        echo "$name: new.img's /etc/pkg.conf is not the miniroot's" >&2
        exit 1
    fi
elif grep '^/etc/pkg\.conf ' new.list; then
    echo "$name: new.img has an /etc/pkg.conf" >&2
    exit 1
fi
python3 -I "$top/tools/fsck.py" -x /etc/hosts new.img > hosts
python3 -I "$top/tools/fsck.py" -x /etc/rc.conf new.img > rc.got
python3 -I "$top/tools/fsck.py" -x /etc/rc.conf root.fs |
    sed 's/^# hostname=.*/hostname=attic286/' > rc.want
if ! grep -q '^127\.0\.0\.1	attic286$' hosts || ! cmp rc.want rc.got; then
    diff rc.want rc.got | head >&2
    echo "$name: new.img's /etc/hosts or /etc/rc.conf is not the build's" \
        "with the name given" >&2
    exit 1
fi
# The base- packages, pkg and mtools; and with the compiler cc, and the
# include and clibs that cc needs.  has is what the new system must find of
# them: the compiler, a header and a library, or none of the three.
npkg=$(($(ls repo/base-*.pkg | wc -l) + 2))
with="without the C compiler"
has="test ! -f /bin/cc && test ! -d /usr/include && test ! -f /lib/libc.a"
if [ $cc = y ]; then
    npkg=$((npkg + 3))
    with="with the C compiler"
    has="test -x /bin/cc && test -f /usr/include/stdio.h && test -f /lib/libc.a"
fi

# The third boot: from new.img alone.
TIMEOUT=${TIMEOUT:-1800} python3 -I "$top/tests/harness/runtest.py" \
    --hd "$out/new.img",$shape,xtide --fda none,$bytes \
    --until halting $net --mark "flinstall:" \
    --type "login: " "root" \
    --type "Password:" "Root286x" \
    --type "# " "pkg info | wc -l; $has; echo \"flinstall: comp\"\"iler \$?\"; test ! -f /usr/bin/nroff; echo \"flinstall: nr\"\"off \$?\"" \
    --type "flinstall: nroff" 'pkg check -a; echo "flinstall: ch""eck $?"' \
    --type "flinstall: check" 'ping -c 1 attic286 && ping -c 1 localhost; echo "flinstall: na""me $?"' \
    --diskette "flinstall: name" dos.img \
    --type "flinstall: name" 'mcopy a:less.pkg /tmp && pkg add /tmp/less.pkg && pkg check less; echo "flinstall: le""ss $?"' \
    --type "flinstall: less" 'echo "@ex""it 00"; shutdown -h now going down' \
    --boot $name-3
serial=$top/obj/tests/$name-3/serial.txt
tr -d '\r' < "$serial" > said
if ! grep -q "UNIX (attic286)" said || ! grep -q "^flinstall: check 0" said; then
    echo "$name: the third boot, from new.img, did not come up named" \
        "attic286, root did not log in with the password given, or pkg" \
        "check found a changed file" >&2
    exit 1
fi
if ! grep -q "^ *$npkg\$" said || ! grep -q "^flinstall: name 0" said; then
    echo "$name: pkg info does not list the $npkg packages installed, or" \
        "a name was not found" >&2
    exit 1
fi
if ! grep -q "^flinstall: compiler 0" said; then
    echo "$name: the system was not installed $with" >&2
    exit 1
fi
if ! grep -q "^flinstall: nroff 0" said; then
    echo "$name: nroff was installed, though the test answered no" >&2
    exit 1
fi
if ! grep -q "^flinstall: less 0" said; then
    echo "$name: the package less was not added from the MS-DOS diskette" >&2
    exit 1
fi
python3 -I "$top/tools/fsck.py" new.img
echo "$name: with no network, the machine installed $npkg packages," \
    "$with and without nroff," \
    "from the install diskette and $count base diskettes of $size MB into" \
    "a partition that fdisk made beside another system's on new.img;" \
    "new.img then booted, and took the package less from an MS-DOS diskette"

#!/bin/sh
# Test fdisk, the device for a whole disk that it works through, and
# the question install asks about a disk's PC partition table.
#
# The machine has two emulated hard disks.  The system boots from the
# first.  The second, dos.img, is a 504 MB disk whose table gives
# another system the first 100 MB, flagged bootable.  Its first sector
# has that system's program before the table.  As root, fdisk.sh runs
# these checks on it:
#
#	fdisk -l prints the table, in the geometry the BIOS has for the
#	    disk;
#	fdisk adds a 2.11BSD partition in the free space and moves the
#	    bootable flag to it, and the first sector keeps the other
#	    system's program.  The kernel then gives the new partition's
#	    size as the disk's, at once, and the device for the whole
#	    disk still gives the whole;
#	install prints the table and offers the 2.11BSD area, and
#	    partition then divides that area.  When the whole disk is
#	    chosen, partition divides the whole disk.  Neither changes
#	    the disk when the last answer is n;
#	partition labels the 2.11BSD partition without touching the
#	    table, and partition -w empties the table and labels the
#	    whole disk;
#	when install is told to edit a table and fdisk leaves no
#	    2.11BSD partition, install says so and asks again;
#	a table with no partitions gets the program of /mdec/mbr when
#	    fdisk writes it, and so does a first sector that is all
#	    zeros.  fdisk refuses to change a type to nothing or to an
#	    extended partition, counts in sectors when asked to, and
#	    finds no free sectors on a full disk;
#	fdisk refuses a partition that is defined already, and leaves
#	    the disk alone on q;
#	fdisk makes the file for the whole disk in /dev if there is
#	    none, as on a system installed before fdisk.  The whole
#	    disk ends at its last sector.
#	after the heads and sectors are changed, fdisk makes no
#	    partition past the end of the disk, nor after the cylinders
#	    are set too high.  The kernel would ignore such a partition
#	    and take the whole disk;
#	partition warns that other systems' partitions will be erased
#	    when it takes the whole disk and the table has some, with -w
#	    too.  It does not when it divides the 2.11BSD partition, even
#	    if that partition begins with what looks like a table;
#	partition -w empties a table that has only another system's
#	    partition;
#	on a disk that is all 2.11BSD's, fdisk keeps the boot block
#	    when it writes a table with no partitions;
#	on such a disk, fdisk and install say that 2.11BSD uses the
#	    entire disk.  fdisk asks before it writes a table that has
#	    partitions there, and writes nothing unless the answer is y
#	    (entire.sh);
#	the columns of fdisk's expert table stay apart for a partition
#	    of a 20 GB disk, and fdisk counts more than 65535 cylinders;
#	while a partition of the disk is in use, the kernel goes on
#	    using the table it read.  fdisk says nothing when only a
#	    flag changes.  When the 2.11BSD partition changes, fdisk
#	    says to reboot, and install stops.  fdisk -l, partition and
#	    install then say so and stop, until the partition is closed.
#
# Then a second machine starts from a SCSI disk that is all 2.11BSD's,
# and entire.sh runs on that disk.
#
# What the programs print must match `expected`, and `expected.scsi` for
# the second machine.
#
# TOOLS, TOOLS_KERNEL and TOOLS_PROGRAMS work as in tests/system
# (tests/harness/system.sh).
#
# Run from the top of the repository after `. tools/env.sh`.
set -e
if [ "$EMU" = qemu ]; then
    echo "tests/fdisk needs 86Box: the kernel is for a 286" >&2
    exit 2
fi
top=$(cd "$(dirname "$0")/../.." && pwd)
here=$top/tests/fdisk
. "$top/tests/harness/system.sh"
out=$top/obj/tests/fdisk$case
mkdir -p "$out"
buildsys
cd "$out"
cp "$top/obj/root/root.fs" root.fs

# dos.img, and the first sector it must have after each step of
# fdisk.sh:
#
#	new	the other system's partition, and a 2.11BSD partition in
#		the rest of the disk, flagged bootable
#	empty	no partitions, and still the other system's program
#	mbr	the program of mbr.bin, a partition of 100 MB with
#		another BSD's type, flagged bootable, and a 2.11BSD
#		partition of 4097 sectors after it
#	blank	the program of mbr.bin, and one 2.11BSD partition
#	dos	as dos.img begins: only the other system's partition
#	hdboot	the system's boot block, as on a disk that is all 2.11BSD's
#	flag	the boot block, with an empty first entry flagged bootable
#	wide	the table of a 20 GB disk: the other system has 2000 MB,
#		and 2.11BSD the rest
rm -f dos.img
rm -rf fs
mkdir fs
python3 -I - "$stand/mbr.bin" "$stand/hdboot.bin" <<'EOF2'
import struct, sys

CYLS, HEADS, SECTS = 1024, 16, 63
CYL = HEADS * SECTS

def chs(n):
    """Sector N as an entry of the table stores it."""
    c, h, s = min(n // CYL, 1023), n // SECTS % HEADS, n % SECTS + 1
    if n // CYL > 1023:
        h, s = HEADS - 1, SECTS
    return bytes([h, s | c >> 2 & 0xC0, c & 0xFF])

def sector(code, *parts):
    """A disk's first sector: CODE, then PARTS, each (flag, type,
    start, size) or None for an empty entry."""
    b = bytearray(code[:446].ljust(446, b"\0") + bytes(66))
    for i, p in enumerate(parts):
        if p:
            flag, kind, start, size = p
            b[446 + 16 * i:462 + 16 * i] = (bytes([flag]) + chs(start) +
                bytes([kind]) + chs(start + size - 1) +
                struct.pack("<II", start, size))
    b[510:] = b"\x55\xaa"
    return bytes(b)

theirs = b"\xfa\xeb\xfeAnother system's program"
mbr = open(sys.argv[1], "rb").read()
hdboot = open(sys.argv[2], "rb").read()
flag = bytearray(hdboot)
flag[446] = 0x80
dos = 203 * CYL - SECTS
for name, s in (
        ("new", sector(theirs, (0, 6, SECTS, dos),
                       (0x80, 0xB9, 203 * CYL, (CYLS - 203) * CYL))),
        ("empty", sector(theirs)),
        ("mbr", sector(mbr, (0x80, 0xA5, SECTS, 204 * CYL - SECTS),
                       (0, 0xB9, 204 * CYL, 4097))),
        ("blank", sector(mbr, (0, 0xB9, SECTS, CYLS * CYL - SECTS))),
        ("dos", sector(theirs, (0x80, 6, SECTS, dos))),
        ("hdboot", hdboot), ("flag", bytes(flag)),
        ("wide", sector(theirs, (0, 6, 63, 4096512),
                        (0x80, 0xB9, 4096575, 35905275)))):
    with open("fs/sector." + name, "wb") as f:
        f.write(s)
with open("dos.img", "wb") as f:
    f.write(sector(theirs, (0x80, 6, SECTS, dos)))
    f.truncate(CYLS * CYL * 512)
EOF2
{
    echo "f /fdisk.sh 644 $here/fdisk.sh"
    echo "f /entire.sh 644 $here/entire.sh"
    echo "f /install.sh 644 $top/usr/src/sys/i286stand/install.sh"
    for f in new empty mbr blank dos hdboot flag wide; do
        echo "f /sector.$f 644 fs/sector.$f"
    done
} > want.proto
python3 -I "$top/tools/mkfs.py" want.proto want.fs >/dev/null
geometry=$(python3 -I "$top/tools/mkdisk.py" -p -g 977,5,17 \
    -b "$stand/hdboot.bin" -m "$stand/mbr.bin" disk.img \
    a=root.fs b=swap:4000 d=want.fs | tail -1)

CPU=fast TIMEOUT=${TIMEOUT:-1800} python3 -I "$top/tests/harness/runtest.py" \
    --hd disk.img,$geometry,xtide --hd2 dos.img,1024,16,63 \
    --until halting \
    --type "login: " root \
    --type "# " 'mount /dev/wd0d /usr/src; sh /usr/src/fdisk.sh' \
    --type "== end" 'umount /usr/src; echo "@ex""it 00"; shutdown -h now going down' \
    --boot fdisk$case

# (The shell says which process it ended, by number.)
tr -d '\r' < serial.txt | sed -n '/^== list$/,/^== end$/p' |
    sed '/ Terminated$/d' > got
if ! diff "$here/expected" got; then
    echo "fdisk: the system's output differs from $here/expected" >&2
    exit 1
fi

# The SCSI disk: the same system, with fstab naming the disk.
proto=$top/obj/build/root.proto
if [ "$TOOLS_PROGRAMS" = native ]; then
    proto=$top/obj/nbuild/root.proto
fi
mkdir -p "$out/scsi"
cd "$out/scsi"
sed "s,^/dev/wd0,/dev/sd0," "$top/usr/src/etc/fstab" > fstab
sed "s,^f /etc/fstab .*,f /etc/fstab 644 $out/scsi/fstab," "$proto" > root.proto
python3 -I "$top/tools/mkfs.py" root.proto root.fs >/dev/null
geometry=$(python3 -I "$top/tools/mkdisk.py" -t scsi -g 60,64,32 \
    -b "$stand/hdboot.bin" disk.img \
    a=root.fs b=swap:4000 d=../want.fs | tail -1)
CPU=fast TIMEOUT=${TIMEOUT:-1800} python3 -I "$top/tests/harness/runtest.py" \
    --hd disk.img,$geometry,scsi:330:11:5:0:DC000 --until halting \
    --type "login: " root \
    --type "# " 'mount /dev/sd0d /usr/src; echo "== sta""rt"; sh /usr/src/entire.sh sd0; echo "== e""nd"' \
    --type "== end" 'umount /usr/src; echo "@ex""it 00"; shutdown -h now going down' \
    --boot fdisk$case-scsi
tr -d '\r' < "$top/obj/tests/fdisk$case-scsi/serial.txt" |
    sed -n '/^== start$/,/^== end$/p' > got
if ! diff "$here/expected.scsi" got; then
    echo "fdisk: the system's output differs from $here/expected.scsi" >&2
    exit 1
fi
echo "fdisk: a partition table was read, changed and made through the" \
    "device for the whole disk, and install offered what the disk has"

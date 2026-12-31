#!/bin/sh
# Test setting up a disk that is bigger than a file system can be, and a
# disk that has other systems' PC partitions.
#
# The machine has two emulated hard disks.  The system boots from the
# first.  The second, big.img, is an empty disk of 2.4 GB whose PC
# partition table has one partition, another system's.  As root, big.sh
# runs these checks on it, with partition, newfs and mkfs:
#
#	partition says that the disk has other systems' partitions, and
#	    leaves the disk alone when the answer is n.  It must not say so
#	    when the first sector has an empty table, is a DOS partition's
#	    or is 2.11BSD's own boot block;
#	partition gives the root 2047 MB and says how much it leaves
#	    unused, as a file system must be smaller than 2 GB;
#	newfs makes a file system there with as many inodes as a file
#	    system can have.  Thirty directories must fit, and fsck must
#	    find nothing wrong;
#	newfs and mkfs refuse to make a file system of 2 GB.  newfs makes
#	    the largest one below that, and fsck must find nothing wrong;
#	with a partition of type B9, 2.11BSD's, in the table, partition
#	    offers that partition alone.
#
# What the programs print must match `expected`.
#
# TOOLS, TOOLS_KERNEL and TOOLS_PROGRAMS work as in tests/system
# (tests/harness/system.sh).
#
# Run from the top of the repository after `. tools/env.sh`.
set -e
if [ "$EMU" = qemu ]; then
    echo "tests/bigdisk needs 86Box: the kernel is for a 286" >&2
    exit 2
fi
top=$(cd "$(dirname "$0")/../.." && pwd)
here=$top/tests/bigdisk
. "$top/tests/harness/system.sh"
out=$top/obj/tests/bigdisk$case
mkdir -p "$out"
buildsys
cd "$out"
cp "$top/obj/root/root.fs" root.fs

# big.img, and the first sectors that big.sh puts on it later:
#
#	empty	a partition table with nothing in it
#	dos	the first sector of a DOS partition, which ends as a
#		partition table does, but has text where the table would be
#	ours	a table with the other system's partition, and one of type B9.
#		The sector where that one starts holds a copy of dos.
rm -f big.img
rm -rf fs
mkdir fs
python3 -I - <<'EOF2'
import struct

CYLS, HEADS, SECTS = 4961, 16, 63
OURS, SIZE = 1008000, 245760            # 120 MB

def table(*parts):
    """A disk's first sector, with PARTS, (type, start, size), in it.
    The first of them is marked active."""
    b = bytearray(512)
    for i, (kind, start, size) in enumerate(parts):
        struct.pack_into("<B3xB3xII", b, 446 + 16 * i, 0 if i else 0x80,
                         kind, start, size)
    b[510:] = b"\x55\xaa"
    return bytes(b)

other = (0x06, 63, 1007937)
text = b"\r\nNon-System disk or disk error\r\nReplace and press any key when ready\r\n\0"
dos = b"\xeb\x3c\x90MSDOS5.0".ljust(510 - len(text), b"\0") + text + b"\x55\xaa"
for name, sector in (("empty", table()), ("dos", dos),
                     ("ours", table(other, (0xB9, OURS, SIZE)))):
    with open("fs/" + name, "wb") as f:
        f.write(sector)
with open("big.img", "wb") as f:
    f.write(table(other))
    f.seek(OURS * 512)
    f.write(dos)
    f.truncate(CYLS * HEADS * SECTS * 512)
EOF2
{
    echo "f /big.sh 644 $here/big.sh"
    for f in empty dos ours; do
        echo "f /$f 644 fs/$f"
    done
} > want.proto
python3 -I "$top/tools/mkfs.py" want.proto want.fs >/dev/null
geometry=$(python3 -I "$top/tools/mkdisk.py" -p -g 977,5,17 \
    -b "$stand/hdboot.bin" -m "$stand/mbr.bin" bigdisk.img \
    a=root.fs b=swap:4000 d=want.fs | tail -1)

CPU=fast TIMEOUT=${TIMEOUT:-1800} python3 -I "$top/tests/harness/runtest.py" \
    --hd bigdisk.img,$geometry,xtide --hd2 big.img,4961,16,63 \
    --until halting \
    --type "login: " root \
    --type "# " 'mount /dev/wd0d /usr/src; sh /usr/src/big.sh' \
    --type "== end" 'umount /usr/src; echo "@ex""it 00"; shutdown -h now going down' \
    --boot bigdisk$case

tr -d '\r' < serial.txt | sed -n '/^== other$/,/^== end$/p' > got
if ! diff "$here/expected" got; then
    echo "bigdisk: the system's output differs from $here/expected" >&2
    exit 1
fi
# The answer n left the disk alone, and y wrote only the label: the first
# sector still has the table that big.sh wrote last.
if ! dd if=big.img bs=512 count=1 2>/dev/null | cmp -s - fs/ours; then
    echo "bigdisk: big.img's first sector is not the one big.sh wrote" >&2
    exit 1
fi
echo "bigdisk: a 2.4 GB disk was divided, with a file system just under" \
    "2 GB, and another system's partition was seen"

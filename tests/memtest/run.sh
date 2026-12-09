#!/bin/sh
# Test memtest (usr/src/sys/i286stand/memtest.s), which /boot loads to
# test the machine's memory.
#
# First on the PS/2, with 4 MB.  A diskette holds /boot, memtest and a
# file miniroot, as the boot diskette does (buildmini).  The machine
# starts from it, and memtest is typed at /boot, which must load it
# without the miniroot.  memtest must find the 639K below 1M and the
# 3456K above, and run two passes: the first from where /boot loaded
# it, the second from where it moved to.  While the first pass's test 7
# holds 0000, a word of 0020 is written at 2A1234, as a bit that does
# not hold would leave it.  The first pass must list that word and no
# other, and count it in its bits and its megabyte.  The second must
# find no error.
#
# Then on the AT of CPU=at, with 16 MB, from a disk on its SCSI
# adapter.  memtest must find the 640K below 1M and the 15232K above
# that the BIOS reports, up to FDFFFF, past address line 23, and run a
# pass with no error.
#
# TOOLS_BOOT says which tools build /boot and memtest
# (tests/harness/system.sh).
#
# Run from the top of the repository after `. tools/env.sh`.
set -e
if [ "$EMU" = qemu ]; then
    echo "tests/memtest needs 86Box: memtest is for a 286" >&2
    exit 2
fi
top=$(cd "$(dirname "$0")/../.." && pwd)
. "$top/tests/harness/system.sh"
name=memtest$case
out=$top/obj/tests/$name
mkdir -p "$out"
if [ "$TOOLS_BOOT" = native ]; then
    mk -C "$top/usr/src/sys/i286stand" TOOLS=native
else
    mk -C "$top/usr/src/sys/i286stand" TOOLS=cross
fi
cd "$out"

# Each line of the serial output in FILE that RE must match.
check() {
    file=$1
    shift
    for re; do
        if ! grep -q "$re" "$file"; then
            echo "$name: no line $re in $out/$file" >&2
            exit 1
        fi
    done
}

# The diskette.  What the miniroot holds does not matter: /boot must not
# read it.
dd if=/dev/zero of=miniroot bs=1k count=800 2> /dev/null
{
    echo "f /boot 644 $stand/boot"
    echo "f /memtest 644 $stand/memtest"
    echo "f /miniroot 644 miniroot"
} > fd.proto
python3 -I "$top/tools/mkfs.py" -s 1440 fd.proto fd.img > /dev/null
dd if="$stand/flboot.bin" of=fd.img conv=notrunc 2> /dev/null
TIMEOUT=${TIMEOUT:-1800} python3 -I "$top/tests/harness/runtest.py" \
    --fda fd.img --end "pass 2: " \
    --type "Boot from" "memtest" \
    --poke "0000   held" 2A1234:2000 \
    --boot $name
tr -d '\r' < "$top/obj/tests/$name/serial.txt" > serial.ps2
check serial.ps2 \
    '^[a-z]*([0-9],[0-9])memtest: [0-9]*+[0-9]*$' \
    '^memtest: 000000-09FBFF and 100000-45FFFF$' \
    '^test 7: 2A1234 wanted 0000, read 0020, again 0020$' \
    '^pass 1: 1 error in [0-9:]*, bits 0020, MB 2$' \
    '^pass 2: 0 errors in '
if [ "$(grep -c '^test ' serial.ps2)" != 1 ]; then
    echo "$name: memtest listed other errors: $out/serial.ps2" >&2
    exit 1
fi

# The AT.
{
    echo "f /boot 644 $stand/boot"
    echo "f /memtest 644 $stand/memtest"
} > at.proto
python3 -I "$top/tools/mkfs.py" at.proto at.fs > /dev/null
geometry=$(python3 -I "$top/tools/mkdisk.py" -t scsi -g 16,64,32 -p \
    -b "$stand/hdboot.bin" -m "$stand/mbr.bin" at.img a=at.fs | tail -1)
CPU=at TIMEOUT=${TIMEOUT:-1800} python3 -I "$top/tests/harness/runtest.py" \
    --hd at.img,$geometry,scsi:330:11:5:0:DC000 --end "pass 1: " \
    --type "Boot from" "memtest" \
    --boot $name-at
tr -d '\r' < "$top/obj/tests/$name-at/serial.txt" > serial.at
check serial.at \
    '^memtest: 000000-09FFFF and 100000-FDFFFF$' \
    '^pass 1: 0 errors in '
echo "$name: memtest found the memory of a PS/2 of 4 MB and of an AT of" \
    "16 MB, tested it, and listed the one word that was changed"

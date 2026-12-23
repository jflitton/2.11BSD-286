#!/bin/sh
# Test that the system runs in QEMU, as docs/install.md says it does.
#
# QEMU's processor is a later one than a 286, and it does not check a
# segment's limit.  So this suite proves nothing about a 286.  It is here
# because some of QEMU's devices behave unlike 86Box's and a real PC's,
# and because a program that counts on the fault at a segment's limit
# goes wrong here only.
#
# The system boots twice from the emulated hard disk, disk.img: on
# QEMU's machine pc, which is QEMU's default, and on isapc, which has no
# PCI bus.  Both have an NE2000 (ne2k_isa) and a never-formatted 1.44 MB
# diskette, fd.img, in drive A.  Each time:
#
#	the driver must find the card's interrupt request line;
#	the system must get its address by DHCP, and root must log in over
#	    telnet through a port of the host's;
#	/bin/sh must hold a word of 8000 characters, for which it asks
#	    for more memory several times;
#	the system formats fd.img, makes a file system there and copies
#	    /unix to it.  Read on the host, the file system must check
#	    clean and hold the same /unix.
#
# The suite is skipped if there is no qemu-system-i386.
#
# TOOLS, TOOLS_KERNEL, TOOLS_PROGRAMS and TOOLS_BOOT are as in
# tests/system (tests/harness/system.sh).
#
# Run from the top of the repository after `. tools/env.sh`.
set -e
if ! command -v qemu-system-i386 >/dev/null; then
    echo "skipped: tests/qemu needs qemu-system-i386, and it is not installed"
    exit 0
fi
top=$(cd "$(dirname "$0")/../.." && pwd)
. "$top/tests/harness/system.sh"
name=qemu$case
out=$top/obj/tests/$name
mkdir -p "$out"
buildsys

cd "$out"
cp "$top/obj/root/root.fs" root.fs
python3 -I "$top/tools/fsck.py" -x /unix root.fs > unix.want
geometry=$(python3 -I "$top/tools/mkdisk.py" -p -g 977,5,17 \
    -b "$stand/hdboot.bin" -m "$stand/mbr.bin" new.img a=root.fs b=swap:4000 |
    tail -1)

for machine in pc isapc; do
    cp new.img disk.img
    python3 -I -c 'open("fd.img", "wb").write(b"\xa5" * 1474560)'
    EMU=qemu CPU=$machine TIMEOUT=${TIMEOUT:-180} \
        python3 -I "$top/tests/harness/runtest.py" \
        --hd disk.img,$geometry --fda fd.img --until halting --net ne2k_isa \
        --type "login: " "root" \
        --type "# " 'dhclient ne0; ifconfig ne0; echo "qemu: dh""cp"' \
        --telnet "login: " "root" \
        --telnet "# " 'echo "over""-telnet"; exit' \
        --type "qemu: dhcp" 'a=0123456789; a=$a$a$a$a$a$a$a$a$a$a; a=$a$a$a$a$a$a$a$a$a$a; a=$a$a$a$a; case $a$a in 0*9) x=held;; esac; echo "qemu: wo""rd $x"' \
        --type "qemu: word" 'flformat /dev/rfl0 < /dev/null && newfs /dev/rfl0 && mount /dev/fl0 /mnt && cp /unix /mnt && umount /mnt; echo "qemu: fd $?"; echo "@ex""it 00"; sync; halt' \
        --boot "$name-$machine"
    serial=$top/obj/tests/$name-$machine/serial.txt
    telnet=$top/obj/tests/$name-$machine/telnet.txt
    for want in \
        "ne0 at 0x300 irq 9: |the driver did not find the card's interrupt" \
        " *inet 10.0.2.15 |the system did not get its address by DHCP" \
        "qemu: word held|/bin/sh did not hold a word of 8000 characters" \
        "qemu: fd 0|the system did not write the diskette"; do
        if ! tr -d '\r' < "$serial" | grep -q "^${want%%|*}"; then
            echo "$name: on $machine, ${want#*|}" >&2
            exit 1
        fi
    done
    if ! grep -q "^over-telnet" "$telnet"; then
        echo "$name: on $machine, root did not log in over telnet" >&2
        exit 1
    fi
    python3 -I "$top/tools/fsck.py" fd.img
    python3 -I "$top/tools/fsck.py" -x /unix fd.img > unix.got
    if ! cmp unix.want unix.got; then
        echo "$name: on $machine, /unix on the diskette is not the root's" >&2
        exit 1
    fi
    python3 -I "$top/tools/fsck.py" disk.img
done
echo "$name: the system ran on QEMU's pc and isapc"

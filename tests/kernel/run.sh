#!/bin/sh
# Test the kernel: build it, build a root file system with a test program
# as /etc/init, and boot the two in the emulator (usr/src/sys/PC,
# tests/kernel/init.c).  The kernel, the test programs, /boot and the
# boot blocks are built by the system's own compiler, assembler and
# linker, or with TOOLS=cross by the cross compiler.  TOOLS_KERNEL,
# TOOLS_PROGRAMS and TOOLS_BOOT choose the tools for one part alone
# (tests/harness/system.sh, which also gives the suffix after "kernel"
# in the names of the directories in obj/tests for each case).
# Run from the top of the repository after `. tools/env.sh`.
set -e
if [ "$EMU" = qemu ]; then
    echo "tests/kernel needs 86Box: the kernel is for a 286" >&2
    exit 2
fi
top=$(cd "$(dirname "$0")/../.." && pwd)
crt=$top/usr/src/lib/libc/i286/crt
here=$top/tests/kernel
. "$top/tests/harness/system.sh"
t=kernel$case
out=$top/obj/tests/$t
mkdir -p "$out"
host=$top/obj/host/ccom

if [ "$TOOLS_KERNEL" = native ]; then
    mk -C "$top/usr/src/sys/PC" TOOLS=native
else
    mk -C "$top/usr/src/sys/PC" TOOLS=cross
fi

# The test programs: small model.
cd "$out"
${HOSTCC:-cc} -std=gnu89 -w -o mkstubs \
    "$top/usr/src/lib/libc/i286/sys/mkstubs.c"
./mkstubs -k "$top/usr/src/sys/sys/init_sysent.c" \
    "$here/syscalls.tab" "$top/usr/include/syscall.h" > stubs.s
if [ "$TOOLS_PROGRAMS" = native ]; then
    mk -C "$top/usr/src/lib/ccom/i286" host
    lib=crt0.o
    "$host/as" -ms -o crt0.o "$here/crt0.s"
    for f in stubs.s "$crt/i4m.s" "$crt/i4d.s"; do
        o=$(basename "$f" .s).o
        "$host/as" -ms -I"$crt/" -o "$o" "$f"
        lib="$lib $o"
    done
    for f in "$here/lib.c" "$top/tests/harness/printf.c"; do
        o=$(basename "$f" .c).o
        "$top/tools/ncc" -ms -I"$here" -o "$o" "$f"
        lib="$lib $o"
    done
    for p in init child; do
        "$top/tools/ncc" -ms -I"$here" -o $p.o "$here/$p.c"
        "$host/ld" -ms -stack 2048 -o $p $lib $p.o
    done
else
    lib=crt0.o,stack.o
    nasm -f obj -o crt0.o "$here/crt0.s"
    nasm -f obj -DSIZE=2048 -o stack.o "$top/tools/stack.asm"
    for f in stubs.s "$crt/i4m.s" "$crt/i4d.s"; do
        o=$(basename "$f" .s).o
        nasm -f obj -I "$crt/" -o "$o" "$f"
        lib="$lib,$o"
    done
    for f in "$here/lib.c" "$top/tests/harness/printf.c"; do
        o=$(basename "$f" .c).o
        "$top/tools/cc286" -ms -wcd=131 -wcd=107 -I"$here" -o "$o" "$f"
        lib="$lib,$o"
    done
    for p in init child; do
        "$top/tools/cc286" -ms -wcd=131 -wcd=107 -I"$here" -o $p.o "$here/$p.c"
        wlink op q format os2 name $p.ne disable 1014,1172 \
            op nodefaultlibs,stack=0 file "$lib,$p.o"
        python3 -I "$top/tools/ne2aout.py" --model s --stack 2048 $p.ne $p
    done
fi

# The root file system, as the RAM disk of the first boot.  The first
# file in it is one for the test to read back, in which every byte
# encodes its own position.  It lies across the word at offset 7DFEh in
# the RAM disk.  The kernel's test of address line 20 writes on that
# word, at 1M + 7DFEh, when it starts, after the RAM disk has been
# loaded there.  The kernel must put that word back.
cp "$here/proto" proto
echo "The kernel's test file system." > motd
python3 -I "$here/pattern.py" pattern 40960
python3 -I "$top/tools/mkfs.py" -s 200 proto root.fs
python3 -I "$here/pattern.py" pattern root.fs 0x7DFE

# A swap area that takes most of the machine's 4M, so that the test's
# processes do not all fit in what is left.
cp "$kernel" unix
python3 -I "$top/tools/kpatch.py" unix rdswap=5000

# Each boot is over when the kernel has stopped, not when the test has
# given its result: the kernel writes what it still holds to the disk
# after that.
python3 -I "$top/tests/harness/runtest.py" --until halting \
    --boot $t unix root.fs

# Then the same from a hard disk, which has the root file system (with
# room in it this time), a swap area, and a partition for the test to
# write on.  The kernel is told to use little of the machine's memory,
# again so that it must swap.  Afterwards, check what the kernel left on
# the disk: a file system that checks clean, the file the test wrote
# last, and something in the swap area.
#
#       diskboot NAME DRIVER BUS FROM "MKDISK OPTIONS" VARIABLE=VALUE ...
#
# FROM is where the kernel comes from:
#
#   diskette    a diskette, as on the first boot
#   disk        the disk itself, with no diskette in the machine: the
#               BIOS starts what is on the disk (usr/src/sys/i286stand),
#               and /boot is left to load /unix by itself
#   disk:NAME   the same, but the kernel is the file /sys/unix, and NAME
#               is typed at /boot after a name that is not a file
#
# If disk2 is set, to CYLINDERS,HEADS,SECTORS[,TYPE], a second drive of
# that shape, with nothing on it, is the slave, and the test writes its
# last sector.  TYPE is its BIOS drive type on a WD1003, or card:TYPE
# to put it on an 8-bit card of its own instead (runtest.py).  If
# biosf1 is set, F1 is pressed when the BIOS stops at a disk it cannot
# find.
#
# /boot and the boot blocks, and the diskette's boot sector
# (tests/harness/runtest.py), are built by the tools TOOLS_BOOT names
# (usr/src/sys/i286stand).
if [ "$TOOLS_BOOT" = native ]; then
    mk -C "$top/usr/src/sys/i286stand" TOOLS=native
else
    mk -C "$top/usr/src/sys/i286stand" TOOLS=cross
fi
cp "$stand/boot" boot
# The boot block finds a file's blocks past the fourth in another way,
# and that code runs only if /boot has more than four blocks.
[ $(wc -c < boot) -gt 4096 ]

diskboot() {
    name=$1 driver=$2 bus=$3 from=$4 options=$5
    shift 5
    printf $driver${disk2:+2} > disk
    cp "$kernel" unix.$name
    python3 -I "$top/tools/kpatch.py" unix.$name extlimit=384 "$@"
    (cat "$here/proto"; echo "f /etc/disk 644 disk") > proto.$name
    if [ $driver = sd ]; then
        options="$options -t scsi"
    fi
    case $from in
    diskette)
        set -- --boot $t-$name unix.$name ;;
    disk*)
        echo "f /boot 644 boot" >> proto.$name
        options="$options -b $stand/hdboot.bin"
        case $options in
        *-p*) options="$options -m $stand/mbr.bin" ;;
        esac
        if [ $from = disk ]; then
            echo "f /unix 644 unix.$name" >> proto.$name
            set -- --boot $t-$name
        else
            (echo "d /sys 755"; echo "f /sys/unix 644 unix.$name") >> proto.$name
            set -- --type "Boot from" "unix" \
                --type "no such file" "${from#disk:}" --boot $t-$name
        fi ;;
    esac
    if [ -n "$biosf1" ]; then
        set -- --key "*Press <F1> to continue" "{F1}" "$@"
    fi
    python3 -I "$top/tools/mkfs.py" -s 2000 proto.$name root.$name
    geometry=$(python3 -I "$top/tools/mkdisk.py" $options $name.img \
        a=root.$name b=swap:6000 d=2000 | tail -1)
    hd2=
    if [ -n "$disk2" ]; then
        rm -f $name-2.img
        dd if=/dev/zero of=$name-2.img bs=512 count=0 \
            seek=$(echo $disk2 | awk -F, '{ print $1 * $2 * $3 }') 2>/dev/null
        hd2="--hd2 $name-2.img,$disk2"
    fi
    python3 -I "$top/tests/harness/runtest.py" \
        --hd $name.img,$geometry,$bus $hd2 --until halting "$@"
    if [ $from != diskette ]; then
        grep -q "^Boot from $driver(0,0)" "$top/obj/tests/$t-$name/serial.txt"
    fi
    python3 -I "$top/tools/fsck.py" $name.img
    python3 -I "$top/tools/fsck.py" -x /persist $name.img |
        grep -q "written by init, to be found on the disk"
    python3 -I "$here/swapused.py" $name.img
    if [ -n "$disk2" ]; then
        tail -c 512 $name-2.img |
            grep -a -q "written by init on the second drive's last sector"
    fi
}

# An IDE drive the size of a PC/AT's, divided by a partition table, that
# the machine boots from.  The BIOS starts the disk's first sector, which
# starts the system's boot block, which starts /boot.  /boot starts the
# kernel and tells it its root is wd0a.  The drive addresses sectors by
# cylinder, head and sector, and moves 16 sectors per interrupt.
diskboot wd wd xtide disk "-p"

# A small drive, all of it the system's, that addresses sectors by
# number and moves one sector per interrupt.  The BIOS starts the boot
# block itself.  /boot is told what to load: first a file that is not
# there, then the kernel by its device and a path.  Here every new
# process is made as when there is no memory even for its user
# structure: on the swap device, the structure from a buffer.
diskboot wdlba wd xtide "disk:wd(0,0)sys/unix" "-g 1024,2,17" wdmulti=1 \
    forkswap=1
grep -q "no such file" "$top/obj/tests/$t-wdlba/serial.txt"

# A drive of 2.6 GB, with the system at its end: past the sectors whose
# numbers fit in 16 bits, and past the bytes whose offsets fit in 31
# bits.  That is also past what a BIOS can read, so the kernel comes from
# a diskette.  Here an interrupt is ignored, and a command is never
# given to the drive.  The driver must notice both and carry on.  When
# the kernel halts, the drive is told to write its cache, which no drive
# in the emulator says it has.  It takes the command.
diskboot wdbig wd ide diskette "-g 5400,16,63 -p -o 5000000" \
    wdtest=11 wdtimeout=5
grep -q "wd0: lost interrupt" "$top/obj/tests/$t-wdbig/serial.txt"
grep -q "wd0: timeout after 5 s" "$top/obj/tests/$t-wdbig/serial.txt"
if grep -q "cache not written" "$top/obj/tests/$t-wdbig/serial.txt"; then
    exit 1
fi

# An ST-506 drive on the AT's own disk controller, a WD1003, that the
# machine boots from, divided by a partition table.  The machine is the
# AT clone (CPU=at), since the PS/2's BIOS does not boot from a WD1003.
# The drive cannot report its geometry, so the kernel takes it from the
# BIOS's table for the drive type that the CMOS memory gives it: type
# 9, with 15 heads, more than the controller reaches unless told.  A
# second drive, of type 2, is the slave.  Its table is another, which
# also says to precompensate writes from cylinder 300.  Here an
# interrupt is ignored, a command is never given to the drive, and a
# command asks for a sector that is not on the track.  The driver must
# notice the first two and carry on, and must have the drive
# recalibrate and try the last again.  It must give the drives their
# geometry again after it resets them.  When the kernel halts, the
# drives park their heads, and are told to write their caches, which a
# WD1003 refuses.  The driver must not report that.
(
    CPU=at disk2=615,4,17,2
    export CPU
    diskboot mfm wd mfm:9 disk "-p -g 900,15,17" wdtest=15 wdtimeout=5
)
serial=$top/obj/tests/$t-mfm/serial.txt
grep -q "^wd0: BIOS type 9, 112 MB: 900 cylinders, 15 heads, 17 sectors" \
    "$serial"
grep -q "^wd1: BIOS type 2, 20 MB: 615 cylinders, 4 heads, 17 sectors" \
    "$serial"
grep -q "wd0: lost interrupt" "$serial"
grep -q "wd0: timeout after 5 s" "$serial"
grep -q "wd0: sector [0-9]*: error=10<noid>, recalibrating" "$serial"
grep -q "^wd0: parked" "$serial"
grep -q "^wd1: parked" "$serial"
if grep -q "cache not written" "$serial"; then
    exit 1
fi

# Another ST-506 drive, of type 17, past the 14 types that every AT BIOS
# has, which the CMOS memory therefore gives in a byte of its own.  Its
# table also says to precompensate writes from cylinder 300.  The CMOS
# memory says too that drive 1 is of type 2, but there is no drive 1,
# as when one has failed.  The BIOS stops to say so and goes on when F1
# is pressed, but then starts only a diskette, so the kernel comes from
# one.  The driver must find no drive 1 (init.c).
(
    CPU=at biosf1=1
    export CPU
    diskboot mfm17 wd mfm:17:2 diskette "-p -g 977,5,17"
)
grep -q "^wd0: BIOS type 17, 40 MB: 977 cylinders, 5 heads, 17 sectors" \
    "$top/obj/tests/$t-mfm17/serial.txt"

# An IDE drive on an XT-IDE rev 1 card: an 8-bit card at 0x300, with
# no interrupt line, that holds the high byte of the drive's data in a
# latch.  Nothing is at the AT disk controller's ports.  The XTIDE
# Universal BIOS in the card's ROM starts the disk.  The kernel must
# find the card, tell which it is, and make its drive wd0, which /boot
# has told it is the root.  It asks the drive what an interrupt would
# have told it.  This is the slowest of the boots, since the card moves
# the data a byte at a time: with the kernel that the system's own
# compiler makes it takes 108 of the 120 seconds that a run is allowed,
# so it is allowed twice that.
(
    TIMEOUT=${TIMEOUT:-240}
    export TIMEOUT
    diskboot xtide1 wd card:rev1 disk "-p"
)
grep -q "^wd: XT-IDE rev 1 at 0x300" "$top/obj/tests/$t-xtide1/serial.txt"

# The same card at 0x380, where its switches can also put it, and the
# Universal BIOS set to look there, as the card's owner sets it
# (runtest.py).  The kernel must find the card at a port past those it
# looks at first, and the BIOS has nothing to tell it where.
(
    TIMEOUT=${TIMEOUT:-240}
    export TIMEOUT
    diskboot xtide380 wd card:rev1:380 disk "-p"
)
grep -q "^wd: XT-IDE rev 1 at 0x380" "$top/obj/tests/$t-xtide380/serial.txt"

# Both controllers in one machine, the AT clone: an ST-506 drive on the
# WD1003, with the root, and an IDE drive on the XT-IDE card.  The
# kernel must number the card's drive after the WD1003's, as the BIOS
# does, and run the one by its interrupts and the other without.
(
    CPU=at disk2=615,4,17,card:rev1
    export CPU
    diskboot mfmxt wd mfm:9 disk "-p -g 900,15,17"
)
serial=$top/obj/tests/$t-mfmxt/serial.txt
grep -q "^wd0: BIOS type 9, 112 MB" "$serial"
grep -q "^wd: XT-IDE rev 1 at 0x300" "$serial"
grep -q "^wd1: 86B_HD01, 20 MB" "$serial"

# The other 8-bit cards, which the emulator has only if they were added
# to it (tests/harness/86box-xtide.patch).  They have no ROM here, so
# the kernel comes from a diskette.  An XT-IDE rev 2 has its registers
# at other ports than rev 1, and the latch beside the data.  An XT-CF
# card has them at others again, and reaches 8 of the drive's 16 data
# lines, so the drive must be in its 8-bit mode.  It has two drives
# here.  A command is never given to a drive, and the driver must reset
# the drives and put them in that mode again.  A Lo-tech 8-bit IDE
# adapter is at the XT-CF's ports with all 16 data lines, and its
# drive must be left in the 16-bit mode.
cards=$(python3 -I "$top/tests/harness/runtest.py" --cards)
case $cards in
*rev2*)
    diskboot xtide2 wd card:rev2 diskette "-p -g 1024,2,17"
    grep -q "^wd: XT-IDE rev 2 at 0x300" \
        "$top/obj/tests/$t-xtide2/serial.txt"
    (
        disk2=615,4,17
        diskboot xtcf wd card:xtcf diskette "-p" wdtest=2 wdtimeout=5
    )
    grep -q "^wd: XT-CF at 0x300" "$top/obj/tests/$t-xtcf/serial.txt"
    grep -q "wd0: timeout after 5 s" "$top/obj/tests/$t-xtcf/serial.txt"
    diskboot lotech wd card:lotech diskette "-g 1024,2,17" wdmulti=1
    grep -q "^wd: 8-bit IDE adapter at 0x300" \
        "$top/obj/tests/$t-lotech/serial.txt"
    boots=thirteen ;;
*)
    echo "kernel: this 86Box has only the XT-IDE rev 1 card: three boots skipped"
    boots=ten ;;
esac

# A SCSI disk on an Adaptec adapter in its default setup, divided by a
# partition table, and booted through the adapter's BIOS.  The label
# says it is a SCSI disk, so /boot tells the kernel its root is sd0a.
# Here an eighth of the memory is buffers, not a sixteenth: 128 of them,
# so that some are left to keep file contents.  The other boots from a
# disk have the 64 of a machine with 1 MB.  Also, the driver does not
# see a command's end until the clock's next tick (ahatest).  So
# transfers wait in the queue behind the one in progress, as on a real
# disk, and are sent several to a command, writes as well as reads,
# while others arrive.  The emulator's disk answers too soon for any of
# that to happen otherwise.
diskboot sd sd scsi:330:11:5:0:DC000 disk "-p -g 20,64,32" bufshare=8 ahatest=8
grep -q "^buffers   = 131072" "$top/obj/tests/$t-sd/serial.txt"

# Another SCSI disk, of 2.6 GB with the system at its end, at another
# SCSI id, on an adapter set up differently, with its BIOS off.  The
# kernel comes from a diskette, which does not say where the root is.
# diskroot does: it is the device number of sd0a.  Here an interrupt is
# ignored, and a command is never given to the adapter.  The driver must
# notice both and carry on.  Also, the first command for several
# transfers at once fails however often it is tried, so each of those
# transfers must then be sent by itself.
diskboot sdlost sd scsi:334:10:6:5:0 diskette "-g 2600,64,32 -p -o 5000000" \
    diskroot=512 ahatest=7 ahatimeout=5
grep -q "aha: lost interrupt" "$top/obj/tests/$t-sdlost/serial.txt"
grep -q "aha: timeout after 5 s" "$top/obj/tests/$t-sdlost/serial.txt"
grep -q "sd0: [0-9]*-block command failed" "$top/obj/tests/$t-sdlost/serial.txt"
grep -q "^buffers   = 65536" "$top/obj/tests/$t-sdlost/serial.txt"

echo "kernel: all $boots boots passed"

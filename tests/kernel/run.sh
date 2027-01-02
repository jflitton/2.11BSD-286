#!/bin/sh
# Test the kernel.  Build the kernel (usr/src/sys/PC), build a root file
# system whose /etc/init is a test program (tests/kernel/init.c), and
# boot that kernel with that root in the emulator: first from a RAM disk,
# then from a RAM disk that /boot loads on a machine with 64 MB, and then
# from each kind of hard disk below.
#
# The kernel, the test programs, /boot and the boot blocks are built by
# the system's own compiler, assembler and linker, or with TOOLS=cross
# by the cross compiler.  TOOLS_KERNEL, TOOLS_PROGRAMS and TOOLS_BOOT
# choose the tools for one of those parts alone.  tests/harness/system.sh
# reads them, and also sets the suffix added to "kernel" in each case's
# directory name in obj/tests.
#
# ONLY=NAMES in the environment runs only those boots, by the names of
# the cases below: ONLY=ram,sd.  ram is the first boot, and cards is the
# three boots of the other 8-bit cards.
#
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

want() {
    case ,$ONLY, in
    ,, | *,$1,*) return 0 ;;
    esac
    return 1
}

if [ "$TOOLS_KERNEL" = native ]; then
    mk -C "$top/usr/src/sys/PC" TOOLS=native
else
    mk -C "$top/usr/src/sys/PC" TOOLS=cross
fi

# The test programs, init, child, relay and expand, in the small model.
cd "$out"
${HOSTCC:-cc} -std=gnu89 -w -fsigned-char -o mkstubs \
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
    for p in init child relay expand; do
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
    for p in init child relay expand; do
        "$top/tools/cc286" -ms -wcd=131 -wcd=107 -I"$here" -o $p.o "$here/$p.c"
        wlink op q format os2 name $p.ne disable 1014,1172 \
            op nodefaultlibs,stack=0 file "$lib,$p.o"
        python3 -I "$top/tools/ne2aout.py" --model s --stack 2048 $p.ne $p
    done
fi

# root.fs, the root file system, which the first boot loads as its RAM
# disk.  The first file in root.fs, /pattern, is for the test program to
# read back: every byte of /pattern encodes its own position.
# pattern.py checks that /pattern lies across offset 7DFEh of root.fs.
# When the kernel starts, after the RAM disk is loaded at 1M, it tests
# address line 20 by reading the word at 1M + 7DFEh, which is a word of
# /pattern.  The kernel must leave that word as it was.
cp "$here/proto" proto
echo "The kernel's test file system." > motd
python3 -I "$here/pattern.py" pattern 40960
python3 -I "$top/tools/mkfs.py" -s 200 proto root.fs
python3 -I "$here/pattern.py" pattern root.fs 0x7DFE
# Inode 1 is never a file's.  mkfs marks it as used, but tools/mkfs.py
# did not at first, so there are disks where it is free, and this root
# must be one.  When inode 1 is the only free one, the kernel must say
# that no inode is free (inodes, init.c).
dd if=/dev/zero of=root.fs bs=64 seek=32 count=1 conv=notrunc 2> /dev/null

# rdswap=5000 makes the swap area in memory take most of the machine's
# 4 MB.  The memory left over cannot hold all the test's processes at
# once, so the kernel must swap.
cp "$kernel" unix
python3 -I "$top/tools/kpatch.py" unix rdswap=5000

#       model CASE NAME
#
# checks that on CASE's boot the kernel gave the processor's name as NAME
# (hw.model, which init.c prints).
model() {
    tr -d '\r' < "$top/obj/tests/$1/serial.txt" |
        grep -q "^init: hw.model is $2\$" && return
    echo "kernel: $1: hw.model is not $2:" \
        "$(grep "hw.model" "$top/obj/tests/$1/serial.txt")" >&2
    return 1
}

# Each boot ends when the kernel halts (--until halting), not when the
# test program prints its result, because the kernel writes its
# buffered data to the disk after that.
if want ram; then
    python3 -I "$top/tests/harness/runtest.py" --until halting \
        --boot $t unix root.fs
    model $t 80286
fi

# reopen boots from the RAM disk again, with a hard disk beside it that
# holds nothing the system needs, so that the hard disk is closed
# whenever the test program does not have it open.  The test program
# writes blocks to partition d, closes it, and opens the drive again at
# once (reopen, init.c).  Afterwards the first 100K of the drive, which
# is before partition d, must be as tools/mkdisk.py made it.
#
#       reopen NAME DRIVER BUS "MKDISK OPTIONS" VARIABLE=VALUE ...
reopen() {
    name=$1 driver=$2 bus=$3 options=$4
    shift 4
    printf $driver > disk
    cp unix unix.$name
    if [ $# -gt 0 ]; then
        python3 -I "$top/tools/kpatch.py" unix.$name "$@"
    fi
    (cat "$here/proto"; echo "f /etc/reopen 644 disk") > proto.$name
    python3 -I "$top/tools/mkfs.py" -s 200 proto.$name root.$name
    geometry=$(python3 -I "$top/tools/mkdisk.py" $options $name.img \
        a=root.fs b=swap:1000 d=2000 | tail -1)
    cp $name.img $name.made
    python3 -I "$top/tests/harness/runtest.py" \
        --hd $name.img,$geometry,$bus --until halting \
        --boot $t-$name unix.$name root.$name
    cmp -n 102400 $name.img $name.made
}

# Case reopensd: a SCSI disk.  ahatest=8 makes the driver handle a
# finished command only at the next clock tick, so the blocks the test
# program writes are still in the driver's queue when it closes the
# drive, as they would be with a real disk.
if want reopensd; then
    reopen reopensd sd scsi:330:11:5:0:DC000 "-p -g 20,64,32 -t scsi" ahatest=8
fi

# Case reopenwd: an IDE disk, whose driver keeps its own queue and
# shares the code that opens and closes a drive.  wdtest=32 makes the
# driver handle each interrupt only at the next clock tick, for the same
# reason.
if want reopenwd; then
    reopen reopenwd wd ide "-p" wdtest=32
fi

# diskboot runs the same test from a hard disk.  The hard disk holds the
# root file system (with room to spare this time), a swap area, and a
# partition d for the test program to write on.  The kernel is patched
# to use only 384K of the memory above 1M (extlimit), so it must swap
# here too.  Afterwards the test checks what the kernel left on the hard
# disk: the file system checks clean, /persist holds the line the test
# program wrote last, and the swap area was used (swapused.py).
#
#       diskboot NAME DRIVER BUS FROM "MKDISK OPTIONS" VARIABLE=VALUE ...
#
# NAME names the case and its files.  DRIVER is the driver that has the
# root, wd or sd.  BUS is where runtest.py attaches the hard disk.
# MKDISK OPTIONS are passed to tools/mkdisk.py.  Each VARIABLE=VALUE
# patches a variable in the kernel (tools/kpatch.py).
#
# FROM is where the kernel is loaded from:
#
#   diskette    a boot diskette that runtest.py makes, as for the first
#               boot
#   disk        the hard disk, with no diskette in the machine: the BIOS
#               starts the hard disk's boot block (usr/src/sys/i286stand),
#               and /boot loads /unix with nothing typed
#   disk:NAME   as disk, but the kernel is the file /sys/unix.  At
#               /boot's prompt the test types unix, which does not
#               exist, and after /boot's "no such file" it types NAME
#
# If the variable disk2 is set to CYLINDERS,HEADS,SECTORS[,TYPE], a
# blank second drive of that geometry is attached as the slave, and the
# test program writes its last sector.  TYPE is the second drive's BIOS
# drive type on a WD1003, or card:TYPE to put the second drive on an
# 8-bit card of its own instead (runtest.py).  If the variable biosf1 is
# set, the test presses F1 when the BIOS stops at a disk it cannot find.
# If the variable load is set, the test program also runs its forking
# process (load, init.c).  If the variable execload is set, the test
# program runs its processes that execute a program (execload, init.c).
# The variable swap is the size of the swap area in sectors, 6000 if it
# is not set.
#
# The tools that TOOLS_BOOT names build /boot, the boot blocks
# (usr/src/sys/i286stand), and the boot sector of the diskettes that
# runtest.py makes.
if [ "$TOOLS_BOOT" = native ]; then
    mk -C "$top/usr/src/sys/i286stand" TOOLS=native
else
    mk -C "$top/usr/src/sys/i286stand" TOOLS=cross
fi
cp "$stand/boot" boot
# The boot block reads a file's first four blocks through the inode's
# direct block numbers, and later blocks through an indirect block.
# That indirect-block code runs only if /boot is larger than four 1K
# blocks, so the test requires it to be.
[ $(wc -c < boot) -gt 4096 ]

diskboot() {
    name=$1 driver=$2 bus=$3 from=$4 options=$5
    shift 5
    printf $driver${disk2:+2} > disk
    cp "$kernel" unix.$name
    python3 -I "$top/tools/kpatch.py" unix.$name extlimit=384 "$@"
    (cat "$here/proto"; echo "f /etc/disk 644 disk") > proto.$name
    if [ -n "$load" ]; then
        echo "f /etc/load 644 disk" >> proto.$name
    fi
    if [ -n "$execload" ]; then
        echo "f /etc/execload 644 disk" >> proto.$name
    fi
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
        a=root.$name b=swap:${swap:-6000} d=2000 | tail -1)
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

# Case mem64: a 486 with 64 MB (CPU=486dx), more memory than a 286
# reaches.  Its BIOS reports 64512K above 1M, which is negative as a
# 16-bit int.  The machine boots from a diskette that holds /boot, the
# kernel, and root.fs as /miniroot, as the install diskette does.  /boot
# must load the miniroot, and the kernel must use only the memory below
# 16M: 640K, and 15M above 1M.  rdswap=29000 gives the swap area in
# memory all but about 400K of the memory above 1M.  So the test's
# processes get the memory just below 16M, and must swap.  Memory past
# 16M would be no use to them: a descriptor holds 24 bits of address,
# so a segment there would be the memory near 0, where the kernel is.
if want mem64; then
    cp "$kernel" unix.mem64
    python3 -I "$top/tools/kpatch.py" unix.mem64 rdswap=29000
    {
        echo "f /boot 644 boot"
        echo "f /unix 644 unix.mem64"
        echo "f /miniroot 644 root.fs"
    } > mem64.proto
    python3 -I "$top/tools/mkfs.py" -s 1440 mem64.proto mem64.img > /dev/null
    dd if="$stand/flboot.bin" of=mem64.img conv=notrunc 2> /dev/null
    CPU=486dx python3 -I "$top/tests/harness/runtest.py" --fda mem64.img \
        --until halting --boot $t-mem64
    grep -q ", miniroot 200K" "$top/obj/tests/$t-mem64/serial.txt"
    grep -q "^phys mem  = 16384000" "$top/obj/tests/$t-mem64/serial.txt"
    model $t-mem64 80486
fi

# Case wd: an IDE drive the size of a PC/AT's, with a PC partition
# table, which the machine boots from.  The BIOS runs the drive's first
# sector (mbr.s), which runs the system's boot block, which loads /boot.
# /boot loads the kernel and tells it the root is wd0a.  The drive
# addresses sectors by cylinder, head and sector, and moves 16 sectors
# per interrupt.  A second IDE drive is the slave, which the driver must
# find ready and identify.
if want wd; then
    (
        disk2=615,4,17
        diskboot wd wd xtide disk "-p"
    )
    grep -q "^wd1: 86B_HD01, 20 MB" "$top/obj/tests/$t-wd/serial.txt"
fi

# Case wdlba: a small drive with no partition table, so the whole drive
# is the system's.  The drive addresses sectors by number, and moves one
# sector per interrupt (wdmulti=1).  The BIOS runs the system's boot
# block directly.  At /boot's prompt the test types unix, which does not
# exist, and then wd(0,0)sys/unix.  forkswap=1 makes fork create every
# new process as it does when memory is too short even for the new
# process's user structure: the new process goes straight to the swap
# device, with its user structure built in a buffer.
if want wdlba; then
    diskboot wdlba wd xtide "disk:wd(0,0)sys/unix" "-g 1024,2,17" wdmulti=1 \
        forkswap=1
    grep -q "no such file" "$top/obj/tests/$t-wdlba/serial.txt"
fi

# Case wdbig: a 2.6 GB drive with the system's part at its end, from
# sector 5000000.  Those sector numbers do not fit in 16 bits, and their
# byte offsets do not fit in 31 bits.  The BIOS cannot read that far, so
# the kernel is loaded from a diskette.  wdtest=11 makes the driver
# ignore one interrupt and never give one command to the drive; the
# driver must detect both and carry on.  wdtest=11 also makes the driver
# tell the drive to write its cache when the kernel halts.  No drive in
# the emulator says it has a cache, but the drive accepts the command,
# so the driver must not print "cache not written".
if want wdbig; then
    diskboot wdbig wd ide diskette "-g 5400,16,63 -p -o 5000000" \
        wdtest=11 wdtimeout=5
    grep -q "wd0: lost interrupt" "$top/obj/tests/$t-wdbig/serial.txt"
    grep -q "wd0: timeout after 5 s" "$top/obj/tests/$t-wdbig/serial.txt"
    if grep -q "cache not written" "$top/obj/tests/$t-wdbig/serial.txt"; then
        exit 1
    fi
fi

# Case mfm: an ST-506 drive on the AT's own disk controller, a WD1003,
# with a PC partition table, which the machine boots from.  The machine
# is the AT clone (CPU=at), because the PS/2's BIOS does not boot from a
# WD1003.  An ST-506 drive cannot report its geometry, so the kernel
# takes the geometry from the BIOS's table entry for the drive type in
# the CMOS memory: type 9, with 15 heads, more heads than the controller
# reaches unless it is told.  A second ST-506 drive, of type 2, is the
# slave.  The BIOS's table entry for type 2 also says to precompensate
# writes from cylinder 300.  wdtest=15 makes the driver ignore one
# interrupt, never give one command to the drive, and ask for one
# sector that is not on the track.  The driver must detect the first two
# and carry on, and must have the drive recalibrate and retry the third.
# After the driver resets the drives, it must give them their geometry
# again.  When the kernel halts, both drives park their heads, and the
# driver tells them to write their caches.  A WD1003 refuses that
# command, and the driver must not report the refusal.
if want mfm; then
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
    # The message starts "wd0: sector 49: ", with some sector's number.
    # Those letters can come apart: what init is printing just then goes
    # out between them, from the port's FIFO of 16 letters.
    grep -q "error=10<noid>, recalibrating" "$serial"
    grep -q "^wd0: parked" "$serial"
    grep -q "^wd1: parked" "$serial"
    if grep -q "cache not written" "$serial"; then
        exit 1
    fi
fi

# Case mfm17: an ST-506 drive of type 17.  Every AT BIOS has types 1 to
# 14, and the CMOS memory gives a type past 14 in a byte of its own.
# The BIOS's table entry for type 17 also says to precompensate writes
# from cylinder 300.  The CMOS memory also says that drive 1 is of type
# 2, but there is no drive 1, as when a drive has failed.  The BIOS
# stops to report the missing drive, and continues when F1 is pressed,
# but then it can boot only from a diskette, so the kernel is loaded
# from a diskette.  The driver must find no drive 1 (init.c).
if want mfm17; then
    (
        CPU=at biosf1=1
        export CPU
        diskboot mfm17 wd mfm:17:2 diskette "-p -g 977,5,17"
    )
    grep -q "^wd0: BIOS type 17, 40 MB: 977 cylinders, 5 heads, 17 sectors" \
        "$top/obj/tests/$t-mfm17/serial.txt"
fi

# Case xtide1: an IDE drive on an XT-IDE rev 1 card.  The card is an
# 8-bit card at 0x300, with no interrupt line, that holds the high byte
# of the drive's data in a latch.  Nothing answers at the AT disk
# controller's ports.  The XTIDE Universal BIOS in the card's ROM boots
# the drive.  The kernel must find the card, identify which kind of card
# it is, and make the card's drive wd0, which /boot named as the root.
# The driver polls the drive's status where it would otherwise wait for
# an interrupt.  This is the slowest boot, because the card moves the
# data a byte at a time.  With the kernel built by the system's own
# compiler, the boot takes 108 of the 120 seconds a run is allowed by
# default, so this case is allowed 240.
if want xtide1; then
    (
        TIMEOUT=${TIMEOUT:-240}
        export TIMEOUT
        diskboot xtide1 wd card:rev1 disk "-p"
    )
    grep -q "^wd: XT-IDE rev 1 at 0x300" "$top/obj/tests/$t-xtide1/serial.txt"
fi

# Case xtide380: the same XT-IDE rev 1 card at 0x380, another address
# its switches can select, with the Universal BIOS set to look there, as
# the card's owner would set it (runtest.py).  The kernel must find the
# card at 0x380, past the ports it tries first, and the BIOS gives the
# kernel no hint of where the card is.
if want xtide380; then
    (
        TIMEOUT=${TIMEOUT:-240}
        export TIMEOUT
        diskboot xtide380 wd card:rev1:380 disk "-p"
    )
    grep -q "^wd: XT-IDE rev 1 at 0x380" "$top/obj/tests/$t-xtide380/serial.txt"
fi

# Case mfmxt: both controllers in one machine, the AT clone: an ST-506
# drive on the WD1003, with the root, and an IDE drive on an XT-IDE rev
# 1 card.  The kernel must number the card's drive after the WD1003's
# drive, as the BIOS does.  It must run the WD1003 by its interrupts and
# poll the card.
if want mfmxt; then
    (
        CPU=at disk2=615,4,17,card:rev1
        export CPU
        diskboot mfmxt wd mfm:9 disk "-p -g 900,15,17"
    )
    serial=$top/obj/tests/$t-mfmxt/serial.txt
    grep -q "^wd0: BIOS type 9, 112 MB" "$serial"
    grep -q "^wd: XT-IDE rev 1 at 0x300" "$serial"
    grep -q "^wd1: 86B_HD01, 20 MB" "$serial"
fi

# Cases xtide2, xtcf and lotech: the other 8-bit cards.  86Box has them
# only if they were added to it (tests/harness/86box-xtide.patch).  They
# have no ROM here, so the kernel is loaded from a diskette.
#
#	xtide2: an XT-IDE rev 2 has its registers at different ports
#	    from rev 1, and its latch next to the data register.
#	xtcf: an XT-CF card has its registers at different ports again,
#	    and connects only 8 of the drive's 16 data lines, so the
#	    drive must be in its 8-bit mode.  The card has two drives
#	    here.  wdtest=2 makes the driver never give one command to a
#	    drive; the driver must then reset the drives and put them in
#	    8-bit mode again.
#	lotech: a Lo-tech 8-bit IDE adapter uses the XT-CF's ports but
#	    connects all 16 data lines, so its drive must be left in
#	    16-bit mode.
if want cards; then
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
        boots=twenty-seven ;;
    *)
        echo "kernel: this 86Box has only the XT-IDE rev 1 card: three boots skipped"
        boots=twenty-four ;;
    esac
fi

# Case sd: a SCSI disk on an Adaptec adapter in its default setup, with
# a PC partition table, booted through the adapter's BIOS.  The disk's
# label says it is a SCSI disk, so /boot tells the kernel the root is
# sd0a.  bufshare=8 makes an eighth of the memory buffers, not a
# sixteenth: 128 buffers, so that some are left to hold file contents.
# The other cases that boot from a hard disk have 64 buffers, as a
# machine with 1 MB has.  ahatest=8 makes the driver handle a finished
# command only at the next clock tick.  Transfers then wait in the
# queue behind the one in progress, as on a real disk, and the driver
# sends several in one command, writes as well as reads, while more
# arrive.  The emulator's disk answers too quickly for any of that to
# happen otherwise.
if want sd; then
    diskboot sd sd scsi:330:11:5:0:DC000 disk "-p -g 20,64,32" bufshare=8 ahatest=8
    grep -q "^buffers   = 131072" "$top/obj/tests/$t-sd/serial.txt"
fi

# Case sdload: the SCSI disk again, for the test program's forking
# process (load, init.c).  With 384K above 1M there is room for about
# four of that process, and it makes thirty at once, so the swap area is
# larger here.  ahatest=8 makes each write to the swap device take a
# clock tick or more, as on a real disk, so the process spends most of
# its time writing its children there.
if want sdload; then
    (
        load=1 swap=16000 TIMEOUT=${TIMEOUT:-600}
        export TIMEOUT
        diskboot sdload sd scsi:330:11:5:0:DC000 disk "-p -g 20,64,32" ahatest=8
    )
fi

# Case sdexec: the SCSI disk again, for the test program's processes
# that execute a program (execload, init.c).  There is room for about
# nine of them, and twenty run at once.  expandswap=1 makes each process
# that needs new memory for a segment ask the swapper to put it out
# first.  The segment already has its new size and not yet its new
# memory, so the swapper must refuse: a process put out then would have
# memory freed that is not its own.  ahatest=8 again makes each write
# to the swap device take a clock tick or more.
if want sdexec; then
    (
        execload=1 swap=16000 TIMEOUT=${TIMEOUT:-1500}
        export TIMEOUT
        diskboot sdexec sd scsi:330:11:5:0:DC000 disk "-p -g 20,64,32" \
            ahatest=8 expandswap=1
    )
fi

# Case sdlost: a 2.6 GB SCSI disk with the system's part at its end, at
# a different SCSI id, on an adapter set up differently, with its BIOS
# off.  The kernel is loaded from a diskette, and the diskette does not
# tell the kernel where the root is.  diskroot=512, the device number of
# sd0a, tells the kernel instead.  ahatest=7 makes the driver ignore
# one interrupt and never give one command to the adapter; the driver
# must detect both and carry on.  ahatest=7 also makes the first command
# that carries several transfers fail every time it is tried, so the
# driver must then send each of those transfers by itself.  For the
# command it never gave, the driver resets the adapter and the SCSI bus.
# An 86Box with tests/harness/86box-aha.patch then sets the adapter's
# flag that says the bus was reset, and the driver must carry on.
if want sdlost; then
    diskboot sdlost sd scsi:334:10:6:5:0 diskette "-g 2600,64,32 -p -o 5000000" \
        diskroot=512 ahatest=7 ahatimeout=5
    grep -q "aha: lost interrupt" "$top/obj/tests/$t-sdlost/serial.txt"
    grep -q "aha: timeout after 5 s" "$top/obj/tests/$t-sdlost/serial.txt"
    grep -q "sd0: [0-9]*-block command failed" "$top/obj/tests/$t-sdlost/serial.txt"
    grep -q "^buffers   = 65536" "$top/obj/tests/$t-sdlost/serial.txt"
fi

# The next two cases are the probes of the disk drivers, which run before
# the network starts.  The kernel is loaded with its RAM disk, as on the
# first boot, and each boot ends once the network has started.
#
#       within NAME MS
#
# checks that on case NAME's boot, by the emulator's clock (--mark), the
# kernel got from its first line to "attaching lo0" in under MS ms.
within() {
    awk -v ms=$2 '$3 == "2.11" && !s { s = $1 } $3 == "attaching" { e = $1 }
        END { exit !(s && e && e - s < ms) }' "$top/obj/tests/$t-$1/marks.txt"
}

# Case wdghost: a second IDE drive that shows ready but never takes the
# identify command, as when an old drive alone on its cable gives its own
# status for a second drive that is not there.  wdtest=16 makes the
# driver never give the second drive the command, and 86Box's second
# drive shows ready.  Since that drive is never busy, the driver must
# give up on it after 2,000 reads of its status, not wait 400,000 reads
# for an answer: several seconds.  The BIOS gives drive 1 no type, so the
# driver must find no wd1.  The kernel must get to "attaching lo0" in
# under 1 s.
if want wdghost; then
    cp unix unix.wdghost
    python3 -I "$top/tools/kpatch.py" unix.wdghost wdtest=16
    for f in ghost.img ghost-2.img; do
        rm -f $f
        dd if=/dev/zero of=$f bs=512 count=0 seek=41820 2>/dev/null
    done
    python3 -I "$top/tests/harness/runtest.py" --hd ghost.img,615,4,17,ide \
        --hd2 ghost-2.img,615,4,17 --end "no Ethernet card found" \
        --mark 0 --boot $t-wdghost unix.wdghost root.fs
    grep -q "^wd0: 86B_HD00, 20 MB" "$top/obj/tests/$t-wdghost/serial.txt"
    if grep -q "^wd1:" "$top/obj/tests/$t-wdghost/serial.txt"; then
        exit 1
    fi
    within wdghost 1000
fi

# Case ahaport: the Adaptec's probe meets ports where something other
# than an adapter answers, as on a machine whose empty ports do not read
# 0xFF.  ahaports makes the probe look first at the parallel port's data
# latch, 0x3BC, which lp0 left at 0, and then at the parallel port's
# status, 0x3BD.  The probe must read each port and pass on, without
# writing a reset there and waiting for an adapter: that wait took 17 s
# a port on a 25 MHz 286.  The kernel must get to "attaching lo0" in
# under 2 s.
if want ahaport; then
    cp unix unix.ahaport
    python3 -I "$top/tools/kpatch.py" unix.ahaport ahaports=0x3BC ahaports+2=0x3BD
    python3 -I "$top/tests/harness/runtest.py" --end "no Ethernet card found" \
        --mark 0 --boot $t-ahaport unix.ahaport root.fs
    within ahaport 2000
fi

# The next three cases boot the PS/2 Model 50 (CPU=m50), whose cards are
# Micro Channel ones, from its hard disk.
#
#       mcaboot NAME DRIVER BUS "MKDISK OPTIONS"
mcaboot() {
    (
        CPU=m50
        export CPU
        diskboot $1 $2 $3 disk "$4"
    )
}

# Case mcawd: an IDE disk on a McIDE, which the driver must run as it does
# the AT's controller.  The card's BIOS is the XTIDE Universal BIOS, and it
# starts the disk's first sector itself.
if want mcawd; then
    mcaboot mcawd wd ide "-p -g 615,4,17"
fi

# Case mcasd: a SCSI disk on an AHA-1640, which the driver must name.  The
# PS/2's own BIOS starts the disk's first sector (mbr.s) here, and it does
# so with DL 0 and not the drive's number, 80h.
if want mcasd; then
    mcaboot mcasd sd scsi:330:15:5:0:DC000 "-p -g 20,64,32"
    grep -q "^aha: AHA-1640 at 0x330 irq 15 dma 5 id 7" \
        "$top/obj/tests/$t-mcasd/serial.txt"
fi

# Case mcawhole: the SCSI disk again with no partition table, so that the
# PS/2's BIOS starts the system's boot block (hdboot.s) with DL 0.  The
# adapter is set differently, with bus arbitration level 3, which is not
# one of the 1542's DMA channels.
if want mcawhole; then
    mcaboot mcawhole sd scsi:230:11:3:0:DC000 "-g 20,64,32"
    grep -q "^aha: AHA-1640 at 0x230 irq 11 dma 3 id 7" \
        "$top/obj/tests/$t-mcawhole/serial.txt"
fi

# The last three cases are the network cards' settings.  Each boot ends
# when the test program starts, after the drivers have printed what they
# found.  The variables are changed in the kernel's file, as the manual
# says to change them (ne(4), ec(4)).
#
#       netcard NAME CARD VARIABLE=VALUE ...
netcard() {
    name=$1 card=$2
    shift 2
    cp unix unix.$name
    python3 -I "$top/tools/kpatch.py" unix.$name "$@"
    python3 -I "$top/tests/harness/runtest.py" --end "init: started" \
        --net $card --boot $t-$name unix.$name root.fs
}

# Case neirq: an NE2000 on IRQ 3, with neirq=5.  The driver must take the
# IRQ it is given, and not look for the card's own.
if want neirq; then
    netcard neirq ne2k8:300:3 neirq=5
    grep -q "^ne0 at 0x300 irq 5: " "$top/obj/tests/$t-neirq/serial.txt"
fi

# Case ecaui: a 3C503, with ecirq=3 and ecaui=1.  The driver must use IRQ
# 3, where it would choose 5, and the card's AUI connector.
if want ecaui; then
    netcard ecaui 3c503 ecirq=3 ecaui=1
    grep -q "^ec0 at 0x300 irq 3: .*, AUI" "$top/obj/tests/$t-ecaui/serial.txt"
fi

# Case mcaep: a 3C529 in the Model 50, set to port 0xA00 and IRQ 10.  The
# driver must read both from the card's slot.  This Model 50 has 2 MB, so
# the swap area in memory is smaller here.
if want mcaep; then
    netcard mcaep 3c529:A00:10 rdswap=1000
    grep -q "^ep0 at 0xA00 irq 10: .*, BNC" "$top/obj/tests/$t-mcaep/serial.txt"
fi

if [ -n "$ONLY" ]; then
    echo "kernel: the boots asked for passed: $ONLY"
else
    echo "kernel: all $boots boots passed"
fi

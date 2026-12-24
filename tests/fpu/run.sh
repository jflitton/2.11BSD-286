#!/bin/sh
# Test the 287 and the kernel's emulator of it (usr/src/sys/i286/fpsim.c).
# The system boots three times: on the PS/2 with its 287, and twice on
# the PS/2 with none (FPU=none, tests/harness/runtest.py).  The 287 is
# 86Box's softfloat one (FPU=softfloat), which works out each result to
# the bit, as a 287 does.  The emulator has a fast path in assembly for
# the instructions and operands that compiled programs use most
# (mch_fpsim.s), and C for everything.  The third boot's kernel has
# fpslow set (tools/kpatch.py), which keeps the emulator from the fast
# path, so there the C runs every instruction.
#
# On each boot root runs fpu.sh, which prints what
# the kernel found, compiles fpcheck.c and runs it, and has awk make
# /dev/fd and the ptys as MAKEDEV does.  fpcheck prints its results as
# the bits of each double.  Besides what compiled programs do, fpcheck
# runs each arithmetic instruction in each of its forms on infinities
# and zeros, and tries a store through the null selector, which must be
# a segmentation violation.  fpcheck's output and awk's must be identical
# on all three boots, and match `expected`.  The kernel must find the
# 287 on the first boot, and emulate it on the others, where vmstat
# counts the traps to the emulator.
#
# Last, fpu.sh runs fpwait for three seconds.  fpwait is a code segment
# of 64K that holds one FNOP and then nothing but WAIT instructions, so
# the emulator never comes to an instruction that is not the 287's.
# The emulator runs a process's 287 instructions one after another
# without leaving the kernel, and must still let other processes run:
# fpu.sh's next line must come out.
#
# TOOLS, TOOLS_KERNEL and TOOLS_PROGRAMS are as in tests/system
# (tests/harness/system.sh).
#
# Run from the top of the repository after `. tools/env.sh`.
set -e
if [ "$EMU" = qemu ]; then
    echo "tests/fpu needs 86Box: it takes the 287 out of a PS/2" >&2
    exit 2
fi
top=$(cd "$(dirname "$0")/../.." && pwd)
here=$top/tests/fpu
. "$top/tests/harness/system.sh"
buildsys
proto=$top/obj/build/root.proto
if [ "$TOOLS_PROGRAMS" = native ]; then
    proto=$top/obj/nbuild/root.proto
fi

# Every boot runs, whatever an earlier one gave, so that one run shows
# all that is wrong.
bad=
for fpu in 287 none slow; do
    out=$top/obj/tests/fpu-$fpu$case
    mkdir -p "$out"
    cd "$out"
    # fpwait: the header (h/exec.h), a code segment and a data segment,
    # with the stack that a program must have.
    python3 -I -c 'import struct, sys
code = b"\xd9\xd0" + b"\x9b" * 65534
open(sys.argv[1], "wb").write(
    struct.pack("<8H2L", 0x0286, 1, 2, 1, 0, 2, 256, 1, 0, 0)
    + struct.pack("<2H2L", 1, 0, len(code), len(code))
    + struct.pack("<2H2L", 2, 0, 2, 2) + code + b"\0\0")' fpwait
    cp "$proto" root.proto
    if [ $fpu = slow ]; then
        cp "$kernel" unix
        python3 -I "$top/tools/kpatch.py" unix fpslow=1
        sed "s,^\(f /unix [^ ]*\) .*,\1 $out/unix," "$proto" > root.proto
    fi
    echo "f /root/fpwait 755 $out/fpwait" >> root.proto
    echo "f /root/fpu.sh 644 $here/fpu.sh" >> root.proto
    echo "f /root/fpcheck.c 644 $here/fpcheck.c" >> root.proto
    echo "f /root/fpcw.s 644 $here/fpcw.s" >> root.proto
    python3 -I "$top/tools/mkfs.py" -s 24000 root.proto root.fs >/dev/null
    geometry=$(python3 -I "$top/tools/mkdisk.py" -p -g 977,5,17 \
        -b "$stand/hdboot.bin" -m "$stand/mbr.bin" fpu.img \
        a=root.fs b=swap:4000 | tail -1)
    case $fpu in
    287) machine=softfloat ;;
    none|slow) machine=none ;;
    esac
    said="FPU=$machine"
    if [ $fpu = slow ]; then
        said="$said and fpslow set"
    fi
    rm -f serial.txt
    ended=yes
    CPU=fast FPU=$machine TIMEOUT=${TIMEOUT:-1800} \
        python3 -I "$top/tests/harness/runtest.py" \
        --hd fpu.img,$geometry,xtide \
        --type "login: " root \
        --type "# " 'sh /root/fpu.sh; echo "@ex""it 00"' \
        --boot fpu-$fpu$case || ended=no
    tr -d '\r' < serial.txt > all
    if [ $ended = no ] && grep -q '^== wait$' all &&
        ! grep -q '^== count$' all; then
        echo "fpu: with $said, the system stopped while fpwait ran" >&2
        echo "== count" >> all
    fi
    sed -n '/^== fpcheck$/,/^== count$/p' all > got
    sed -n '/^== fpu$/,/^== fpcheck$/p' all > found
    sed -n '/^== count$/,/^== end$/p' all > count
    if ! diff "$here/expected" got; then
        echo "fpu: with $said, the output differs from $here/expected" >&2
        bad=yes
        continue
    fi
    case $fpu in
    287) want='hw.floatingpoint = 1
npx0: at 0xf0 irq 13' ;;
    none|slow) want='hw.floatingpoint = 0
npx0: not found, emulated' ;;
    esac
    if [ "$(sed -e '1d' -e '$d' found)" != "$want" ]; then
        echo "fpu: with $said, the kernel said:" >&2
        cat found >&2
        bad=yes
        continue
    fi
    n=$(awk '/floating point simulator faults/ { print $1 }' count)
    case $fpu in
    287) [ "$n" = 0 ] ;;
    none|slow) [ "${n:-0}" -gt 0 ] ;;
    esac || {
        echo "fpu: with $said, vmstat counted ${n:-no} traps to the emulator" >&2
        bad=yes
    }
    if [ $ended = no ]; then
        echo "fpu: with $said, the run did not end" >&2
        bad=yes
    fi
done
[ -z "$bad" ]
echo "fpu: fpcheck and awk gave the same results with the 287, with the" \
    "kernel's emulator of it, and with the emulator's C alone"

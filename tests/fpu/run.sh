#!/bin/sh
# Test the 287 and the kernel's emulator of it (usr/src/sys/i286/fpsim.c).
# The system boots twice: on the PS/2 with its 287, and on the PS/2 with
# none (FPU=none, tests/harness/runtest.py).  The 287 is 86Box's
# softfloat one (FPU=softfloat), which works out each result to the
# bit, as a 287 does.  Each time root runs fpu.sh, which prints what the
# kernel found, compiles fpcheck.c and runs it, and has awk make
# /dev/fd and the ptys as MAKEDEV does.  fpcheck prints its results as
# the bits of each double.  Its output and awk's must be the same from
# both machines, and as `expected` has them.  The kernel must find the
# 287 on the first machine, and emulate it on the second, where vmstat
# counts the traps to the emulator.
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

for fpu in 287 none; do
    out=$top/obj/tests/fpu-$fpu$case
    mkdir -p "$out"
    cd "$out"
    cp "$proto" root.proto
    echo "f /root/fpu.sh 644 $here/fpu.sh" >> root.proto
    echo "f /root/fpcheck.c 644 $here/fpcheck.c" >> root.proto
    echo "f /root/fpcw.s 644 $here/fpcw.s" >> root.proto
    python3 -I "$top/tools/mkfs.py" -s 24000 root.proto root.fs >/dev/null
    geometry=$(python3 -I "$top/tools/mkdisk.py" -p -g 977,5,17 \
        -b "$stand/hdboot.bin" -m "$stand/mbr.bin" fpu.img \
        a=root.fs b=swap:4000 | tail -1)
    case $fpu in
    287) machine=softfloat ;;
    none) machine=none ;;
    esac
    CPU=fast FPU=$machine TIMEOUT=${TIMEOUT:-1800} \
        python3 -I "$top/tests/harness/runtest.py" \
        --hd fpu.img,$geometry,xtide \
        --type "login: " root \
        --type "# " 'sh /root/fpu.sh; echo "@ex""it 00"' \
        --boot fpu-$fpu$case
    tr -d '\r' < serial.txt > all
    sed -n '/^== fpcheck$/,/^== count$/p' all > got
    sed -n '/^== fpu$/,/^== fpcheck$/p' all > found
    sed -n '/^== count$/,/^== end$/p' all > count
    if ! diff "$here/expected" got; then
        echo "fpu: with FPU=$machine, what ran is not as $here/expected has it" >&2
        exit 1
    fi
    case $fpu in
    287) want='hw.floatingpoint = 1
npx0: at 0xf0 irq 13' ;;
    none) want='hw.floatingpoint = 0
npx0: not found, emulated' ;;
    esac
    if [ "$(sed -e '1d' -e '$d' found)" != "$want" ]; then
        echo "fpu: with FPU=$machine, the kernel said:" >&2
        cat found >&2
        exit 1
    fi
    n=$(awk '/floating point simulator faults/ { print $1 }' count)
    case $fpu in
    287) [ "$n" = 0 ] ;;
    none) [ "${n:-0}" -gt 0 ] ;;
    esac || {
        echo "fpu: with FPU=$machine, vmstat counted ${n:-no} traps to the emulator" >&2
        exit 1
    }
done
echo "fpu: fpcheck and awk gave the same results with the 287 and with the kernel's emulator of it"

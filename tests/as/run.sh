#!/bin/sh
# Test the system's assembler (usr/src/bin/as/i286) against NASM, whose
# syntax it reads.  Each is given the same files, and the two outputs
# must match (objcmp.py): the text and data byte for byte, and the
# relocations and symbols in their effect.  Nothing is run, and no
# emulator is needed.
#
# The files are:
# - all.s, which has every instruction the assembler knows, with each
#   form its operands can take, and every directive;
# - the boot blocks, assembled to flat images by each (as -b, nasm -f
#   bin), /boot's start-up code, and memtest;
# - the C library's own assembly, with the start-up code, for each
#   model;
# - the system call stubs as the library's mkstubs writes them, for
#   each model;
# - the kernel's assembly;
# - the assembly the system's C compiler writes for the programs of
#   tests/ccom, in each model, both as its second pass leaves it and
#   after the object code improver.
#
# If a jump is one byte too far for the short form in NASM's layout but
# not in the assembler's, NASM keeps the long form and the assembler uses
# the short one, so the outputs differ.  No file here has such a jump.
#
# Run from the top of the repository after `. tools/env.sh`.
set -e
top=$(cd "$(dirname "$0")/../.." && pwd)
here=$top/tests/as
out=$top/obj/tests/as
libc=$top/usr/src/lib/libc/i286
as=$top/obj/host/ccom/as
mkdir -p "$out/stubs"
make -s -C "$top/usr/src/lib/ccom/i286" host

n=0
bad=0
# both FILE [FLAG ...]: assemble FILE with each assembler, passing the
# flags, and compare the objects
both() {
    src=$1
    shift
    n=$((n + 1))
    rm -f "$out/cmp"
    if nasm -f obj "$@" -o "$out/n.o" "$src" &&
        "$as" "$@" -o "$out/a.o" "$src" &&
        python3 -I "$here/objcmp.py" "$out/n.o" "$out/a.o" > "$out/cmp" 2>&1
    then
        return
    fi
    bad=$((bad + 1))
    echo "BAD $src $*"
    [ ! -f "$out/cmp" ] || cat "$out/cmp"
}

# image FILE: assemble FILE to a flat image with each (nasm -f bin,
# as -b).  The images must match byte for byte.
image() {
    n=$((n + 1))
    if nasm -f bin -o "$out/n.bin" "$1" && "$as" -b -o "$out/a.bin" "$1" &&
        cmp "$out/n.bin" "$out/a.bin"
    then
        return
    fi
    bad=$((bad + 1))
    echo "BAD $1 -b"
}

both "$here/all.s"
# the boot blocks, /boot's start-up, and memtest
for f in fdboot mbr hdboot; do
    image "$top/usr/src/sys/i286stand/$f.s"
done
both "$top/usr/src/sys/i286stand/srt0.s"
both "$top/usr/src/sys/i286stand/memtest.s"
for f in $(find "$libc" -name '*.s' | sort); do
    both "$f" -I "$libc/crt/"
    both "$f" -I "$libc/crt/" -DFAR
    both "$f" -I "$libc/crt/" -DFAR -DFARDATA
done
# ve's assembly: ve is the only program with assembly of its own
both "$top/usr/src/local/ve/fmem.s" -I "$libc/crt/"
both "$top/usr/src/local/ve/fmem.s" -I "$libc/crt/" -DFAR
${HOSTCC:-cc} -std=gnu89 -w -o "$out/mkstubs" "$libc/sys/mkstubs.c"
for m in s m l; do
    rm -rf "$out/stubs/$m"
    mkdir -p "$out/stubs/$m"
    "$out/mkstubs" -m $m -d "$out/stubs/$m" \
        "$libc/sys/syscalls.tab" "$top/usr/include/syscall.h"
    for f in "$out/stubs/$m"/*.s; do
        both "$f"
    done
done
# the kernel's assembly, which has segments beyond the text, data and
# bss, groups of them (NET_GROUP), and uses most of NASM's preprocessor
for f in "$top"/usr/src/sys/i286/mch_*.s; do
    both "$f" -I "$top/usr/src/sys/i286/" -DFAR
done
for f in "$top"/tests/ccom/t_*.c "$top/tests/ccom/prog.c"; do
    b=$(basename "$f" .c)
    for m in s m l; do
        for o in "" -O; do
            "$top/tools/ncc" -S $o -m$m -DMEDIUM=0 -o "$out/$b.s" "$f"
            both "$out/$b.s"
        done
    done
done
echo "as: $n files, $bad not as NASM has them"
[ $bad = 0 ]

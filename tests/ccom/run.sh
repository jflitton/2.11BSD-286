#!/bin/sh
# Test the system's own C compiler (usr/src/lib/ccom, and for the 286
# usr/src/lib/ccom/i286).  Compile the tests here with it, as built for
# this machine (tools/ncc), and run the generated code in an emulator
# (tests/harness/runtest.py).
#
# Each t_NAME.c has a function t_NAME that works out values.  It passes
# each value, with the value it ought to be, to check or lcheck in
# support.c.  A check is identified by the line it is on.  support.c and
# the printing code are compiled as the harness compiles any program
# (TOOLS_PROGRAMS, tests/harness/runtest.py): by the system's own
# compiler too, unless that is cross.  When the system's compiler builds
# support.c, far.s supplies the two far functions that it cannot make in
# the small model.  The tests run in real mode, with nothing under them,
# as one program, so a name that is not static must belong to one test
# only.  They are run twice: as the compiler's two passes leave them,
# and after the object code improver (tools/ncc -O).  t_nd.c is compiled
# with -nd=ND, so that its DS is not SS, as in the kernel's network
# code.  It is entered through nd.s, which sets its DS.
#
# ssnear.c is not run.  It is compiled with -nd=ND to check the warning
# the compiler gives for a pointer into SS made near, on the lines
# marked for it.
#
# Then prog.c, a program that uses the C library and the system, is
# compiled with the compiler for the small, medium and large models.  It
# is assembled by the system's assembler and linked by its linker
# (tools/cc -ccom) with the library those tools built (obj/nlib).  The
# kernel is booted from a RAM disk on which /etc/init is init.c.  init
# runs the three programs, and the tests above as one large-model
# program.  There support.c is compiled with the tests by the same
# compiler, and prints with the C library's printf, since there is no
# harness under them.  init also runs the compiler there, as the
# compiler compiled itself: the two passes on prog.c as the preprocessor
# left it, and the object code improver on the assembly for prog.c.
# What each writes on the system must match what it wrote here.
#
# usage: run.sh [NAME ...]	those tests alone; without, all of them
#				and then init.c
#
# With REF=1 the tests, and support.c with them, are compiled by the
# cross compiler instead.  This shows whether a test is itself right.
# init.c is booted with the kernel that TOOLS and TOOLS_KERNEL choose
# (tests/harness/system.sh), in obj/tests/ccom-init-n, or -nk, if that
# kernel is built by the system's own tools.
# Run from the top of the repository after `. tools/env.sh`.
set -e
top=$(cd "$(dirname "$0")/../.." && pwd)
here=$top/tests/ccom
out=$top/obj/tests/ccom
crt=$top/usr/src/lib/libc/i286/crt
mkdir -p "$out/src" "$out/boot"
make -s -C "$top/usr/src/lib/ccom/i286" host

# Check the warning the compiler gives, when SS is not DS, for a pointer
# into SS made near.  ssnear.c is compiled, not run.  Each of its lines
# that ends with NEAR must draw the warning once, and no other line may.
(cd "$here" && "$top/tools/ncc" -S -nd=ND -o "$out/src/ssnear.s" ssnear.c) \
    2> "$out/src/ssnear.log"
got=$(sed -n 's/^ssnear.c:\([0-9]*\): warning: pointer into SS made near.*/\1/p' \
    "$out/src/ssnear.log" | tr '\n' ' ')
want=$(grep -n 'NEAR \*/$' "$here/ssnear.c" | cut -d: -f1 | tr '\n' ' ')
if [ "$got" != "$want" ]; then
    echo "ccom: ssnear.c: pointers into SS made near on lines $got," \
        "not $want" >&2
    exit 1
fi

[ -z "$REF" ] || export TOOLS_PROGRAMS=cross
far=
[ "${TOOLS_PROGRAMS:-${TOOLS:-native}}" != native ] || far=$here/far.s
all=
if [ $# -eq 0 ]; then
    all=yes
    set -- $(cd "$here" && ls t_*.c | sed 's/^t_//; s/\.c$//')
fi
{
    for t; do echo "extern int t_$t();"; done
    echo "struct test { char *name; int (*fn)(); } tests[] = {"
    for t; do echo "	{ \"$t\", t_$t },"; done
    echo "	{ 0, 0 }"
    echo "};"
} > "$out/src/tests.c"
for o in "" -O; do
    srcs=
    for t; do
        if [ -n "$REF" ]; then
            cp "$here"/*.h "$out/src"
            cp "$here/t_$t.c" "$out/src/t_$t.c"
            srcs="$srcs $out/src/t_$t.c"
        elif [ $t = nd ]; then
            # (Its pointers into SS made near are on purpose.  ssnear.c
            # tests the warning for them.)
            "$top/tools/ncc" -S $o -nd=ND -DND -I"$here" \
                -o "$out/src/t_$t.s" "$here/t_$t.c" 2> "$out/src/t_nd.log" ||
                { cat "$out/src/t_nd.log" >&2; exit 1; }
            grep -v 'pointer into SS made near' "$out/src/t_nd.log" >&2 ||
                true
            srcs="$srcs $out/src/t_$t.s $here/nd.s"
        else
            "$top/tools/ncc" -S $o -o "$out/src/t_$t.s" "$here/t_$t.c"
            srcs="$srcs $out/src/t_$t.s"
        fi
    done
    python3 -I "$top/tests/harness/runtest.py" ccom$o \
        "$top/tests/harness/printf.c" "$here/support.c" "$out/src/tests.c" \
        $srcs $far "$crt/i4m.s" "$crt/i4d.s" "$crt/chp.s"
    [ -z "$REF" ] || break
done

if [ -z "$all" ] || [ -n "$REF" ]; then
    exit 0
fi
if [ "$EMU" = qemu ]; then
    echo "tests/ccom: init.c needs 86Box: the kernel is for a 286" >&2
    exit 2
fi
. "$top/tests/harness/system.sh"
if [ "$TOOLS_KERNEL" = native ]; then
    mk -C "$top/usr/src/sys/PC" TOOLS=native
else
    mk -C "$top/usr/src/sys/PC" TOOLS=cross
    case=
fi
mk -C "$top/usr/src/lib/libc/i286" TOOLS=native
cd "$out/boot"
"$top/tools/cc" -ccom -o init "$here/init.c"
"$top/tools/cc" -ccom -DMEDIUM=0 -o small "$here/prog.c"
"$top/tools/cc" -ccom -mm -DMEDIUM=1 -o medium "$here/prog.c"
"$top/tools/cc" -ccom -ml -DMEDIUM=1 -DLARGE=1 -o large "$here/prog.c"
"$top/tools/cc" -ccom -ml -Dputc=putchar -I"$here" -o tlarge \
    "$here/support.c" "$out/src/tests.c" $(for t; do echo "$here/t_$t.c"; done)
c2=$top/usr/src/lib/c2/i286
"$top/tools/cc" -ccom -o c2 "$c2/c20.c" "$c2/c21.c"
# The compiler's two passes, compiled by the compiler itself.  The first
# pass is built from upstream's sources alone, with its own outcode and
# error.
c0=$top/usr/src/lib/ccom
"$top/tools/cc" -ccom -Di286 -I"$c0" -o c0 "$c0/c00.c" "$c0/c01.c" \
    "$c0/c02.c" "$c0/c03.c" "$c0/c04.c" "$c0/c05.c" "$c0/ansi.c"
"$top/tools/cc" -ccom -Di286 -I"$c0/i286" -o c1 "$c0/i286/c10.c" \
    "$c0/i286/c11.c" "$c0/i286/c12.c" "$c0/i286/c13.c" "$c0/i286/c14.c" \
    "$c0/i286/c15.c"
"$top/tools/ncc" -E -DMEDIUM=0 -o prog.i "$here/prog.c"
"$top/tools/ncc" -S -DMEDIUM=0 -o prog.s "$here/prog.c"
"$top/obj/host/ccom/c2" prog.s prog.want
cp "$here/proto" proto
python3 -I "$top/tools/mkfs.py" -s 800 proto root.fs
python3 -I "$top/tests/harness/runtest.py" --until halting \
    --boot ccom-init$case "$kernel" root.fs

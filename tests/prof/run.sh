#!/bin/sh
# Test profiling on the system: cc -p, mcrt0.o, the profiling C library
# and prof.  Logged in as root, the test runs prof.sh, which compiles
# t.c with cc -p and runs the program, which writes mon.out.  prof
# then says how many times each
# function was called: the program's own functions, one static function
# (which only prof -a lists), abs from the C library (written in C) and
# getpid (a system call stub).  The same objects linked without -p must
# write no mon.out.  cc -p with the medium model must be refused.
# f77 -p must profile a Fortran program the same way.  The output must
# match `expected`, which was worked out by hand from the programs.
# `expected` holds the call counts but not the times; it records only
# that fib had some time.
#
# TOOLS, TOOLS_KERNEL and TOOLS_PROGRAMS work as in tests/system
# (tests/harness/system.sh).
#
# Run from the top of the repository after `. tools/env.sh`.
set -e
if [ "$EMU" = qemu ]; then
    echo "tests/prof needs 86Box: the kernel is for a 286" >&2
    exit 2
fi
top=$(cd "$(dirname "$0")/../.." && pwd)
here=$top/tests/prof
. "$top/tests/harness/system.sh"
out=$top/obj/tests/prof$case
mkdir -p "$out"
buildsys
proto=$top/obj/build/root.proto
if [ "$TOOLS_PROGRAMS" = native ]; then
    proto=$top/obj/nbuild/root.proto
fi
cd "$out"

cp "$proto" root.proto
for f in prof.sh t.c f.f; do
    echo "f /root/$f 644 $here/$f"
done >> root.proto
python3 -I "$top/tools/mkfs.py" -s 24000 root.proto root.fs >/dev/null

geometry=$(python3 -I "$top/tools/mkdisk.py" -p -g 977,5,17 \
    -b "$stand/hdboot.bin" -m "$stand/mbr.bin" prof.img \
    a=root.fs b=swap:4000 | tail -1)
TIMEOUT=${TIMEOUT:-1200} python3 -I "$top/tests/harness/runtest.py" \
    --hd prof.img,$geometry,xtide \
    --type "login: " root \
    --type "# " 'sh /root/prof.sh; echo "@ex""it 00"' \
    --boot prof$case

# The system's output from "== cc -p" to "== end".
tr -d '\r' < serial.txt | sed -n '/^== cc -p$/,/^== end$/p' > got
if ! diff "$here/expected" got; then
    echo "prof: the system's output differs from $here/expected" >&2
    exit 1
fi
echo "prof: cc -p, f77 -p and prof gave the expected output"

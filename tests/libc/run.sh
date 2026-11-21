#!/bin/sh
# Test the C library: build it, build a test program with it as
# /etc/init on a RAM disk, and boot the kernel with that
# (usr/src/lib/libc/i286, tests/libc/init.c).
#
# NATIVE_PROGRAMS, or CCOM=1, says whether the library and the test
# programs are compiled by the system's own compiler (tools/cc -ccom) or
# the cross compiler, NATIVE_KERNEL which kernel boots, and NATIVE both
# (tests/harness/system.sh).
# Run from the top of the repository after `. tools/env.sh`.
set -e
if [ "$EMU" = qemu ]; then
    echo "tests/libc needs 86Box: the kernel is for a 286" >&2
    exit 2
fi
top=$(cd "$(dirname "$0")/../.." && pwd)
here=$top/tests/libc
if [ -n "$CCOM" ]; then
    NATIVE_PROGRAMS=1
fi
. "$top/tests/harness/system.sh"
name=libc$case
cc="$top/tools/cc $ccflag"
out=$top/obj/tests/$name
mkdir -p "$out"
buildbase

cd "$out"
# Build each program for the small model, for the medium model as
# NAME-m, with its code packed into 8K segments so that there are
# several, and likewise for the large model as NAME-l.
cp "$here/proto" proto
for p in init echoargs; do
    $cc -o $p "$here/$p.c"
    $cc -mm -packcode 8192 -o $p-m "$here/$p.c"
    $cc -ml -packcode 8192 -o $p-l "$here/$p.c"
done
# The library reads users from master.passwd (or its ndbm form, which
# this file system lacks), and error messages from syserrlst.
cat > passwd <<'END'
root::0:0:The Super User:/:/bin/sh
test::9:20:A Test:/usr/test:/bin/csh
END
cat > master.passwd <<'END'
root::0:0::0:0:The Super User:/:/bin/sh
test::9:20::0:0:A Test:/usr/test:/bin/csh
END
python3 -I "$top/tools/mkerrlst.py" "$top/usr/src/usr.lib/liberrlst/errlst.c" syserrlst
cat > group <<'END'
wheel:*:0:root
staff:*:20:test
END
python3 -I "$top/tools/mkfs.py" -s 600 proto root.fs
python3 -I "$top/tests/harness/runtest.py" --until halting \
    --boot $name "$kernel" root.fs

#!/bin/sh
# Test the C library: build it, build a test program with it as
# /etc/init on a RAM disk, and boot the kernel with that
# (usr/src/lib/libc/i286, tests/libc/init.c).
# Run from the top of the repository after `. tools/env.sh`.
set -e
if [ "$EMU" = qemu ]; then
    echo "tests/libc needs 86Box: the kernel is for a 286" >&2
    exit 2
fi
top=$(cd "$(dirname "$0")/../.." && pwd)
here=$top/tests/libc
out=$top/obj/tests/libc
mkdir -p "$out"

make -s -C "$top/usr/src/sys/PC" | grep -v '^cc \|^as ' || true
make -s -C "$top/usr/src/lib/libc/i286" | grep -v '^cc \|^as \|^wlib ' || true

cd "$out"
# Each for the small model, and for the medium as NAME-m, its code packed
# into segments of 8K so that there are several.
for p in init echoargs; do
    "$top/tools/cc" -o $p "$here/$p.c"
    "$top/tools/cc" -mm -packcode 8192 -o $p-m "$here/$p.c"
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
cp "$here/proto" proto
python3 -I "$top/tools/mkfs.py" -s 400 proto root.fs
python3 -I "$top/tests/harness/runtest.py" --until halting \
    --boot libc "$top/obj/PC/unix" root.fs

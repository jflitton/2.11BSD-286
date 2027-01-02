#!/bin/sh
# Test pkg, built for the host, against repositories that
# tools/pkg-build.py and tools/pkg-repo.py make and a server on the host
# serves (tests/pkg/host.py).  Then the same pkg installs and upgrades
# the system's own packages, which tools/pkg-base.py makes from the
# build's root and from the sources (tests/pkg/base.py).  The test needs
# no emulator, but builds the system, as TOOLS says
# (tests/harness/system.sh).  pkg's 286 assembly, fe.s, b2s.s and
# crcblock.s, is not built for the host: the host build uses the C
# versions.
set -e
top=$(cd "$(dirname "$0")/../.." && pwd)
out=$top/obj/tests/pkg
src=$top/usr/src/local/pkg
mkdir -p "$out"
${HOSTCC:-cc} -O -DDEFAULT_SERVER='""' -o "$out/pkg" \
    "$src/main.c" "$src/db.c" "$src/install.c" "$src/repo.c" "$src/http.c" \
    "$src/tar.c" "$src/sha.c" "$src/blake2s.c" "$src/ed25519.c" "$src/util.c"
python3 -I "$top/tools/ed25519.py" selftest
python3 -I "$top/tests/pkg/host.py" "$out/pkg"
. "$top/tests/harness/system.sh"
buildsys
proto=$top/obj/build/root.proto
if [ "$TOOLS_PROGRAMS" = native ]; then
    proto=$top/obj/nbuild/root.proto
fi
python3 -I "$top/tools/srcmk.py" "$out/src" > /dev/null
exec python3 -I "$top/tests/pkg/base.py" "$out/pkg" "$proto" "$out/src/proto"

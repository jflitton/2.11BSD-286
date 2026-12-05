#!/bin/sh
# pkg, built for the host, against repositories that tools/pkg-build.py
# and tools/pkg-repo.py make and a server on the host gives out
# (tests/pkg/host.py).  Needs no emulator.  The 286's own assembly,
# fe.s and b2s.s, is not built here: the host build uses their C.
set -e
top=$(cd "$(dirname "$0")/../.." && pwd)
out=$top/obj/tests/pkg
src=$top/usr/src/local/pkg
mkdir -p "$out"
cc -O -DDEFAULT_SERVER='""' -o "$out/pkg" \
    "$src/main.c" "$src/db.c" "$src/install.c" "$src/repo.c" "$src/http.c" \
    "$src/tar.c" "$src/sha.c" "$src/blake2s.c" "$src/ed25519.c" "$src/util.c"
python3 -I "$top/tools/ed25519.py" selftest
exec python3 -I "$top/tests/pkg/host.py" "$out/pkg"

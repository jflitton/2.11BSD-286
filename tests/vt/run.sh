#!/bin/sh
# Check the console's terminal emulator, usr/src/sys/i286at/vt.c, on the
# host that builds the system.  vt.c touches no hardware, so it builds
# with the host's C compiler (cc, or HOSTCC) and runs there.  Run from
# the top of the repository; needs no emulator.
set -e
top=$(cd "$(dirname "$0")/../.." && pwd)
out=$top/obj/tests/vt
mkdir -p "$out"
cc=${HOSTCC:-cc}

# vt.c is kernel C: old-style definitions and implicit int.
$cc -std=gnu89 -g -fsigned-char -Wno-implicit-int -Wno-deprecated-non-prototype \
    -Wno-parentheses -Wno-return-type -I"$top/tests/vt" \
    -c -o "$out/vt.o" "$top/usr/src/sys/i286at/vt.c"
$cc -std=gnu99 -g -fsigned-char -Wall -Wno-deprecated-non-prototype \
    -I"$top/tests/vt" -I"$top/usr/src/sys/i286at" \
    -c -o "$out/vtcheck.o" "$top/tests/vt/vtcheck.c"
$cc -o "$out/vtcheck" "$out/vt.o" "$out/vtcheck.o"
"$out/vtcheck"

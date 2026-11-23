#!/bin/sh
# Check ve, this port's editor (usr/src/local/ve), on the host that
# builds the system.  ve is built there from the same sources, with the
# host's C compiler (cc, or HOSTCC) and the system's own termcap
# library.  tests/ve/host replaces what ve gets from the 286: its
# segments come from malloc, and it has no terminal.  Each check in
# tests/ve/checks types keys at ve and looks at the file it wrote, or
# at the screen it drew (check.py).  This checks the editor's own work,
# which is nearly all of it.  tests/programs checks that it runs on the
# system, with a terminal and segments from the kernel.
#
# usage: run.sh [NAME ...]	those checks alone
# Run from the top of the repository; needs no emulator.
set -e
top=$(cd "$(dirname "$0")/../.." && pwd)
here=$top/tests/ve
src=$top/usr/src/local/ve
lib=$top/usr/src/usr.lib/libtermlib
out=$top/obj/tests/ve
mkdir -p "$out"
cc=${HOSTCC:-cc}

# The termcap library is old C: no prototypes, implicit int, a return
# with no value, and in termcap.c two functions declared before they
# are declared static, so -Dstatic= takes the word out.  -D__far= makes
# __far mean nothing here.
old="-std=gnu89 -g -w -Wno-return-type -Wno-error=return-mismatch"
$cc $old -Dstatic= -c -o "$out/termcap.o" "$lib/termcap.c"
$cc $old -D__far= -I"$here/host" -I"$src" -o "$out/ve" \
    "$src/main.c" "$src/term.c" "$src/screen.c" "$src/text.c" \
    "$src/edit.c" "$src/normal.c" "$src/insert.c" "$src/search.c" \
    "$src/ex.c" "$here/host/shim.c" \
    "$out/termcap.o" "$lib/tgoto.c" "$lib/tputs.c"
python3 -I "$here/check.py" "$out/ve" "$here/checks" "$@"

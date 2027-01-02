#!/bin/sh
# Check ve, this port's editor (usr/src/local/ve), on the host that
# builds the system.  ve is built there from the same sources, with the
# host's C compiler (cc, or HOSTCC) and the system's own termcap
# library.  tests/ve/host stands in for what ve gets from the 286: ve's
# segments come from malloc, and ve has no terminal.  Each check in
# tests/ve/checks types keys at ve and looks at the file ve wrote, or at
# the screen ve drew (check.py).  This checks the editor's own work,
# which is nearly all of ve.  tests/programs checks that ve runs on the
# system, with a terminal and segments from the kernel.
#
# usage: run.sh [NAME ...]	only the checks named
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
# with no value, and in termcap.c two functions that are used before
# they are declared static, which the host compiler rejects; -Dstatic=
# removes the word static.  -D__far= makes __far mean nothing on the
# host.
old="-std=gnu89 -g -w -fsigned-char -Wno-return-type -Wno-return-mismatch"
$cc $old -Dstatic= -c -o "$out/termcap.o" "$lib/termcap.c"
$cc $old -D__far= -I"$here/host" -I"$src" -o "$out/ve" \
    "$src/main.c" "$src/term.c" "$src/screen.c" "$src/text.c" \
    "$src/edit.c" "$src/normal.c" "$src/insert.c" "$src/search.c" \
    "$src/ex.c" "$src/tag.c" "$src/macro.c" "$here/host/shim.c" \
    "$out/termcap.o" "$lib/tgoto.c" "$lib/tputs.c"
python3 -I "$here/check.py" "$out/ve" "$here/checks" "$@"

# The checks again, with each check's keys given to ve together, as when
# text is pasted.  ve does not draw the screen between keys that it
# reads together, and must end with the same file and the same screen.
echo "ve: the same checks, their keys given together"
VEAHEAD=1 python3 -I "$here/check.py" "$out/ve" "$here/checks" "$@"

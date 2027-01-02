#!/bin/sh
# Test how the host build runs its commands and what it builds again.  No
# emulator.
#
# commands.py checks that a command does the same through the build's
# Python server as when Python is started for it.  headers.py checks which
# directories are built again when a header changes, and that the
# compilers record the headers that they read.  hosts.py checks what
# would differ from one host to another, with its compiler and its make.
#
# With FULL=1, full.py then builds a copy of the tree three times, with the
# compiler that TOOLS names (native by default), and compares the results.
# That takes about 20 minutes.
# Run from the top of the repository, after . tools/env.sh.
top=$(cd "$(dirname "$0")/../.." && pwd)
bad=0
mkdir -p "$top/obj/tests"
python3 -I "$top/tests/hostbuild/commands.py" "$top/obj/tests/hostbuild" ||
    bad=1
# the compiler that headers.py runs
[ -x "$top/obj/host/ccom/c1" ] ||
    make -s -C "$top/usr/src/lib/ccom/i286" host > /dev/null || exit 1
python3 -I "$top/tests/hostbuild/headers.py" "$top/obj/tests/hostheaders" ||
    bad=1
python3 -I "$top/tests/hostbuild/hosts.py" "$top/obj/tests/hosts" || bad=1
if [ -n "$FULL" ]; then
    python3 -I "$top/tests/hostbuild/full.py" "$top/obj/tests/hostfull" ||
        bad=1
fi
exit $bad

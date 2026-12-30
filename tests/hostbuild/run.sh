#!/bin/sh
# Test what the host build builds again (tests/hostbuild/headers.py).  No
# emulator.
# Run from the top of the repository, after . tools/env.sh.
top=$(cd "$(dirname "$0")/../.." && pwd)
mkdir -p "$top/obj/tests"
exec python3 -I "$top/tests/hostbuild/headers.py" "$top/obj/tests/hostheaders"

#!/bin/sh
# Check that the system's Makefiles build the root they should.  What
# upstream's Makefiles and etc's distribution install on the build
# machine (make -C usr/src root, tools/build/build.sh) must match, name
# for name, the root that `list` beside this file describes.  This is
# how NetBSD's checkflist checks its sets.  The check covers each file,
# directory, device and link, with its mode, owner and group, a
# device's numbers, what a link names, and which names are one file.
# It does not cover the contents, which the tests that boot the system
# look at.  No machine is booted.
#
#	sh tests/make/run.sh
#
# TOOLS=cross checks the cross compiler's build, which must install the
# same.  When the root should gain or lose something, rebuild the list:
#
#	sh tests/make/run.sh -u
#
# Run from the top of the repository after `. tools/env.sh`.
set -e
top=$(cd "$(dirname "$0")/../.." && pwd)
. "$top/tests/harness/system.sh"
start=$(date +%s)
buildsys
python3 -I "$top/tools/fsck.py" -l "$top/obj/root/root.fs" |
    python3 -I "$top/tests/make/check.py" "$top/tests/make/list" \
        $(($(date +%s) - start)) "$@"

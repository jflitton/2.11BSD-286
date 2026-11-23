#!/bin/sh
# All of tests/self/run.sh and tests/self/progs.sh, shared between two
# or three machines booted at once, and never more: each is a processor
# of this one's, kept busy for as long as it runs.
#
#	sh tests/self/split.sh [-n] [2|3]
#
# The default is three.  The shares are fixed, so a machine always has
# the same work:
#
#	with three	1  /boot and the kernel (run.sh), then
#			   share and the manual (progs.sh)
#			2  the libraries, and the programs of bin, sbin,
#			   libexec and ucb
#			3  the programs of usr.bin, usr.sbin, games, local
#			   and new
#	with two	1  as with three
#			2  the libraries and the programs
#
# Machine 2 links its programs with the libraries it made and
# installed, and machine 3 with those the system came with, which are
# those, member for member, when machine 2 passes.  With -n this says
# each machine's share and boots none.
#
# The machines emulate the faster processor (CPU=486,
# tests/harness/runtest.py) unless CPU chooses the 286.
#
# Each machine's output is in obj/tests/self$case-split/N.log, and the
# machine in obj/tests/self$case-N, or self$case-progs-N.
#
# Run from the top of the repository after `. tools/env.sh`.
set -e
if [ "$EMU" = qemu ]; then
    echo "tests/self needs 86Box: the kernel is for a 286" >&2
    exit 2
fi
dry=
if [ "$1" = -n ]; then
    dry=1
    shift
fi
n=${1:-3}
export CPU=${CPU:-486}
case $n in
2|3) ;;
*)  echo "split: two machines or three, not $n" >&2; exit 2 ;;
esac
top=$(cd "$(dirname "$0")/../.." && pwd)
src=$top/usr/src
. "$top/tests/harness/system.sh"
out=$top/obj/tests/self$case-split
mkdir -p "$out"

# Build everything here once, before the machines start, so that no
# machine builds a file another one is reading.
if [ -z "$dry" ]; then
    buildsys
    mk -C "$src/i286" syslibs
    cp "$top/obj/root/root.fs" "$out/root.fs"
fi
all="stand kernel"
dirs1="share man"
if [ $n = 3 ]; then
    dirs2="lib/libc usr.lib bin sbin libexec ucb"
    dirs3="usr.bin usr.sbin games local new"
else
    dirs2="lib/libc usr.lib bin sbin libexec ucb usr.bin usr.sbin"
    dirs2="$dirs2 games local new"
fi
pids=
i=0
while [ $i -lt $n ]; do
    i=$((i + 1))
    eval "dirs=\$dirs$i"
    if [ $i = 1 ]; then
        echo "split: machine 1: $all, then $dirs"
    else
        echo "split: machine $i: $dirs"
    fi
    [ -z "$dry" ] || continue
    (
        export SHARE=$i ROOTFS="$out/root.fs"
        start=$(date +%s)
        if { { [ $i != 1 ] || PARTS=$all sh "$top/tests/self/run.sh"; } &&
            sh "$top/tests/self/progs.sh" $dirs; } > "$out/$i.log" 2>&1; then
            echo "PASS machine $i $(($(date +%s) - start)) s"
        else
            echo "FAIL machine $i $(($(date +%s) - start)) s: $out/$i.log"
            exit 1
        fi
    ) &
    pids="$pids $!"
done
[ -z "$dry" ] || exit 0
failed=0
for pid in $pids; do
    wait $pid || failed=1
done
if [ $failed != 0 ]; then
    echo "self$case: a share of the system was not made as it is here" >&2
    exit 1
fi
echo "self$case: the system made itself, a share to each of $n machines"

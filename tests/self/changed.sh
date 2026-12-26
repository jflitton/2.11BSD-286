#!/bin/sh
# Run the parts of tests/self that a change needs, and no more.
#
#	sh tests/self/changed.sh [-n] [REF]
#
# The change is what differs from REF (main if REF is not given):
# commits since REF, uncommitted changes, and files git does not
# track.  First the system is built on the host, with no emulated
# machine: the kernel and /boot by tests/self/host.sh (HOST set), and
# everything else by its Makefiles (tests/make), which reports what each
# Makefile compiles.  Then machines boot to build only what the changed
# files are part of (tests/self/parts.py says what, and why).  No
# machine boots if the changed files are part of nothing the machines
# build.  With -n the script says what it would do, and does not do it.
#
# At most three machines run at once, each keeping one of the host's
# processors busy (tests/self/split.sh).  Machine 1 builds the compiler
# (tests/ccom/self.sh), then /boot and the kernel (tests/self/run.sh).
# The other machines build the directories whose output changed
# (tests/self/progs.sh).  The directories are dealt out largest first,
# each to the machine with the fewest files so far.  Each machine builds
# its share in the order parts.py gives.  Each machine builds with the
# compiler and libraries already in its root.  If machine 1 passes, the
# compiler it built is identical to that one, so the other machines'
# results hold.  Each machine boots the root that tests/make made, and
# nothing is built on the host while the machines run.  Each machine's
# output is in obj/tests/changed/N.log.
#
# The machines emulate the faster processor (CPU=486,
# tests/harness/runtest.py) unless CPU chooses the 286.  They build the
# same files in less than half the time.  The whole build, make build
# in /usr/src (tests/self/progs.sh) and tests/self/run.sh, takes half a
# day of 286 time.  It is for a release, not for a change.
#
# Run from the top of the repository after `. tools/env.sh`.
set -e
top=$(cd "$(dirname "$0")/../.." && pwd)
cd "$top"
dry=
if [ "$1" = -n ]; then
    dry=1
    shift
fi
ref=${1:-main}
export CPU=${CPU:-486}
names=$( { git diff --name-only "$(git merge-base "$ref" HEAD)"
    git ls-files -o --exclude-standard; } | sort -u)
if [ -z "$names" ]; then
    echo "changed: nothing differs from $ref"
    exit 0
fi
if [ -z "$dry" ]; then
    HOST=1 sh tests/self/run.sh
    sh tests/make/run.sh
fi
# If parts.py fails, so does this script (set -e).  eval would hide it.
parts=$(echo "$names" | python3 -I tests/self/parts.py)
eval "$parts"
if [ -z "$PARTS" ] && [ -z "$DIRS" ] && [ -z "$CCOM" ]; then
    echo "changed: nothing the machine makes is made of what changed"
    exit 0
fi
echo "changed: because of $WHY"

# The directories: one line for each machine that gets any.
shares=$(python3 -I - "$top" "$CCOM$PARTS" $DIRS <<'END'
import os, sys
top, first, dirs = sys.argv[1], sys.argv[2], sys.argv[3:]
n = 2 if first else 3
def files(d):
    return sum(len(f) for _, _, f in os.walk(os.path.join(top, "usr/src", d)))
load, got = [0] * n, [[] for _ in range(n)]
for d in sorted(dirs, key=files, reverse=True):
    i = load.index(min(load))
    got[i].append(d)
    load[i] += files(d)
for g in got:
    if g:
        print(" ".join(d for d in dirs if d in g))
END
)

out=$top/obj/tests/changed
if [ -z "$dry" ]; then
    mkdir -p "$out"
    rm -f "$out"/*.log
    cp obj/root/root.fs "$out/root.fs"
    export ROOTFS=$out/root.fs
fi
pids=
# machine N WHAT COMMAND...: start machine N, which builds WHAT by
# running COMMAND.
machine() {
    n=$1 what=$2
    shift 2
    echo "changed: machine $n: $what"
    [ -z "$dry" ] || return 0
    (
        start=$(date +%s)
        if "$@" > "$out/$n.log" 2>&1; then
            echo "PASS machine $n, $(($(date +%s) - start)) s"
            grep ': the system made' "$out/$n.log" || true
        else
            echo "FAIL machine $n, $(($(date +%s) - start)) s: $out/$n.log"
            tail -15 "$out/$n.log"
            exit 1
        fi
    ) &
    pids="$pids $!"
}
first() {
    if [ -n "$CCOM" ]; then
        sh tests/ccom/self.sh || return 1
    fi
    if [ -n "$PARTS" ]; then
        PARTS=$PARTS sh tests/self/run.sh
    fi
}
i=0
if [ -n "$CCOM$PARTS" ]; then
    i=1
    machine 1 "${CCOM:+the compiler}${CCOM:+${PARTS:+, then }}$PARTS" first
fi
while read -r dirs; do
    [ -n "$dirs" ] || continue
    i=$((i + 1))
    machine $i "$dirs" env SHARE=$i sh tests/self/progs.sh $dirs
done <<EOF
$shares
EOF
[ -z "$dry" ] || exit 0
failed=0
for pid in $pids; do
    wait $pid || failed=1
done
if [ $failed != 0 ]; then
    echo "changed: the system did not make all of that as it is made here" >&2
    exit 1
fi
echo "changed: the system made what the change is part of, on $i machines"

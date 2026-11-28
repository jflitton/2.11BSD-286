#!/bin/sh
# Run test suites one at a time, and say plainly which passed.
#
# usage: sh tests/run.sh [-t native|cross|both] SUITE...
#
# SUITE is a directory in tests, whose run.sh is run, or a script in
# such a directory with its arguments, quoted as one word:
# 'self/progs.sh new'.
#
# -t picks how the system is built (TOOLS): native, the default, with
# the system's own compiler; cross, with Open Watcom; or both, native
# first.
#
# ONLY=NAMES in the environment runs only those checks of
# tests/programs or tests/network, and skips their terminal steps:
#   ONLY=kermit-transfer sh tests/run.sh -t both programs
#
# Each run's output goes to obj/tests/logs/SUITE-TOOLS.log.  Each run
# prints one line: PASS or FAIL, the suite, the toolchain, how long it
# took, the log, and the system's serial output if there is one.  A
# failed run also prints the last lines of its log.  The last line is
# the count of passes and failures; the exit status is 1 if any failed.
#
# It will not start while another tests/run.sh or a build is running:
# builds share obj/root/root.fs.  It warns if the source tree changed
# during a run, because the result may then not match the tree.
#
# It can be run from any directory, and sets up the cross toolchain's
# PATH itself (tools/env.sh).

usage() {
    sed -n '4s/^# //p' "$0" >&2
    exit 2
}

top=$(cd "$(dirname "$0")/.." && pwd)
cd "$top" || exit 2
. ./tools/env.sh || exit 2

tools=native
while getopts t: o; do
    case $o in
    t) tools=$OPTARG ;;
    *) usage ;;
    esac
done
shift $((OPTIND - 1))
case $tools in
native|cross) ;;
both) tools="native cross" ;;
*) echo "run.sh: -t is native, cross or both" >&2; exit 2 ;;
esac
[ $# -gt 0 ] || usage

# The script for SUITE, and its arguments.
script_of() {
    w=${1%% *}
    case $w in
    */*) echo "tests/$w" ;;
    *) echo "tests/$w/run.sh" ;;
    esac
}
args_of() {
    case $1 in
    *" "*) echo "${1#* }" ;;
    esac
}

for s; do
    if [ ! -f "$(script_of "$s")" ]; then
        echo "run.sh: no $(script_of "$s")" >&2
        exit 2
    fi
done

mkdir -p obj/tests/logs
lock=obj/tests/run.lock
if ! mkdir "$lock" 2>/dev/null; then
    pid=$(cat "$lock/pid" 2>/dev/null)
    if [ -n "$pid" ] && kill -0 "$pid" 2>/dev/null; then
        echo "run.sh: another tests/run.sh is running (pid $pid)" >&2
        exit 2
    fi
    rm -rf "$lock"
    mkdir "$lock" || exit 2
fi
echo $$ > "$lock/pid"
trap 'rm -rf "$lock"' EXIT
trap 'exit 130' INT TERM

if pgrep -f 'tools/build/build\.sh' >/dev/null; then
    echo "run.sh: a build is running; wait for it to finish" >&2
    exit 2
fi

# A short hash of the source tree: the commit and any changes to it.
tree() {
    { git rev-parse HEAD; git status --porcelain; git diff HEAD; } \
        2>/dev/null | shasum | cut -c1-12
}

pass=0 fail=0
for t in $tools; do
    case $t in
    native) case=-n ;;
    cross) case= ;;
    esac
    for s; do
        script=$(script_of "$s")
        dir=${s%% *}
        dir=${dir%%/*}
        name=$(echo "$s" | sed -e 's/\.sh//g' -e 's/[\/ ]/-/g')
        log=obj/tests/logs/$name-$t.log
        before=$(tree)
        touch "$lock/start"
        t0=$(date +%s)
        TOOLS=$t sh "$script" $(args_of "$s") > "$log" 2>&1 < /dev/null
        status=$?
        secs=$(($(date +%s) - t0))
        took="$((secs / 60))m$((secs % 60))s"
        # The serial output, if this run wrote it.
        where=$log
        serial=obj/tests/$dir$case/serial.txt
        if [ -f "$serial" ] && [ "$serial" -nt "$lock/start" ]; then
            where="$where  $serial"
        fi
        if [ $status = 0 ]; then
            pass=$((pass + 1))
            echo "PASS  $s  $t  $took  $where"
        else
            fail=$((fail + 1))
            echo "FAIL  $s  $t  $took  $where"
            tail -5 "$log" | cut -c1-200 | sed 's/^/      /'
        fi
        if [ "$(tree)" != "$before" ]; then
            echo "      warning: the source tree changed during this run"
        fi
    done
done
echo "$pass passed, $fail failed"
[ $fail = 0 ]

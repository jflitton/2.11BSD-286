#!/bin/sh
# Run test suites, and say plainly which passed.
#
# usage: sh tests/run.sh [-j N] [-t native|cross|both] SUITE...
#
# SUITE is a directory in tests, whose run.sh is run, or a script in
# such a directory with its arguments, quoted as one word:
# 'self/progs.sh new'.
#
# -t picks how the system is built (TOOLS): native, the default, with
# the system's own compiler; cross, with Open Watcom; or both, native
# first.
#
# -j runs up to N suites at once; without it they run one at a time.
# Each suite boots one machine at a time, and each machine keeps one of
# the host's processors busy.  tests/self/changed.sh runs three machines
# of its own, so run it by itself.  With -j, the system for each -t is
# built once before its suites start, as a run named build, and the
# suites do not build it again (BUILT, tests/harness/system.sh),
# because a build rewrites obj/root/root.fs, which the other suites
# copy.  The suites of one -t end before the system for the next -t is
# built.
#
# ONLY=NAMES in the environment runs only those checks of
# tests/programs or tests/network, and skips their terminal steps:
#   ONLY=kermit-transfer sh tests/run.sh -t both programs
#
# Each run's output goes to obj/tests/logs/SUITE-TOOLS.log.  Each run
# prints one line as it ends: PASS or FAIL, the suite, the toolchain,
# how long it took, the log, and the system's serial output if there is
# one.  A failed run also prints the last lines of its log.  A suite that
# cannot run on this computer (tests/qemu without QEMU) ends its log with
# a line that begins "skipped:", and is printed as SKIP.  The last line
# is the count of passes and failures; the exit status is 1 if any
# failed.
#
# tests/run.sh will not start while another tests/run.sh or a build is
# running in the same checkout, because builds share obj/root/root.fs.
# Another checkout, such as a git worktree, has its own obj, so runs
# there can go on at the same time.  tests/run.sh warns if the source
# tree changed during a run, because the result may then not match the
# tree.
#
# tests/run.sh can be run from any directory, and sets up the cross
# toolchain's PATH itself (tools/env.sh).

usage() {
    sed -n '4s/^# //p' "$0" >&2
    exit 2
}

top=$(cd "$(dirname "$0")/.." && pwd)
cd "$top" || exit 2
. ./tools/env.sh || exit 2

jobs=1
tools=native
while getopts j:t: o; do
    case $o in
    j) jobs=$OPTARG ;;
    t) tools=$OPTARG ;;
    *) usage ;;
    esac
done
shift $((OPTIND - 1))
case $jobs in
''|*[!0-9]*|0*) echo "run.sh: -j is a number of suites, 1 or more" >&2; exit 2 ;;
esac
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

# tools/build/build.sh writes its process number to obj/build.pid.
pid=$(cat obj/build.pid 2>/dev/null)
if [ -n "$pid" ] && kill -0 "$pid" 2>/dev/null; then
    rm -rf "$lock"
    echo "run.sh: a build is running; wait for it to finish" >&2
    exit 2
fi

# killtree P: stop process P and every process it started (an emulated
# machine, a news server).  Runs go in the background, where the shell
# does not pass an interrupt on to them, so tests/run.sh must stop them
# itself.  Each process is stopped before its children, so that it
# cannot start more.
killtree() {
    kill -s STOP "$1" 2>/dev/null
    for c in $(pgrep -P "$1"); do
        killtree "$c"
    done
    kill -s KILL "$1" 2>/dev/null
}
n=0
stop() {
    i=1
    while [ $i -le $n ]; do
        [ -f "$lock/end.$i" ] || killtree "$(cat "$lock/pid.$i")"
        i=$((i + 1))
    done
}
trap 'rm -rf "$lock"' EXIT
trap 'stop; exit 130' INT TERM

# A short hash of the source tree: the commit and any changes to it.
tree() {
    { git rev-parse HEAD; git --no-optional-locks status --porcelain
      git diff HEAD; } 2>/dev/null | shasum | cut -c1-12
}

# Run number I: suite S with TOOLS T.  What it prints goes to
# $lock/out.I, then its exit status to $lock/end.I.
run() {
    s=$1 t=$2 i=$3
    case $t in
    native) case=-n ;;
    cross) case= ;;
    esac
    dir=${s%% *}
    dir=${dir%%/*}
    name=$(echo "$s" | sed -e 's/\.sh//g' -e 's/[\/ ]/-/g')
    log=obj/tests/logs/$name-$t.log
    before=$(tree)
    touch "$lock/start.$i"
    t0=$(date +%s)
    if [ "$s" = build ]; then
        top=$top TOOLS=$t sh -c '. "$top/tests/harness/system.sh" && buildsys' \
            build > "$log" 2>&1 < /dev/null
    else
        BUILT=$built TOOLS=$t sh "$(script_of "$s")" $(args_of "$s") \
            > "$log" 2>&1 < /dev/null
    fi
    status=$?
    secs=$(($(date +%s) - t0))
    took="$((secs / 60))m$((secs % 60))s"
    # The serial output, if this run wrote it.
    where=$log
    serial=obj/tests/$dir$case/serial.txt
    if [ -f "$serial" ] && [ "$serial" -nt "$lock/start.$i" ]; then
        where="$where  $serial"
    fi
    {
        if [ $status = 0 ] && tail -1 "$log" | grep -q '^skipped:'; then
            echo "SKIP  $s  $t  $(tail -1 "$log" | cut -c10-)"
            touch "$lock/skip.$i"
        elif [ $status = 0 ]; then
            echo "PASS  $s  $t  $took  $where"
        else
            echo "FAIL  $s  $t  $took  $where"
            tail -5 "$log" | cut -c1-200 | sed 's/^/      /'
        fi
        if [ "$(tree)" != "$before" ]; then
            echo "      warning: the source tree changed during this run"
        fi
    } > "$lock/out.$i"
    echo $status > "$lock/status.$i"
    mv "$lock/status.$i" "$lock/end.$i"
}

# Start run S with TOOLS T in the background.
start() {
    n=$((n + 1))
    run "$1" "$2" $n &
    echo $! > "$lock/pid.$n"
}

# Wait until fewer than N runs are going, and print each run's lines
# as it ends.
pass=0 fail=0 skip=0
waitfor() {
    while :; do
        going=0
        i=1
        while [ $i -le $n ]; do
            if [ ! -f "$lock/end.$i" ]; then
                going=$((going + 1))
            elif [ ! -f "$lock/shown.$i" ]; then
                cat "$lock/out.$i"
                touch "$lock/shown.$i"
                if [ -f "$lock/skip.$i" ]; then
                    skip=$((skip + 1))
                elif [ "$(cat "$lock/end.$i")" = 0 ]; then
                    pass=$((pass + 1))
                else
                    fail=$((fail + 1))
                fi
            fi
            i=$((i + 1))
        done
        [ $going -lt "$1" ] && return
        sleep 1
    done
}

for t in $tools; do
    built=
    if [ "$jobs" -gt 1 ] && [ $# -gt 1 ]; then
        failed=$fail
        start build "$t"
        waitfor 1
        [ $fail = "$failed" ] || continue
        built=$t
    fi
    for s; do
        waitfor "$jobs"
        start "$s" "$t"
    done
    waitfor 1
done
said="$pass passed, $fail failed"
[ $skip = 0 ] || said="$said, $skip skipped"
echo "$said"
[ $fail = 0 ]

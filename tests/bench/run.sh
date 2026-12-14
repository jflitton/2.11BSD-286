#!/bin/sh
# Measure the system.  Boot the system from a hard disk to multi-user,
# log in on the first serial port as root, and run bench(1), this port's
# benchmark (usr/src/local/bench).  While bench runs, the harness times
# each of bench's tests from outside the machine, using the marks bench
# writes, and samples which code the processor is running (runtest.py
# --mark and --profile).  Then print the table of how long each test
# took, and the path of tools/kprof.py's report of where the time went.
# Unlike the other suites, this one is run for its numbers.  It fails
# only if the tools fail: bench, the marks and the profile, or the
# programs for looking at a running system that it tries on the way
# (tracebuf, sysctl and top).
#
# usage: tests/bench/run.sh [TEST ...]
#
# With tests named, bench runs only those.  In the environment, MS is
# the average number of milliseconds of emulated time between samples,
# 5 if not set.  MS=1 gives five times the samples and takes the host
# about four times as long.  BASE is the results.txt of an earlier run
# to compare with: copy results.txt somewhere before a change, and give
# it here after.
#
# The system is built as in tests/system (tests/harness/system.sh).
# TOOLS=cross boots the cross compiler's build.  TOOLS=native boots one
# built throughout by the system's own compiler, assembler and linker.
# TOOLS_KERNEL, TOOLS_PROGRAMS or TOOLS_BOOT set the tools for one part
# alone: the kernel (usr/src/sys/PC), the programs with the C library
# and the other libraries (usr/src's Makefiles, tools/build), or the boot
# programs.  Without any of these, the build is the default one, by the
# system's own tools.  The profile is read with the symbols of the
# kernel and programs that ran.  Each case has its own directory, so
# that one case's results can be compared with another's:
# obj/tests/bench for the cross compiler's
# build, with -n after it for the system's own tools, and -nk, -np or
# -nkp for their kernel, their programs or both without the boot
# programs.
#
# Run from the top of the repository after `. tools/env.sh`.
set -e
if [ "$EMU" = qemu ]; then
    echo "tests/bench needs 86Box: the kernel is for a 286" >&2
    exit 2
fi
top=$(cd "$(dirname "$0")/../.." && pwd)
. "$top/tests/harness/system.sh"
name=bench$case
buildsys
for f in "$kernel" "$bin/bench"; do
    if [ ! -f "$f" ]; then
        echo "bench: no $f" >&2
        exit 1
    fi
done

out=$top/obj/tests/$name
mkdir -p "$out"
cd "$out"
cp "$top/obj/root/root.fs" root.fs
geometry=$(python3 -I "$top/tools/mkdisk.py" -p -g 977,5,17 \
    -b "$stand/hdboot.bin" -m "$stand/mbr.bin" bench.img a=root.fs b=swap:4000 | tail -1)

# Each typed line waits for text that only the system writes.  The
# system echoes each typed line, so the text a step waits for, and the
# mark, are split by quotes where they are typed.  The second bench run
# writes no marks and is left out of the table.  It checks that bench
# accepts test names and a work multiplier.
rm -f marks.txt profile.txt results.txt kprof.txt
TIMEOUT=${TIMEOUT:-900} python3 -I "$top/tests/harness/runtest.py" \
    --hd bench.img,$geometry,xtide --until halting \
    --mark '@@' --profile "$kernel:${MS:-5}" \
    --type "login: " "root" \
    --type "# " "/usr/local/bench -m $*; echo \"ben\"\"ch-\$?\"" \
    --type "bench-" '/usr/local/bench -s 2 stat getpid; echo "sca""le-$?"' \
    --type "scale-" 'tracebuf; echo "trace""buf-$?"' \
    --type "tracebuf-" 'sysctl hw.machine hw.physmem kern.ostype machdep.console_device; sysctl -a | grep -c " = "; echo "sys""ctl-$?"' \
    --type "sysctl-" 'top -s 1' \
    --type "COMMAND" 'q' \
    --type "# " 'echo "@ex""it 00"; shutdown -h now going down' \
    --boot $name > run.out 2>&1 || { cat run.out; exit 1; }

serial=$out/serial.txt
for want in "^bench-0" "^scale-0" "^tracebuf-0" "^sysctl-0" \
    "^getpid  *[0-9.]*  *[0-9.]*  *[0-9.]*  *40000 " \
    "^stat  *[0-9.]*  *[0-9.]*  *[0-9.]*  *4000 " \
    "breadhit  *breadmiss  *bwrite" "^hw.machine = i286" \
    "^hw.physmem = [0-9]" "^kern.ostype = BSD" \
    "^machdep.console_device = " "load average:" "Tasks: *[0-9]* total" \
    "Cpu  : .* us, .* sy, .* id" "Mem  : .*K total" \
    "PID USER .* TEXT  DATA STACK .* COMMAND" " top" "halting"; do
    if ! grep -q -- "$want" "$serial"; then
        cat run.out
        echo "bench: no \"$want\" in what the system wrote" >&2
        exit 1
    fi
done
python3 -I "$top/tests/bench/report.py" ${BASE:+-b "$BASE"} "$out" "$@"

# Check the profile.  The tests checked are the named tests, or sieve
# and getpid if no test is named, and each must have at least 20
# samples.  sieve and getpid can each spend their time in only one
# place, and the profile must show it there.
python3 -I "$top/tools/kprof.py" -b "$bin" -m marks.txt "$kernel" profile.txt > kprof.txt
for t in ${*:-sieve getpid}; do
    case $t in
    sieve)  want="bench: sieve" ;;
    getpid) want="kernel: syscall" ;;
    *)      want="" ;;
    esac
    if ! awk -v t="$t:" -v w="$want" '
        BEGIN { found = w == "" }
        $1 == t { part = 1; if ($2 + 0 >= 20) samples = 1; next }
        /^$/ { part = 0 }
        part && index($0, w) { found = 1 }
        END { exit !(samples && found) }' kprof.txt; then
        echo "bench: the profile has no account of $t; see $out/kprof.txt" >&2
        exit 1
    fi
done
python3 -I "$top/tools/fsck.py" bench.img
echo "bench: the table is $out/results.txt, and where the time went $out/kprof.txt"

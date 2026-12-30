#!/bin/sh
# Soak the system: load it for hours, and look for anything that leaks
# or goes wrong only with time.  The system boots from a hard disk to
# multi-user with an Ethernet card, as it would be installed on a
# machine.  The test logs in as root on the first serial port, adds two
# users, and runs tests/soak/guest/soak.sh, which works in cycles until
# the time is up.
#
# In each cycle two shells run the checks in tests/soak/checks at the
# same time, in opposite orders.  The checks compile and run a program
# in the small and the large model, copy a tree with tar and compare it,
# write a file big enough to need double indirect blocks, sort, edit,
# compress, format two manual pages, do floating point and long
# arithmetic, make hundreds of processes, start a program hundreds of
# times and check the arguments it gets, and fetch files from a web
# server on the host (tests/network/httpd.py), from the system's own
# ftpd, and through inetd.  Each check must write exactly what the file
# says, every time.  Beside them four processes take three quarters of
# the machine's free memory between them and check that it holds what
# they wrote (hog.c in tests/soak/checks), so the system has to swap.
# Each cycle ends with the work file system unmounted and checked by
# fsck.  cron runs, but without the nightly, weekly and monthly jobs of
# /etc/crontab (soak.sh says why).
#
# Between cycles, with nothing running, the system prints its counters:
# how full the kernel's tables are, the swap space used and the memory
# free, the network's buffers, the room on the file systems, and the
# size of every process.  tests/soak/report.py makes a table of them,
# and fails the run if a counter keeps rising, which is what a leak
# looks like.  It also compares the system's clock with the emulated
# machine's, and fails if the kernel printed a complaint.
#
# All through a cycle a program reads the kernel's process table twenty
# times a second (slots.c in tests/soak/checks).  The report has the
# fewest slots that were free in each cycle, and the processes of the
# moment when the fewest of all were.
#
# At the end a user logs in from the host with telnet, the system
# shuts down, and the host checks the root file system.  The most that
# the kernel used of each of its stacks is in stacks.txt.
#
# HOURS in the environment is how long the load lasts, 8 if not set, in
# hours of the emulated machine's time.  86Box runs about eight times
# as fast as a real machine, so 8 hours take under one.  The last cycle
# runs to its end, so the run is longer than HOURS by up to one cycle.
# MINUTES sets the time in minutes instead: MINUTES=1 runs one cycle,
# to try the suite itself.
#
# WATCH is a number of processes, 44 if not set, of the 52 the kernel
# has room for.  Every 20 seconds, if the system has more than WATCH,
# it prints them all (tests/soak/guest/watch.sh), which shows what
# fills the table, or what a cycle that never ends is stuck on.
# WATCH=0 prints them every two minutes whatever their number.
#
# MEM in the environment is the machine's memory in K, 4096 if not set
# (tests/harness/runtest.py).  The hogs' size follows it.  FPU=none
# takes the 287 out, so that the kernel's emulator does the floating
# point.  NETCARD is 86Box's Ethernet card, ne2k8 if not set.
#
# TOOLS, TOOLS_KERNEL, TOOLS_PROGRAMS and TOOLS_BOOT work as in
# tests/system (tests/harness/system.sh).  The run's files are in
# obj/tests/soak, with -n after it for the build made by the system's
# own tools.  serial.txt there grows as the run goes on, and
# `python3 tests/soak/report.py DIRECTORY` prints the table so far.
#
# Run from the top of the repository after `. tools/env.sh`.
set -e
if [ "$EMU" = qemu ]; then
    echo "tests/soak needs 86Box: the kernel is for a 286" >&2
    exit 2
fi
top=$(cd "$(dirname "$0")/../.." && pwd)
. "$top/tests/harness/system.sh"
out=$top/obj/tests/soak$case
mkdir -p "$out"
buildsys

minutes=${MINUTES:-$((${HOURS:-8} * 60))}
case $minutes in
''|*[!0-9]*|0*) echo "soak: HOURS and MINUTES are whole numbers, 1 or more" >&2; exit 2 ;;
esac

# checks.fs holds the checks, as in tests/programs, and the scripts in
# tests/soak/guest.  names.b is the checks' names in the opposite order,
# for the second shell.
cd "$out"
cp "$top/obj/root/root.fs" root.fs
rm -rf checks
python3 -I "$top/tests/harness/checks.py" "$top/tests/soak/checks" checks
sed '1!G;h;$!d' checks/names > checks/names.b
cp "$top/usr/src/man/man1/ls.1" "$top/usr/src/man/man1/csh.1" checks/d
python3 -I "$top/tests/network/httpd.py" -w checks/d/big.bin
{
    echo "d /t 755"; echo "d /x 755"; echo "d /d 755"
    echo "f /names 644 checks/names"
    echo "f /names.b 644 checks/names.b"
    for f in "$top"/tests/soak/guest/*.sh; do
        echo "f /$(basename "$f") 644 $f"
    done
    for f in checks/t/* checks/x/* checks/d/*; do
        echo "f /${f#checks/} 644 $f"
    done
} > checks.proto
python3 -I "$top/tools/mkfs.py" -s 600 checks.proto checks.fs >/dev/null
# The work file system, empty.
: > work.proto
python3 -I "$top/tools/mkfs.py" -s 5000 -i 2000 work.proto work.fs >/dev/null
geometry=$(python3 -I "$top/tools/mkdisk.py" -p -g 977,5,17 \
    -b "$stand/hdboot.bin" -m "$stand/mbr.bin" soak.img a=root.fs \
    b=swap:12000 d=checks.fs e=work.fs | tail -1)

# The web server the net check fetches from, on its own port so that
# tests/network can run at the same time.
rm -f requests
python3 -I "$top/tests/network/httpd.py" "$out" 8287 &
httpd=$!
trap 'kill $httpd 2>/dev/null' EXIT

# The steps.  Each typed line waits for text that only the system
# writes, as in tests/system, and text a later step waits for is split
# by quotes where it is typed.  The users are guest, who logs in by
# telnet at the end, and ftp, whom ftpd serves as the anonymous user.
# The mark that times each cycle is "@@", which no typed line contains.
# The limit on the run is the load's time and 90 minutes more, for the
# start, the last cycle and the end.
CTRLD=$(printf '\004')
rm -f marks.txt stacks.txt telnet.txt
STACKS=$kernel TIMEOUT=${TIMEOUT:-$((minutes * 60 + 5400))} \
    python3 -I "$top/tests/harness/runtest.py" \
    --hd soak.img,$geometry,xtide --until halting \
    --net ${NETCARD:-ne2k8} --term vt100:80x24 --mark '@@' \
    --type "login: " "root" \
    --type "# " '/usr/local/adduser' \
    --type "Login name: " 'guest' \
    --type "Full name: " 'Guest User' \
    --type "Group [staff]: " 'guest' \
    --type "Other groups: " '' \
    --type "Shell [/bin/tcsh]: " '/bin/sh' \
    --type "Home directory [/home/guest]: " '' \
    --type "Uid [100]: " '' \
    --type "Add this user [y]: " '' \
    --type "New password:" 'Gu3st-pw' \
    --type "Retype new password:" 'Gu3st-pw' \
    --type "# " 'sleep 3; /usr/local/adduser' \
    --type "Login name: " 'ftp' \
    --type "Full name: " 'Anonymous FTP' \
    --type "Group [staff]: " 'guest' \
    --type "Other groups: " '' \
    --type "Shell [/bin/tcsh]: " '/bin/sh' \
    --type "Home directory [/home/ftp]: " '' \
    --type "Uid [101]: " '' \
    --type "Add this user [y]: " '' \
    --type "New password:" 'N0-0ne-in' \
    --type "Retype new password:" 'N0-0ne-in' \
    --type "# " "sleep 3; mount /dev/wd0d /mnt; sh /mnt/soak.sh $minutes ${WATCH:-44}" \
    --type "soak: " 'echo "tel""net-go"' \
    --telnet "login: " 'guest' \
    --telnet "Password:" 'Gu3st-pw' \
    --telnet "$ " 'echo "tel""-in" `tty`; who' \
    --telnet "tel-in" "${CTRLD}" \
    --type "telnet-go" 'sleep 3; umount /mnt; echo "@ex""it 00"; shutdown -h now going down' \
    --boot soak$case > run.out 2>&1 || status=$?

# The report comes first, whether or not the run got to its end: it
# shows how far the run went.  Then the reasons to fail that are not in
# what the system printed.
python3 -I "$top/tests/soak/report.py" "$out" || status=${status:-1}
if [ -n "$status" ]; then
    tail -40 run.out
    echo "soak: failed; the run's output is $out/run.out" >&2
    exit 1
fi
for want in "tel-in /dev/ttyp[0-9]" "guest  *ttyp[0-9]"; do
    if ! grep -q -- "$want" telnet.txt; then
        echo "soak: no \"$want\" in the telnet session at the end" >&2
        exit 1
    fi
done
python3 -I "$top/tools/fsck.py" soak.img
python3 -I "$top/tools/fsck.py" -p e soak.img
echo "soak: the report is $out/report.txt, and the kernel's stacks $out/stacks.txt"

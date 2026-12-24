#!/bin/sh
# Test the serial port driver (usr/src/sys/i286at/com.c) where the
# kernel and a terminal share a port, and where a port is closed.
#
# The system boots with root logged in on COM1, which is also where the
# kernel prints its messages, and root runs serial.sh.
#
# First kmsg (kmsg.c) writes 150 lines of capital letters to its
# terminal, and before each line it makes a system call that fails.  It
# has set the kernel's sctrace, so the kernel prints a message for each
# of those calls, straight to the port, while the terminal's output is
# going out of the same port by interrupts.  The run must reach its
# end: a message of the kernel's used to leave the terminal's output
# stopped.  Every capital letter must have arrived, in order.  kmsg
# sets sctrace by writing to /dev/kmem, which the kernel allows only
# below security level 1.  /etc/rc reads /etc/rc.conf as shell, so the
# test's rc.conf ends with a line that sets the level to -1, and init
# then leaves it there (h/systm.h).
#
# Then serial.sh writes a line to COM2 (/dev/tty01), which opens the
# port and closes it again.  While the port is closed, the test types a
# line at it.  Then serial.sh writes a second line to COM2.  COM2 must
# have sent the two lines and nothing else: a closed port used to echo
# what arrived, and to keep it for the next program that opened the
# port.
#
# TOOLS, TOOLS_KERNEL and TOOLS_PROGRAMS work as in tests/system
# (tests/harness/system.sh).
#
# Run from the top of the repository after `. tools/env.sh`.
set -e
if [ "$EMU" = qemu ]; then
    echo "tests/serial needs 86Box: the kernel is for a 286" >&2
    exit 2
fi
top=$(cd "$(dirname "$0")/../.." && pwd)
here=$top/tests/serial
. "$top/tests/harness/system.sh"
out=$top/obj/tests/serial$case
mkdir -p "$out"
buildsys
proto=$top/obj/build/root.proto
dest=$top/obj/build/dest
if [ "$TOOLS_PROGRAMS" = native ]; then
    proto=$top/obj/nbuild/root.proto
    dest=$top/obj/nbuild/dest
fi
cd "$out"

cp "$dest/etc/rc.conf" rc.conf
echo 'sysctl -w kern.securelevel=-1 > /dev/null' >> rc.conf
sed "s,^\(f /etc/rc.conf [^ ]*\) .*,\1 $out/rc.conf," "$proto" > root.proto
echo "f /root/serial.sh 644 $here/serial.sh" >> root.proto
echo "f /root/kmsg.c 644 $here/kmsg.c" >> root.proto
python3 -I "$top/tools/mkfs.py" -s 24000 root.proto root.fs >/dev/null
geometry=$(python3 -I "$top/tools/mkdisk.py" -p -g 977,5,17 \
    -b "$stand/hdboot.bin" -m "$stand/mbr.bin" serial.img \
    a=root.fs b=swap:4000 | tail -1)
rm -f serial.txt serial2.txt
if ! CPU=fast TIMEOUT=${TIMEOUT:-300} \
    python3 -I "$top/tests/harness/runtest.py" \
    --hd serial.img,$geometry,xtide --com2 \
    --type "login: " root \
    --type "# " 'sh /root/serial.sh; echo "@ex""it 00"' \
    --type2 "== typed" junk \
    --boot serial$case; then
    if grep -q '^== kmsg' serial.txt && ! grep -q '^== closed' serial.txt; then
        echo "serial: the terminal's output stopped while the kernel printed" >&2
    fi
    exit 1
fi

# The capital letters between the two marks: kmsg's lines, with the
# kernel's messages, which have none, taken out.
tr -d '\r' < serial.txt | sed -n '/^== kmsg$/,/^== closed$/p' |
    tr -cd 'A-Z' > got
lines=$(sed -n 's/^#define[ 	]LINES[ 	]*//p' "$here/kmsg.c")
awk -v n="$lines" 'BEGIN {
    for (i = 0; i < n; i++)
        printf "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
}' > want
if ! cmp -s want got; then
    echo "serial: of kmsg's $(wc -c < want | tr -d ' ') letters," \
        "$(wc -c < got | tr -d ' ') arrived, or not in order (got, want" \
        "in $out)" >&2
    exit 1
fi
# The kernel's messages, with kmsg's lines taken out: one for each line.
n=$(tr -d '\r' < serial.txt | sed -n '/^== kmsg$/,/^== closed$/p' |
    tr -d 'A-Z\n' | grep -o 'call 6: error 9' | wc -l | tr -d ' ')
if [ "$n" != "$lines" ]; then
    echo "serial: the kernel printed $n whole messages during kmsg's" \
        "$lines lines" >&2
    exit 1
fi

tr -d '\r' < serial2.txt > got2
printf 'opened\nagain\n' > want2
if ! cmp -s want2 got2; then
    echo "serial: COM2 sent this, not the two lines written to it:" >&2
    od -c got2 >&2
    exit 1
fi
echo "serial: the kernel's messages and a terminal's output shared COM1," \
    "and COM2 took nothing while it was closed"

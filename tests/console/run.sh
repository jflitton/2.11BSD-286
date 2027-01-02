#!/bin/sh
# Test where /dev/console is, and the options that /boot takes: -h, which
# puts the console on COM1, and -s, which starts the system in single-user
# mode (boot(8), cons(4)).
#
# The test boots the same system five times, on the AT clone (CPU=at),
# each time from a new copy of the disk:
#
#   none    The machine has no display adapter.  The console must then be
#           COM1 by itself.
#   serial  The machine has a VGA.  First unix -x is typed at /boot's
#           prompt, and /boot must say what it takes instead and ask again.
#           Then wd(0,0)unix -h is typed.  The console must be COM1, the
#           first screen must have the kernel's messages and no login
#           prompt, and root must be able to log in on the second screen.
#   single  The machine has a VGA, and -hs is typed, which means the usual
#           kernel with both options.  A single-user shell must start on
#           COM1, with nothing of /etc/rc's running.  A control-D there
#           must bring the system up, with a login on COM1.
#   screen  The machine has a VGA, and unix -s is typed.  The single-user
#           shell must be on the screen.
#   node    /dev/console is COM1's own device node, the way to make the
#           change last.
#
# /etc/ttys has a login on console and one on tty00.  Both would read from
# COM1 when it is the console, so init must start only tty00's (init(8)).
# In every start but `screen`, the test counts the logins that wait.
#
# When COM1 is the console, /dev/console and /dev/tty00 are two devices
# and one terminal.  Closing one must not shut the terminal that is open
# as the other.  So a login on tty00 writes a line to /dev/console, and
# goes on; another line is written there when the login has ended and the
# next login: is waiting, and root must be able to log in there; and the
# single-user shell, on /dev/console, writes a line to /dev/tty00.
#
# With no display, the logins on the other screens have no device to open.
# getty must not say so on the console (getty(8)).
#
# The lines that begin "== " must match `expected`, which has the same
# names as above.  console_device is the device the kernel chose: 0xa00 is
# COM1's, major 10 and minor 0, and 0x0 is the first screen's.
#
# ONLY in the environment names the starts to make, if not all of them:
# ONLY=none,serial.
#
# TOOLS, TOOLS_KERNEL, TOOLS_PROGRAMS and TOOLS_BOOT are as in
# tests/system (tests/harness/system.sh).
#
# Run from the top of the repository after `. tools/env.sh`.
set -e
if [ "$EMU" = qemu ]; then
    echo "tests/console needs 86Box: the kernel is for a 286" >&2
    exit 2
fi
top=$(cd "$(dirname "$0")/../.." && pwd)
here=$top/tests/console
. "$top/tests/harness/system.sh"
name=console$case
out=$top/obj/tests/$name
mkdir -p "$out"
buildsys
proto=$top/obj/build/root.proto
if [ "$TOOLS_PROGRAMS" = native ]; then
    proto=$top/obj/nbuild/root.proto
fi
cd "$out"

want() {
    case ,$ONLY, in
    ,, | *,$1,*) return 0 ;;
    esac
    return 1
}

# disk NAME: make NAME.img from the file system description NAME.proto.
# Its geometry goes to $geometry.
disk() {
    {
        echo "f /root/console.sh 644 $here/console.sh"
        echo "f /root/single.sh 644 $here/single.sh"
        echo "f /root/late.sh 644 $here/late.sh"
    } >> $1.proto
    python3 -I "$top/tools/mkfs.py" -s 28000 $1.proto $1.fs >/dev/null
    geometry=$(python3 -I "$top/tools/mkdisk.py" -p -g 900,15,17 \
        -b "$stand/hdboot.bin" -m "$stand/mbr.bin" $1.img \
        a=$1.fs b=swap:4000 | tail -1)
}

# run NAME IMAGE STEP...: boot a copy of IMAGE, and do the steps.  The
# machine has the display adapter $video (VIDEO of tests/harness), or the
# AT clone's own VGA if that is empty.
bad=
video=
run() {
    n=$1
    cp $2.img $n-run.img
    shift 2
    if ! CPU=at VIDEO=$video TIMEOUT=${TIMEOUT:-300} \
        python3 -I "$top/tests/harness/runtest.py" \
        --hd $n-run.img,$geometry,mfm:9 "$@" --boot $name-$n; then
        echo "console: $n: the steps were not all done" >&2
        bad=1
    fi
    tr -d '\r' < "$top/obj/tests/$name-$n/serial.txt" |
        sed -n 's/^\(# \)*== /== /p' > $n.got
    sed -n "/^$n:\$/,/^\$/p" "$here/expected" | sed -n '/^== /p' > $n.want
    if ! diff $n.want $n.got; then
        echo "console: $n: the lines marked > are not the ones wanted" >&2
        bad=1
    fi
}

cp "$proto" disk.proto
disk disk
# Control-D ends a login: at a prompt, sh's exit command only gives
# another prompt.
eof=$(printf '\004')
late='nohup sh /root/late.sh > /dev/null 2>&1 &'
if want none; then
    video=none
    run none disk \
        --type "login: " root \
        --type "# " 'sh /root/console.sh' \
        --type "# " "$late" \
        --type "# " "$eof" \
        --type "== written after" root \
        --type "# " 'echo "@ex""it 00"'
    video=
    if grep -q 'getty: ' "$top/obj/tests/$name-none/serial.txt"; then
        echo "console: none: getty complains of the screens on the console" >&2
        bad=1
    fi
fi
if want serial; then
    run serial disk \
        --type ": " "unix -x" \
        --type ": " "wd(0,0)unix -h" \
        --type "login: " root \
        --type "# " 'sh /root/console.sh' \
        --type "# " "$late" \
        --type "# " "$eof" \
        --type "== written after" root \
        --type "# " 'echo "== lo""gged in again"' \
        --key "*user mem" '{Alt-F2}' \
        --key "login: " root \
        --key "# " 'echo "== login on `tty`" > /dev/tty00; echo "@ex""it 00" > /dev/tty00'
    boot=$top/obj/tests/$name-serial
    if ! grep -q '^usage: ' "$boot/serial.txt"; then
        echo "console: serial: /boot did not say what it takes, given -x" >&2
        bad=1
    fi
    if sed '/^=====/q' "$boot/screen.txt" | grep -q 'login:'; then
        echo "console: serial: the first screen has a login prompt" >&2
        bad=1
    fi
fi
if want single; then
    run single disk \
        --type ": " "-hs" \
        --type "# " 'sh /root/single.sh' \
        --type "# " "$eof" \
        --type "login: " root \
        --type "# " 'echo "== login on `tty`"; echo "@ex""it 00"'
fi
if want screen; then
    run screen disk \
        --type ": " "unix -s" \
        --key "# " 'sh /root/single.sh > /dev/tty00' \
        --key "# " 'echo "@ex""it 00" > /dev/tty00'
fi
if want node; then
    sed 's,^\(c /dev/console [0-7]*\) 0 0,\1 10 0,' "$proto" > node.proto
    disk node
    run node node \
        --type "login: " root \
        --type "# " 'sh /root/console.sh' \
        --type "# " 'echo "@ex""it 00"'
fi
[ -z "$bad" ] || exit 1
if [ -n "$ONLY" ]; then
    echo "console: the starts asked for passed: $ONLY"
    exit 0
fi
echo "console: it was on COM1 with no display and with -h, with one login" \
    "there, and -s gave a single-user shell"

#!/bin/sh
# Test that the system can make the media that a machine with an empty
# hard disk is installed from.  The test uses three emulated hard disks.
# disk.img holds the system.  tape.img is blank, and receives a dump as a
# tape would.  new.img is blank, without even a label, and the system is
# installed on it.  The diskette, mini.img, has never been formatted.
# The test boots the machine three times.
#
# The first boot is from disk.img, with tape.img as the second hard disk
# and mini.img in the second diskette drive.  The system:
#
#	formats mini.img and makes it the install diskette (flformat,
#	    /usr/src/sys/i286stand/buildmini): /boot, the kernel, and the
#	    miniroot, a root file system that the kernel keeps in memory;
#	dumps its root to tape.img, as to a tape (dump).
#
# The file system on mini.img, and the miniroot's file system inside it,
# must check clean (tools/fsck.py).
#
# The second boot is from mini.img, with new.img as the first hard disk
# and tape.img as the second.  The system must come up on the miniroot
# with a shell at the console.  In that shell it labels new.img, makes a
# file system on it, restores the dump from tape.img, checks the file
# system and writes the boot block (disklabel, newfs, restor, fsck,
# disklabel -B), as upstream's setup document restores a root
# (usr/doc/2.10/setup.2.10).  new.img must then check clean and hold
# what the root on disk.img holds, name for name, except the files a
# running system writes.
#
# The third boot is from new.img alone, and the system must come up.
#
# TOOLS, TOOLS_KERNEL, TOOLS_PROGRAMS and TOOLS_BOOT are as in
# tests/system (tests/harness/system.sh).
#
# Run from the top of the repository after `. tools/env.sh`.
set -e
if [ "$EMU" = qemu ]; then
    echo "tests/install needs 86Box: the kernel is for a 286" >&2
    exit 2
fi
top=$(cd "$(dirname "$0")/../.." && pwd)
. "$top/tests/harness/system.sh"
name=install$case
out=$top/obj/tests/$name
mkdir -p "$out"
buildsys

cd "$out"
cp "$top/obj/root/root.fs" root.fs
rm -rf fs
mkdir fs
# make.sh, the script the first boot runs.  buildmini mounts mini.img on
# /mnt.  dump writes to tape.img (wd1) from its first sector, as to a
# tape.  The kernel refuses writes to the sector where a label would be
# until disklabel -W allows them.
cat > fs/make.sh <<'EOF'
PATH=/bin:/sbin:/usr/sbin:/usr/ucb:/usr/bin
export PATH
flformat /dev/rfl1 < /dev/null || exit 1
sh /tmp/w/buildmini fl1 || exit 1
sync
disklabel -W wd1 || exit 1
dump 0f /dev/rwd1a /dev/rwd0a || exit 1
EOF
{
    echo "f /make.sh 644 fs/make.sh"
    echo "f /buildmini 755 $top/usr/src/sys/i286stand/buildmini"
    echo "f /install.sh 755 $top/usr/src/sys/i286stand/install.sh"
} > want.proto
python3 -I "$top/tools/mkfs.py" want.proto want.fs >/dev/null

# disk.img, which holds the system; tape.img and new.img, blank disks of
# the same size, for the dump and for the installed system; and
# mini.img, a diskette that was never formatted: every byte is 0xA5.
shape=977,5,17
sectors=83045
geometry=$(python3 -I "$top/tools/mkdisk.py" -g $shape \
    -b "$stand/hdboot.bin" disk.img a=root.fs b=swap:8000 e=want.fs | tail -1)
rm -f tape.img new.img
dd if=/dev/zero of=tape.img bs=512 count=0 seek=$sectors 2>/dev/null
dd if=/dev/zero of=new.img bs=512 count=0 seek=$sectors 2>/dev/null
python3 -I -c 'open("mini.img", "wb").write(b"\xa5" * 1474560)'

# The first boot: from disk.img, making mini.img and the dump.
TIMEOUT=${TIMEOUT:-7200} python3 -I "$top/tests/harness/runtest.py" \
    --hd disk.img,$geometry,xtide --hd2 tape.img,$shape --fdb mini.img \
    --until halting \
    --type "login: " "root" \
    --type "# " 'mkdir /tmp/w; mount /dev/wd0e /tmp/w; sh /tmp/w/make.sh > /tmp/out 2>&1; echo "install: ma""de $?"' \
    --type "install: made" 'sed "s/^#/:/" /tmp/out; umount /tmp/w; echo "@ex""it 00"; shutdown -h now going down' \
    --boot $name
if ! grep -q "^install: made 0" "$out/serial.txt"; then
    echo "$name: the first boot did not make the install diskette and" \
        "the dump on tape.img" >&2
    exit 1
fi
python3 -I "$top/tools/fsck.py" mini.img
if ! dd if=mini.img bs=512 count=1 2>/dev/null | cmp -s - "$stand/flboot.bin"; then
    echo "$name: mini.img does not begin with the boot block" >&2
    exit 1
fi
python3 -I "$top/tools/fsck.py" -x /miniroot mini.img > miniroot.fs
python3 -I "$top/tools/fsck.py" miniroot.fs

# The second boot: from mini.img, installing onto new.img.  The
# miniroot's shell runs on the console, which is the screen and
# keyboard.  The test types one command at that keyboard to start a
# second shell on the serial port, and types the rest of the commands at
# the second shell.  The new label is the one the kernel makes for a
# disk without a label, with its partitions replaced by these three.
# restor waits for a line of input before it writes, so it is given an
# empty line.
#
# First the test types a command at the console with two wrong
# characters, and rubs them out with Backspace.  The screen must show
# the command without them: the miniroot's shell has to set the
# terminal's CRT modes, or Backspace only moves the cursor back and the
# second wrong character stays on the screen.
TIMEOUT=${TIMEOUT:-7200} python3 -I "$top/tests/harness/runtest.py" \
    --hd "$out/new.img",$shape,xtide --hd2 "$out/tape.img",$shape \
    --fda "$out/mini.img" --until halting \
    --key "# " 'echo abcXY{Backspace}{Backspace}d' \
    --key "# " 'sh < /dev/tty00 > /dev/tty00 2>&1' \
    --type "# " "disklabel wd0 | sed '/^[0-9]* partitions:/,\$d' > /tmp/l; echo '3 partitions:' >> /tmp/l" \
    --type "# " "echo ' a: 64000 0 2.11BSD 1024 1024' >> /tmp/l; echo ' b: 8000 64000 swap' >> /tmp/l; echo ' c: $sectors 0 unused 0 0' >> /tmp/l" \
    --type "# " 'disklabel -W wd0 && disklabel -R -r wd0 /tmp/l && disklabel -N wd0 && newfs wd0a; echo "install: la""bel $?"' \
    --type "install: label" 'echo | restor rf /dev/rwd1a /dev/rwd0a; echo "install: res""tor $?"' \
    --type "install: restor" 'fsck -y /dev/rwd0a; disklabel -B wd0; echo "install: bo""ot $?"' \
    --type "install: boot" 'echo "@ex""it 00"; sync; reboot -h' \
    --boot $name-2
if ! grep -q '^# echo abcd$' "$top/obj/tests/$name-2/screen.txt"; then
    echo "$name: on the miniroot, Backspace did not take the characters" \
        "it erased off the screen ($top/obj/tests/$name-2/screen.txt)" >&2
    exit 1
fi
serial=$top/obj/tests/$name-2/serial.txt
for step in "label 0" "restor 0" "boot 0"; do
    if ! grep -q "^install: $step" "$serial"; then
        echo "$name: on the miniroot, the step that should print" \
            "\"install: $step\" did not" >&2
        exit 1
    fi
done
python3 -I "$top/tools/fsck.py" new.img
# The root on new.img must match root.fs, the root built here and put on
# disk.img, except for what a running system writes.  tests/disk makes
# the same comparison.  One of those files is sendmail's statistics:
# cron runs sendmail -q at 40 minutes past each hour, and a test that is
# running then finds the file written.
running='^/dev/log \|^/dev/printer \|^/dev/tty\|^/etc/acctd.cf \|^/tmp/\|^/usr/adm/\|^/usr/spool/at/lasttimedone \|^/usr/spool/lpd\|^/var/cron\|^/var/log/sendmail.st \|^/var/run/'
python3 -I "$top/tools/fsck.py" -l root.fs | grep -v "$running" > root.want
python3 -I "$top/tools/fsck.py" -l new.img | grep -v "$running" > root.got
if ! diff root.want root.got > root.diff; then
    head -20 root.diff >&2
    echo "$name: the root on new.img differs from disk.img's:" \
        "$(grep -c '^[<>]' root.diff) lines of $out/root.diff" >&2
    exit 1
fi

# The third boot: from new.img alone.
TIMEOUT=${TIMEOUT:-1800} python3 -I "$top/tests/harness/runtest.py" \
    --hd "$out/new.img",$shape,xtide --until halting \
    --type "login: " "root" \
    --type "# " 'df; echo "install: u""p"; echo "@ex""it 00"; shutdown -h now going down' \
    --boot $name-3
if ! grep -q "^install: up" "$top/obj/tests/$name-3/serial.txt"; then
    echo "$name: the third boot, from new.img, did not come up" >&2
    exit 1
fi
python3 -I "$top/tools/fsck.py" new.img
echo "$name: the system made an install diskette and a dump of its root" \
    "on tape.img; booted from the diskette, it restored the dump onto" \
    "the blank new.img, $(wc -l < root.want | tr -d ' ') names; and" \
    "new.img then booted"

#!/bin/sh
# Test that the system can set up a disk to start from, the way 2.11BSD
# sets one up (usr/doc/2.10/setup.2.10).  Boot it from a hard disk with
# its sources on /usr/src, and a second disk with nothing on it, not
# even a label.  Then have it, with its own programs:
#
#	label the second disk (disklabel): a the root, b the swap area,
#	    c all of it, d the sources;
#	make a file system for the root (newfs), restore a dump of its
#	    own root onto it (dump, restor) and check it (fsck);
#	give the disk the boot block (disklabel -B);
#	make a file system for the sources (newfs), copy /usr/src to it
#	    (tar) and check it.
#
# Both file systems on the new disk must check clean (tools/fsck.py).
# Its root must hold what the system's own root holds, name for name:
# each file's contents, mode and owner, each other name of a file, each
# link and each device, except the files a running system writes.  Its
# sources must be what tools/srcmk.py lists.  Then the machine is
# started from that disk alone.  It must come up, build /boot and the
# boot block from the sources it was given, the same as the ones it
# started from when its own tools built those, and give the disk a
# second kernel, unix2.  Last, the
# machine is started from the first disk with both disks attached, and
# the second disk is started from /boot's prompt, as another system's
# disk is (wd(1), docs/boot.md).  The second disk's boot block and /boot
# must read it as the BIOS's first disk, since only it has unix2, and
# that kernel must come up on the first disk's root.
#
# TOOLS, TOOLS_KERNEL, TOOLS_PROGRAMS and TOOLS_BOOT are as in
# tests/system (tests/harness/system.sh).
#
# Run from the top of the repository after `. tools/env.sh`.
set -e
if [ "$EMU" = qemu ]; then
    echo "tests/disk needs 86Box: the kernel is for a 286" >&2
    exit 2
fi
top=$(cd "$(dirname "$0")/../.." && pwd)
. "$top/tests/harness/system.sh"
name=disk$case
out=$top/obj/tests/$name
mkdir -p "$out"
buildsys

cd "$out"
cp "$top/obj/root/root.fs" root.fs
rm -rf fs
mkdir fs
python3 -I "$top/tools/srcmk.py" fs/src
python3 -I "$top/tools/mkfs.py" -s 64000 -t $(($(date +%s) - 172800)) \
    fs/src/proto src.fs >/dev/null

# The script the system runs.  The new disk has 272000 sectors.  A disk
# with no label has one partition, covering all of it.  disklabel has it
# open to write the label through, and the label makes it smaller.  -W
# makes the kernel allow that.  -r writes the label sector directly,
# because the kernel writes a label only over an existing one.
cat > fs/disk.sh <<'EOF'
PATH=/bin:/sbin:/usr/sbin:/usr/ucb:/usr/bin
export PATH
disklabel wd1 | sed '/^[0-9]* partitions:/,$d' > /tmp/label
cat >> /tmp/label << 'END'
4 partitions:
  a: 96000 0 2.11BSD 1024 1024
  b: 32768 96000 swap
  c: 272000 0 unused 0 0
  d: 128000 128768 2.11BSD 1024 1024
END
disklabel -W wd1 && disklabel -R -r wd1 /tmp/label && disklabel -N wd1 ||
    exit 1

newfs wd1a || exit 1
sync
dump 0f - /dev/rwd0a | restor rf - /dev/rwd1a || exit 1
fsck -y /dev/rwd1a
disklabel -B wd1 || exit 1

newfs wd1d || exit 1
mkdir /tmp/s
mount /dev/wd1d /tmp/s || exit 1
cd /usr/src && tar cf - . | (cd /tmp/s && tar xpf -) || exit 1
cd /
umount /tmp/s || exit 1
fsck -y /dev/rwd1d
disklabel wd1
EOF
{
    echo "f /disk.sh 644 fs/disk.sh"
} > want.proto
python3 -I "$top/tools/mkfs.py" want.proto want.fs >/dev/null

# The disk the system is on, and one of the same size with nothing on
# it: 133 MB.
shape=1000,16,17
geometry=$(python3 -I "$top/tools/mkdisk.py" -p -g $shape \
    -b "$stand/hdboot.bin" -m "$stand/mbr.bin" disk.img a=root.fs \
    b=swap:8000 d=src.fs e=want.fs | tail -1)
rm -f new.img
dd if=/dev/zero of=new.img bs=512 count=0 seek=272000 2>/dev/null

TIMEOUT=${TIMEOUT:-7200} python3 -I "$top/tests/harness/runtest.py" \
    --hd disk.img,$geometry,xtide --hd2 new.img,$shape --until halting \
    --type "login: " "root" \
    --type "# " 'mount /dev/wd0d /usr/src; mount /dev/wd0e /mnt; sh /mnt/disk.sh > /tmp/out 2>&1; echo "disk: ma""de $?"' \
    --type "disk: made" 'sed "s/^#/:/" /tmp/out; umount /mnt; umount /usr/src; echo "@ex""it 00"; shutdown -h now going down' \
    --boot $name

serial=$out/serial.txt
if ! grep -q "^disk: made 0" "$serial"; then
    echo "$name: the system did not make the disk" >&2
    exit 1
fi
python3 -I "$top/tools/fsck.py" new.img
python3 -I "$top/tools/fsck.py" -p d new.img
if ! dd if=new.img bs=512 count=1 2>/dev/null | cmp -s - "$stand/hdboot.bin"; then
    echo "$name: the disk does not begin with the boot block" >&2
    exit 1
fi
# The root as the system had it when it dumped it.  That is the root
# built here, except for what a running system writes: its logs, the
# daemons' files and syslogd's and lpd's sockets, who is logged in and
# the terminals' modes, cron's directory, when atrun last ran, lpd's
# locks, acctd's configuration, sendmail's statistics, and /tmp.
# newfs gives a file system a lost+found, which the sources lack.
running='^/dev/log \|^/dev/printer \|^/dev/tty\|^/etc/acctd.cf \|^/tmp/\|^/usr/adm/\|^/usr/spool/at/lasttimedone \|^/usr/spool/lpd\|^/var/cron\|^/var/log/sendmail.st \|^/var/run/'
python3 -I "$top/tools/fsck.py" -l root.fs | grep -v "$running" > root.want
python3 -I "$top/tools/fsck.py" -l new.img | grep -v "$running" > root.got
python3 -I "$top/tools/fsck.py" -l src.fs > src.want
python3 -I "$top/tools/fsck.py" -p d -l new.img | grep -v '^/lost+found d ' \
    > src.got
for f in root src; do
    if ! diff $f.want $f.got > $f.diff; then
        head -20 $f.diff >&2
        echo "$name: the disk's $f file system is not what the system" \
            "has: $(grep -c '^[<>]' $f.diff) lines of $out/$f.diff" >&2
        exit 1
    fi
done

# Start from the disk it made, and nothing else.  The system builds
# /boot and the boot block there.  If the system's own tools built the
# ones it started from, its build must be the same.  The cross compiler
# and NASM make other code, so with TOOLS_BOOT=cross they need only be
# built.
same=
if [ "$TOOLS_BOOT" = native ]; then
    same='cmp boot /boot && cmp hdboot.bin /mdec/wduboot && '
fi
TIMEOUT=${TIMEOUT:-1800} python3 -I "$top/tests/harness/runtest.py" \
    --hd "$out/new.img",$shape,xtide --until halting \
    --type "login: " "root" \
    --type "# " "mount /dev/wd0d /usr/src; cd /usr/src/sys/i286stand && make && ${same}cp /unix /unix2 && echo \"disk: ma\"\"kes\"; df" \
    --type "# " 'cd /; umount /usr/src; echo "@ex""it 00"; shutdown -h now going down' \
    --boot $name-2
if ! grep -q "^disk: makes" "$top/obj/tests/$name-2/serial.txt"; then
    echo "$name: the system did not start from the disk it made, or did" \
        "not make /boot there as it was given it" >&2
    exit 1
fi
python3 -I "$top/tools/fsck.py" new.img
python3 -I "$top/tools/fsck.py" -p d new.img

# Start from the first disk, and start the second from /boot's prompt.
TIMEOUT=${TIMEOUT:-1800} python3 -I "$top/tests/harness/runtest.py" \
    --hd disk.img,$geometry,xtide --hd2 new.img,$shape --until halting \
    --type ": " "wd(1)" --type ": " "unix2" \
    --type "login: " "root" \
    --type "# " 'echo "@ex""it 00"; shutdown -h now going down' \
    --boot $name-3
serial=$top/obj/tests/$name-3/serial.txt
if ! grep -q "^wd(1) is drive 81, swapped with 80" "$serial" ||
    ! grep -q "^wd(0,0)unix2: " "$serial"; then
    echo "$name: /boot did not start the second disk as the first, or" \
        "that disk's /boot did not load its kernel ($serial)" >&2
    exit 1
fi
python3 -I "$top/tools/fsck.py" disk.img
echo "$name: the system made a disk, with $(wc -l < root.want | tr -d ' ')" \
    "names in its root and $(wc -l < src.want | tr -d ' ') in its sources," \
    "each what it has itself, started from it and made /boot there, and" \
    "started it from the first disk's /boot"

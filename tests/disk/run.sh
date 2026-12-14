#!/bin/sh
# Test that the system can set up a new hard disk to start from, the way
# 2.11BSD sets one up (usr/doc/2.10/setup.2.10).
#
# The machine has two emulated hard disks.  disk.img holds the system,
# with its sources on /usr/src.  new.img is blank, without even a label.
# The test boots the machine three times.
#
# The first boot is from disk.img.  The system sets up new.img with its
# own programs:
#
#	label new.img (disklabel): a the root, b the swap area, c all of
#	    the disk, d the sources;
#	make a file system for the root (newfs), restore a dump of
#	    disk.img's root onto it (dump, restor) and check it (fsck);
#	write the boot block to new.img (disklabel -B);
#	make a file system for the sources (newfs), copy /usr/src to it
#	    (tar) and check it.
#
# Both file systems on new.img must check clean (tools/fsck.py).  The
# root on new.img must hold what the root on disk.img holds, name for
# name: each file's contents, mode and owner, each hard link, each
# symbolic link and each device, except the files a running system
# writes.  The sources on new.img must be what tools/srcmk.py lists.
#
# The second boot is from new.img alone.  The system must come up, build
# /boot and the boot block from the sources on new.img, and copy its
# kernel to /unix2.  When the system's own tools built the /boot and
# boot block it started from (TOOLS_BOOT=native), the new builds must be
# identical to them.
#
# The third boot is from disk.img, with new.img attached as the second
# disk.  At /boot's prompt the test types wd(1).  This starts new.img as
# another system's disk is started (docs/boot.md): the BIOS's numbers
# for the two disks are swapped, so new.img is drive 80h.  At the prompt
# of new.img's own /boot, the test types unix2.  Only new.img has unix2,
# so its loading shows that new.img's boot block and /boot read new.img
# as the BIOS's first disk.  The kernel numbers the disks itself, so
# unix2 must come up with its root on disk.img.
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

# disk.sh, the script the first boot runs to set up new.img.  new.img
# has 272000 sectors.  The kernel gives a disk with no label a single
# partition that covers the whole disk.  disklabel writes the label
# through that partition, which is open while it does so, and the new
# label makes that partition smaller.  -W makes the kernel allow that.
# -r writes the label sector directly, because the kernel writes a label
# only over an existing one.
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

# disk.img, which holds the system, and new.img, a blank disk of the
# same size: 133 MB each.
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
    echo "$name: the first boot did not finish setting up new.img" >&2
    exit 1
fi
python3 -I "$top/tools/fsck.py" new.img
python3 -I "$top/tools/fsck.py" -p d new.img
if ! dd if=new.img bs=512 count=1 2>/dev/null | cmp -s - "$stand/hdboot.bin"; then
    echo "$name: new.img does not begin with the boot block" >&2
    exit 1
fi
# The root on new.img must match root.fs, the root built here and put
# on disk.img, except for what a running system writes: its logs, the
# daemons' files and syslogd's and lpd's sockets, who is logged in and
# the terminals' modes, cron's directory, when atrun last ran, lpd's
# locks, acctd's configuration, sendmail's statistics, and /tmp.
# The sources on new.img must match src.fs, except for lost+found:
# newfs makes one, and src.fs has none.
running='^/dev/log \|^/dev/printer \|^/dev/tty\|^/etc/acctd.cf \|^/tmp/\|^/usr/adm/\|^/usr/spool/at/lasttimedone \|^/usr/spool/lpd\|^/var/cron\|^/var/log/sendmail.st \|^/var/run/'
python3 -I "$top/tools/fsck.py" -l root.fs | grep -v "$running" > root.want
python3 -I "$top/tools/fsck.py" -l new.img | grep -v "$running" > root.got
python3 -I "$top/tools/fsck.py" -l src.fs > src.want
python3 -I "$top/tools/fsck.py" -p d -l new.img | grep -v '^/lost+found d ' \
    > src.got
for f in root src; do
    if ! diff $f.want $f.got > $f.diff; then
        head -20 $f.diff >&2
        echo "$name: the $f file system on new.img differs from disk.img's:" \
            "$(grep -c '^[<>]' $f.diff) lines of $out/$f.diff" >&2
        exit 1
    fi
done

# The second boot: from new.img alone.  The system builds /boot and the
# boot block from the sources on new.img.  With TOOLS_BOOT=native, the
# system's own tools built the /boot and boot block on new.img, so the
# new builds must be identical to them.  With TOOLS_BOOT=cross, the
# cross compiler and NASM built them, and those make different code, so
# the new builds need only succeed.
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
    echo "$name: the second boot, from new.img, did not come up, or its" \
        "builds of /boot and the boot block failed or differ from new.img's" >&2
    exit 1
fi
python3 -I "$top/tools/fsck.py" new.img
python3 -I "$top/tools/fsck.py" -p d new.img

# The third boot: from disk.img.  At /boot's prompt, wd(1) starts
# new.img.  At new.img's /boot prompt, unix2 loads the kernel that the
# second boot copied.
TIMEOUT=${TIMEOUT:-1800} python3 -I "$top/tests/harness/runtest.py" \
    --hd disk.img,$geometry,xtide --hd2 new.img,$shape --until halting \
    --type ": " "wd(1)" --type ": " "unix2" \
    --type "login: " "root" \
    --type "# " 'echo "@ex""it 00"; shutdown -h now going down' \
    --boot $name-3
serial=$top/obj/tests/$name-3/serial.txt
if ! grep -q "^wd(1) is drive 81, swapped with 80" "$serial" ||
    ! grep -q "^wd(0,0)unix2: " "$serial"; then
    echo "$name: disk.img's /boot did not start new.img as drive 80h, or" \
        "new.img's /boot did not load unix2 ($serial)" >&2
    exit 1
fi
python3 -I "$top/tools/fsck.py" disk.img
echo "$name: the system set up new.img, with" \
    "$(wc -l < root.want | tr -d ' ') names in its root and" \
    "$(wc -l < src.want | tr -d ' ') in its sources, each matching" \
    "disk.img's; started from new.img and built /boot there; and started" \
    "new.img from disk.img's /boot"

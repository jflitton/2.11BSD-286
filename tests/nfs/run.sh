#!/bin/sh
# Test the NFS server, unfsd, and portmap.  Boot the system from a hard
# disk with an Ethernet card, make directories to export, and start both
# as /etc/rc does (start.sh).  Then client.py, on the host, is the NFS
# client.  It sends every request of NFS version 3, of the mount protocol
# and of portmap, with what is right and with what is wrong, and checks
# each reply.  Then the server is stopped and started (restart.sh), and
# handles from before must still work.  Then /etc/exports is changed and
# the server told (change.sh).  At the end the system shows the files the
# client left (end.sh), and the file system is checked on the host.  What
# the system printed from start.sh on must match expected.
#
# The client's connections come through the emulator's network, so the
# server sees them from 10.0.2.2, and from ports above 1023: most of the
# exports in setup.sh are "insecure" for that reason.  One is not, and
# must be refused.
#
# ONLY names checks of client.py to run, in place of all.
#
# TOOLS, TOOLS_KERNEL, TOOLS_PROGRAMS, NETCARD and ROOTFS are as in
# tests/network.
# Run from the top of the repository after `. tools/env.sh`.
set -e
if [ "$EMU" = qemu ]; then
    echo "tests/nfs needs 86Box: the kernel is for a 286" >&2
    exit 2
fi
top=$(cd "$(dirname "$0")/../.." && pwd)
here=$top/tests/nfs
. "$top/tests/harness/system.sh"
out=$top/obj/tests/nfs$case
mkdir -p "$out"
[ -n "$ROOTFS" ] || buildsys

cd "$out"
cp "${ROOTFS:-$top/obj/root/root.fs}" root.fs
{
    echo "d /t 755"
    for f in setup start restart change end; do
        echo "f /$f.sh 644 $here/$f.sh"
    done
} > scripts.proto
python3 -I "$top/tools/mkfs.py" -s 200 scripts.proto scripts.fs >/dev/null
echo "on the other file system" > client.txt
echo "f /client.txt 644 client.txt" > other.proto
python3 -I "$top/tools/mkfs.py" -s 400 other.proto other.fs >/dev/null
geometry=$(python3 -I "$top/tools/mkdisk.py" -p -g 977,5,17 \
    -b "$stand/hdboot.bin" -m "$stand/mbr.bin" nfs.img a=root.fs \
    b=swap:4000 d=scripts.fs e=other.fs | tail -1)

rm -f handles.json
only=$(echo "${ONLY:-}" | tr , ' ')
TIMEOUT=${TIMEOUT:-3000} python3 -I "$top/tests/harness/runtest.py" \
    --hd nfs.img,$geometry,xtide --until halting \
    --net ${NETCARD:-ne2k8} --forward 2049 --forward 111 --forward 111/udp \
    --type "login: " root \
    --type "# " 'mount /dev/wd0d /mnt; sh /mnt/start.sh' \
    --host "nfs-ready" "python3 '$here/client.py' first $only" \
    --type "nfs-ready" 'sh /mnt/restart.sh' \
    --host "nfs-again" "python3 '$here/client.py' restart $only" \
    --type "nfs-again" 'sh /mnt/change.sh' \
    --host "nfs-changed" "python3 '$here/client.py' exports $only" \
    --type "nfs-changed" 'sh /mnt/end.sh' \
    --type "nfs-done" 'umount /mnt; echo "@ex""it 00"; sync; reboot -h' \
    --boot nfs$case || { cat host.txt; exit 1; }
cat host.txt
python3 -I "$top/tools/fsck.py" nfs.img
if [ -z "$only" ]; then
    tr -d '\r' < serial.txt | sed -n '/start\.sh$/,/^nfs-done/p' |\
        diff "$here/expected" -
fi

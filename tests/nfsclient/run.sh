#!/bin/sh
# Test the NFS client: mount_nfs, the kernel's part of it (sys_nfs.c), and
# mount, umount and df on a directory of a server.  The server is the
# system's own, unfsd, on the same machine, so the checks can look at a
# file from both sides and can stop the server.  One check has a server on
# the host instead, liar.py, which gives answers that unfsd never gives.
#
# The first start runs main.sh.  Its first check is files.c, which does
# about 200 things with files, once in a directory on the disk and once in
# one on the server, and must print the same both times.  The rest mounts,
# unmounts, and breaks things.  It ends with the directory mounted and the
# server dead, and the system must still shut down.  The second start
# (again.sh) has the directory in /etc/fstab.  At the end the file system
# is checked on the host, and what both printed must match expected.
#
# TOOLS, TOOLS_KERNEL, TOOLS_PROGRAMS and ROOTFS are as in tests/network.
# Run from the top of the repository after `. tools/env.sh`.
set -e
if [ "$EMU" = qemu ]; then
    echo "tests/nfsclient needs 86Box: the kernel is for a 286" >&2
    exit 2
fi
top=$(cd "$(dirname "$0")/../.." && pwd)
here=$top/tests/nfsclient
. "$top/tests/harness/system.sh"
out=$top/obj/tests/nfsclient$case
mkdir -p "$out"
[ -n "$ROOTFS" ] || buildsys

cd "$out"
cp "${ROOTFS:-$top/obj/root/root.fs}" root.fs
"$top/tools/cc" $ccflag -o files "$here/files.c"
# two disks on which the inode of /x is a file, and a device
printf 'first\nsecond\n' > x.txt
echo "f /x 644 x.txt" > file.proto
echo "c /x 644 99 0" > device.proto
for f in file device; do
    python3 -I "$top/tools/mkfs.py" -s 20 $f.proto $f.fs >/dev/null
done
rm -f port lies.txt
python3 -I "$here/liar.py" port lies.txt &
liar=$!
trap 'kill $liar 2>/dev/null' EXIT
trap 'exit 130' INT TERM
i=0
while [ ! -s port ]; do
    i=$((i + 1))
    [ $i -le 100 ] || { echo "liar.py did not start" >&2; exit 1; }
    sleep 0.1
done
{
    echo "d /t 755"
    echo "f /files 755 files"
    for f in setup main again; do
        echo "f /$f.sh 644 $here/$f.sh"
    done
    echo "f /device.fs 644 device.fs"
    echo "f /port 644 port"
    echo "l /huge files"
} > scripts.proto
python3 -I "$top/tools/mkfs.py" -s 200 scripts.proto scripts.fs >/dev/null
# the symbolic link's inode says that it is 2 GB long
python3 -I - scripts.fs <<'X'
import struct, sys
with open(sys.argv[1], "r+b") as f:
    fs = f.read()
    links = [o for o in range(2048, 2048 + 64 * 64, 64)
             if struct.unpack_from("<H", fs, o)[0] & 0o170000 == 0o120000]
    assert len(links) == 1
    f.seek(links[0] + 8)
    f.write(struct.pack("<l", 0x7fffffff))
X
geometry=$(python3 -I "$top/tools/mkdisk.py" -p -g 977,5,17 \
    -b "$stand/hdboot.bin" -m "$stand/mbr.bin" nfs.img a=root.fs \
    b=swap:4000 d=scripts.fs e=file.fs | tail -1)

rm -f said.txt
for script in main again; do
    TIMEOUT=${TIMEOUT:-1500} python3 -I "$top/tests/harness/runtest.py" \
        --hd nfs.img,$geometry,xtide --until halting --net ne2k8 \
        --type "login: " root \
        --type "# " "mount /dev/wd0d /mnt; sh /mnt/$script.sh" \
        --type "nfs-done" 'umount /mnt; echo "@ex""it 00"; sync; reboot -h' \
        --boot nfsclient$case
    tr -d '\r' < serial.txt | sed -n "/$script\\.sh\$/,/^nfs-done/p" |\
        sed 's/: [0-9]* Terminated/: Terminated/' >> said.txt
done
cat lies.txt >> said.txt
python3 -I "$top/tools/fsck.py" nfs.img
diff "$here/expected" said.txt
echo "nfsclient: a server's directory works as the disk does"

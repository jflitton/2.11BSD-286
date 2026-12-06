#!/bin/sh
# Test that a machine with an empty disk can be installed over the
# network from the system's packages.  Boot the system from a hard disk,
# with a diskette in the second drive, and have it format the diskette
# and make it the one to start from (flformat,
# /usr/src/sys/i286stand/buildmini), as tests/install does.
#
# Here, the system's packages are made from the root the build made
# (tools/pkg-base.py), with pkg's own (tools/pkg-self.py), and listed
# and signed with a key made for the test (tools/pkg-repo.py).  A
# server on the host gives them out.  Then the machine is started from
# the diskette, with a disk that has nothing on it, not even a label,
# and a network card on 86Box's network, SLiRP, where the host is
# 10.0.2.2.  On the miniroot it labels the disk and makes a file system
# there, sets up the network by hand, and names the server and its key
# in the new root's /etc/pkg.conf.  Then it installs every base- package
# and pkg there with pkg -r, makes the devices with the new root's
# MAKEDEV (chroot), checks the file system and gives the disk the boot
# block, as docs/self-hosting.md says.  The disk must then check clean
# and hold what the build's root holds, name for name, but for pkg's
# files in /var/db/pkg and /etc/pkg.conf.  Last, the machine is started
# from that disk alone.  It must come up, and pkg there must find every
# package installed and every file as installed.
#
# TOOLS, TOOLS_KERNEL, TOOLS_PROGRAMS and TOOLS_BOOT are as in
# tests/system (tests/harness/system.sh).
#
# Run from the top of the repository after `. tools/env.sh`.
set -e
if [ "$EMU" = qemu ]; then
    echo "tests/netinstall needs 86Box: the kernel is for a 286" >&2
    exit 2
fi
top=$(cd "$(dirname "$0")/../.." && pwd)
. "$top/tests/harness/system.sh"
name=netinstall$case
out=$top/obj/tests/$name
mkdir -p "$out"
buildsys
proto=$top/obj/build/root.proto
if [ "$TOOLS_PROGRAMS" = native ]; then
    proto=$top/obj/nbuild/root.proto
fi

cd "$out"
cp "$top/obj/root/root.fs" root.fs
rm -rf fs
mkdir fs
cat > fs/make.sh <<'EOF'
PATH=/bin:/sbin:/usr/sbin:/usr/ucb:/usr/bin
export PATH
flformat /dev/rfl1 < /dev/null || exit 1
sh /tmp/w/buildmini fl1 || exit 1
EOF
{
    echo "f /make.sh 644 fs/make.sh"
    echo "f /buildmini 755 $top/usr/src/sys/i286stand/buildmini"
} > want.proto
python3 -I "$top/tools/mkfs.py" want.proto want.fs >/dev/null

# The disk the system is on, and a diskette never formatted.
shape=977,5,17
geometry=$(python3 -I "$top/tools/mkdisk.py" -g $shape \
    -b "$stand/hdboot.bin" disk.img a=root.fs b=swap:8000 e=want.fs | tail -1)
python3 -I -c 'open("mini.img", "wb").write(b"\xa5" * 1474560)'

TIMEOUT=${TIMEOUT:-3600} python3 -I "$top/tests/harness/runtest.py" \
    --hd disk.img,$geometry,xtide --fdb mini.img --until halting \
    --type "login: " "root" \
    --type "# " 'mkdir /tmp/w; mount /dev/wd0e /tmp/w; sh /tmp/w/make.sh > /tmp/out 2>&1; echo "netinstall: ma""de $?"' \
    --type "netinstall: made" 'sed "s/^#/:/" /tmp/out; umount /tmp/w; echo "@ex""it 00"; shutdown -h now going down' \
    --boot $name
if ! grep -q "^netinstall: made 0" "$out/serial.txt"; then
    echo "$name: the system did not make the diskette" >&2
    exit 1
fi
python3 -I "$top/tools/fsck.py" mini.img
python3 -I "$top/tools/fsck.py" -x /miniroot mini.img > miniroot.fs
python3 -I "$top/tools/fsck.py" miniroot.fs

# The packages, their list, and the server, on a port of the host's
# that is free.  SLiRP takes the system's connections to 10.0.2.2 to
# the host's own address, 127.0.0.1.
rm -rf repo port key
mkdir -p repo/All
python3 -I "$top/tools/pkg-base.py" packages "$proto" 1 repo/All >/dev/null
python3 -I "$top/tools/pkg-self.py" package "$(dirname "$proto")/dest" \
    repo/All >/dev/null
pub=$(python3 -I "$top/tools/pkg-repo.py" keygen key)
python3 -I "$top/tools/pkg-repo.py" index repo key >/dev/null
python3 -I -c 'import functools, http.server, os, sys
s = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(
    http.server.SimpleHTTPRequestHandler, directory=sys.argv[1]))
open(sys.argv[2] + ".new", "w").write("%d\n" % s.server_address[1])
os.rename(sys.argv[2] + ".new", sys.argv[2])
s.serve_forever()' repo port 2> server.log &
server=$!
trap 'kill $server 2>/dev/null' EXIT
while [ ! -s port ]; do
    sleep 1
done
port=$(cat port)

# Start from the diskette, and install onto the empty disk.  The
# miniroot's shell is at the console, the screen and keyboard.  It is
# made to start a shell that reads the serial port, and that shell is
# given the rest.  The label is the one the kernel makes for a disk
# without one, with a root and swap as the build's /etc/fstab has them.
sectors=272000
shape=1000,16,17
rm -f new.img
dd if=/dev/zero of=new.img bs=512 count=0 seek=$sectors 2>/dev/null
TIMEOUT=${TIMEOUT:-7200} python3 -I "$top/tests/harness/runtest.py" \
    --hd "$out/new.img",$shape,xtide --fda "$out/mini.img" \
    --until halting --net ne2k8:300:3 \
    --key "# " 'sh < /dev/tty00 > /dev/tty00 2>&1' \
    --type "# " "disklabel wd0 | sed '/^[0-9]* partitions:/,\$d' > /tmp/l; echo '3 partitions:' >> /tmp/l" \
    --type "# " "echo ' a: 96000 0 2.11BSD 1024 1024' >> /tmp/l; echo ' b: 16000 96000 swap' >> /tmp/l; echo ' c: $sectors 0 unused 0 0' >> /tmp/l" \
    --type "# " 'disklabel -W wd0 && disklabel -R -r wd0 /tmp/l && disklabel -N wd0 && newfs wd0a && mount /dev/wd0a /mnt; echo "netinstall: la""bel $?"' \
    --type "netinstall: label" 'ifconfig ne0 inet 10.0.2.15 netmask 255.255.255.0 up; echo "netinstall: n""et $?"; route add default 10.0.2.2 1; echo "netinstall: ro""ute"' \
    --type "netinstall: route" "umask 022; mkdir /mnt/etc; echo server http://10.0.2.2:$port/ > /mnt/etc/pkg.conf; echo key $pub >> /mnt/etc/pkg.conf; echo \"netinstall: con\"\"f \$?\"" \
    --type "netinstall: conf" "date; pkg -r /mnt install -y -x '^base-' '^pkg\$'; echo \"netinstall: pk\"\"g \$?\"; date" \
    --type "netinstall: pkg" 'chroot /mnt /bin/sh -c "cd /dev; sh MAKEDEV all"; echo "netinstall: de""v $?"' \
    --type "netinstall: dev" 'umount /mnt && fsck -y /dev/rwd0a && disklabel -B wd0; echo "netinstall: bo""ot $?"' \
    --type "netinstall: boot" 'echo "@ex""it 00"; sync; reboot -h' \
    --boot $name-2
serial=$top/obj/tests/$name-2/serial.txt
for step in "label 0" "net 0" "conf 0" "pkg 0" "dev 0" "boot 0"; do
    if ! grep -q "^netinstall: $step" "$serial"; then
        echo "$name: on the miniroot, the step that ends \"$step\" did" \
            "not" >&2
        exit 1
    fi
done
# route's exit status is not to be had: upstream's main returns
# nothing.  It prints the route it added, and the error if it failed.
if ! tr -d '\r' < "$serial" | grep -q '^add net default: gateway 10\.0\.2\.2$'; then
    echo "$name: on the miniroot, route did not add the default route" >&2
    exit 1
fi
python3 -I "$top/tools/fsck.py" new.img
if ! dd if=new.img bs=512 count=1 2>/dev/null | cmp -s - "$stand/hdboot.bin"; then
    echo "$name: the disk does not begin with the boot block" >&2
    exit 1
fi
# What pkg keeps: its records of what it installed, and the package
# lists, which the build's root does not have; and pkg.conf.
pkgs='^/var/db/pkg/\|^/etc/pkg\.conf '
python3 -I "$top/tools/fsck.py" -l root.fs | grep -v "$pkgs" > root.want
python3 -I "$top/tools/fsck.py" -l new.img | grep -v "$pkgs" > root.got
if ! diff root.want root.got > root.diff; then
    head -20 root.diff >&2
    echo "$name: the disk's root is not what the build made:" \
        "$(grep -c '^[<>]' root.diff) lines of $out/root.diff" >&2
    exit 1
fi
npkg=$(ls repo/All | wc -l | tr -d ' ')

# Start from the disk it was installed on, and nothing else.
TIMEOUT=${TIMEOUT:-1800} python3 -I "$top/tests/harness/runtest.py" \
    --hd "$out/new.img",$shape,xtide --until halting \
    --type "login: " "root" \
    --type "# " 'pkg info | wc -l; pkg check -a; echo "netinstall: ch""eck $?"' \
    --type "netinstall: check" 'echo "@ex""it 00"; shutdown -h now going down' \
    --boot $name-3
serial=$top/obj/tests/$name-3/serial.txt
if ! grep -q "^netinstall: check 0" "$serial"; then
    echo "$name: the system did not start from the disk it was" \
        "installed on, or pkg check found a file changed" >&2
    exit 1
fi
if ! tr -d '\r' < "$serial" | grep -q "^ *$npkg\$"; then
    echo "$name: pkg info does not list the $npkg packages installed" >&2
    exit 1
fi
python3 -I "$top/tools/fsck.py" new.img
echo "$name: a machine started from the diskette the system made" \
    "installed $npkg packages over the network onto a disk with nothing" \
    "on it, $(wc -l < root.want | tr -d ' ') names as the build has" \
    "them, and started from that"

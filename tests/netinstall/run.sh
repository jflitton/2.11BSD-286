#!/bin/sh
# Test that a machine with an empty disk can be installed over the
# network from the system's packages.  Boot the system from a hard disk,
# with a diskette in the second drive, and have it format the diskette
# and make it the one to start from (flformat,
# /usr/src/sys/i286stand/buildmini), as tests/install does.
#
# Here, the system's packages are made from the root the build made
# (tools/pkg-base.py), with pkg's own (tools/pkg-self.py), and listed
# and signed with a key made for the test (tools/pkg-repo.py).  A server
# on the host gives them out, and a second repository, fill, of 600
# packages that are each only a directory, whose list is longer than 64K:
# pkg reads a list a line at a time, so a list may be any size.  install
# gets both lists, and pkg must then find the last of fill's packages.
# Then the machine is started from the
# diskette, with a disk that has nothing on it, not even a label, and a
# network card on 86Box's network, SLiRP, where the host is 10.0.2.2.
# On the miniroot it names the server and its key in /etc/pkg.conf, and
# runs install, as docs/install.md says, answering its questions, with a
# serial mouse on COM2.  install sets up the network, labels the disk,
# makes a file system there, installs the system there with pkg -r,
# makes the devices, writes the settings, gives the disk the boot block,
# and asks for root's password, which is given at the keyboard, as
# passwd reads it from the terminal.  pkg must have installed itself
# first, and the system must have gunzip, with which its pkg unpacks
# packages: the miniroot's pkg runs the miniroot's.  Then the test
# installs the optional packages there too.  The disk must then check
# clean, read by fsck -n, which leaves it as it is, and hold what the
# build's root holds, name for name, but for pkg's files in /var/db/pkg
# and /etc/pkg.conf and the settings install wrote, which must be the
# answers given.  Last, the machine is started from that disk alone.  It
# must come up with the name given, root must log in with the password
# given, and pkg there must find every package installed and every file
# as installed.  The disk must be marked clean before that start, so
# that it does not check the disk: newfs made it clean, and nothing
# since has left it otherwise.  marks.txt in obj/tests/netinstall-2 has
# the time at which each of install's steps, and each package, began.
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
    echo "f /install.sh 755 $top/usr/src/sys/i286stand/install.sh"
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
rm -rf repo fill port key
mkdir -p repo/All fill/All
python3 -I "$top/tools/pkg-base.py" packages "$proto" 1 repo/All >/dev/null
python3 -I "$top/tools/pkg-self.py" package "$(dirname "$proto")/dest" \
    repo/All >/dev/null
python3 -I -c 'import importlib.util, sys
spec = importlib.util.spec_from_file_location("pkg_build", sys.argv[1])
b = importlib.util.module_from_spec(spec)
spec.loader.exec_module(b)
for i in range(600):
    b.write([("name", "fill%03d" % i), ("version", "1"),
             ("comment", "A package to make the list long")], [],
            [b.Member("usr", "d", 0o755)], sys.argv[2])' \
    "$top/tools/pkg-build.py" fill/All
pub=$(python3 -I "$top/tools/pkg-repo.py" keygen key)
python3 -I "$top/tools/pkg-repo.py" index repo key >/dev/null
python3 -I "$top/tools/pkg-repo.py" index fill key >/dev/null
if [ "$(wc -c < fill/index)" -le 65536 ]; then
    echo "$name: fill's list is not longer than 64K" >&2
    exit 1
fi
python3 -I -c 'import functools, http.server, os, sys
s = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(
    http.server.SimpleHTTPRequestHandler, directory="."))
open(sys.argv[1] + ".new", "w").write("%d\n" % s.server_address[1])
os.rename(sys.argv[1] + ".new", sys.argv[1])
s.serve_forever()' port 2> server.log &
server=$!
trap 'kill $server 2>/dev/null' EXIT
while [ ! -s port ]; do
    sleep 1
done
port=$(cat port)

# Start from the diskette, and install onto the empty disk.  The
# miniroot's shell is at the console, the screen and keyboard.  It is
# made to start a shell that reads the serial port, and that shell is
# given the rest.  install's partition is given what it offers: a root
# of all the disk but 16 MB of swap at its end.  The disk is 504 MB,
# 1024 cylinders of 16 heads and 63 sectors, so the root is far past
# 64 MB.
sectors=1032192
shape=1024,16,63
rm -f new.img
dd if=/dev/zero of=new.img bs=512 count=0 seek=$sectors 2>/dev/null
TIMEOUT=${TIMEOUT:-7200} python3 -I "$top/tests/harness/runtest.py" \
    --hd "$out/new.img",$shape,xtide --fda "$out/mini.img" \
    --until halting --net ne2k8:300:3 --mark "..." \
    --key "# " 'sh < /dev/tty00 > /dev/tty00 2>&1' \
    --type "# " "echo server http://10.0.2.2:$port/repo/ > /etc/pkg.conf; echo key $pub >> /etc/pkg.conf; echo \"netinstall: con\"\"f \$?\"" \
    --type "netinstall: conf" "echo repo fill http://10.0.2.2:$port/fill/ $pub >> /etc/pkg.conf; echo \"netinstall: fi\"\"ll \$?\"" \
    --type "netinstall: fill" 'date; install; echo "netinstall: in""stall $?"; date' \
    --type "Hostname [pc286]: " "" \
    --type "IP address: " "10.0.2.15" \
    --type "[255.255.255.0]: " "" \
    --type "Default router [10.0.2.1]: " "10.0.2.2" \
    --type "[10.0.2.2]: " "" \
    --type "30 MB)? [n] " "" \
    --type "[none] " "com2" \
    --type "[wd0] " "" \
    --type "[16]: " "" \
    --type "none) [0]: " "" \
    --type "LOST. [n] " "y" \
    --key "New password:" "Root286x" \
    --key "Retype new password:" "Root286x" \
    --type "netinstall: install" 'mount /dev/wd0a /mnt && test -x /mnt/usr/local/gunzip; echo "netinstall: gun""zip $?"' \
    --type "netinstall: gunzip" 'pkg -r /mnt search -r fill fill599; echo "netinstall: se""arch $?"' \
    --type "netinstall: search" 'pkg -r /mnt install -y -r main -x .; echo "netinstall: re""st $?"' \
    --type "netinstall: rest" 'umount /mnt && fsck -n -f /dev/rwd0a; echo "netinstall: ch""eck $?"' \
    --type "netinstall: check" 'echo "@ex""it 00"; sync; reboot -h' \
    --boot $name-2
serial=$top/obj/tests/$name-2/serial.txt
for step in "conf 0" "fill 0" "install 0" "gunzip 0" "search 0" "rest 0" \
    "check 0"; do
    if ! grep -q "^netinstall: $step" "$serial"; then
        echo "$name: on the miniroot, the step that ends \"$step\" did" \
            "not" >&2
        exit 1
    fi
done
if ! grep -q '^fill599-1 ' "$serial"; then
    echo "$name: pkg did not find the last package of a list longer" \
        "than 64K" >&2
    exit 1
fi
if grep -q 'file system full' "$serial"; then
    echo "$name: a file system filled up during the install" >&2
    exit 1
fi
if tr -d '\r' < "$serial" | grep -q '?  no$'; then
    echo "$name: fsck found something to fix on the disk installed" >&2
    exit 1
fi
if ! grep -q '^\[1/[0-9]*\] Installing pkg-' "$serial"; then
    echo "$name: pkg did not install itself first" >&2
    exit 1
fi
python3 -I "$top/tools/fsck.py" new.img
# Marked clean, so that its first start does not check it.
python3 -I - "$top/tools/fsck.py" new.img "$name" <<'EOF' || exit 1
import importlib.util, sys
spec = importlib.util.spec_from_file_location("fsck", sys.argv[1])
fsck = importlib.util.module_from_spec(spec)
spec.loader.exec_module(fsck)
if not fsck.Fs(fsck.partition(sys.argv[2], "a")).flags & 0x2000:
    sys.exit("%s: the disk installed is not marked clean, so its first "
             "start would check it" % sys.argv[3])
EOF
if ! dd if=new.img bs=512 count=1 2>/dev/null | cmp -s - "$stand/hdboot.bin"; then
    echo "$name: the disk does not begin with the boot block" >&2
    exit 1
fi
# What pkg keeps: its records of what it installed, and the package
# lists, which the build's root does not have; and pkg.conf.  And the
# settings install wrote, which must be the answers given, and the
# password files, which root's password changed.
pkgs='^/var/db/pkg/\|^/etc/pkg\.conf \|^/etc/rc\.conf \|^/etc/hosts \|^/etc/resolv\.conf '
pkgs="$pkgs"'\|^/etc/master\.passwd \|^/etc/passwd '
pkgs="$pkgs"'\|^/etc/passwd\.dir \|^/etc/passwd\.pag '
for want in "/etc/rc.conf:^hostname=pc286\$" "/etc/rc.conf:^interface=ne0\$" \
    "/etc/rc.conf:^address=10.0.2.15\$" "/etc/rc.conf:^netmask=255.255.255.0\$" \
    "/etc/rc.conf:^gateway=10.0.2.2\$" "/etc/rc.conf:^mouse=tty01\$" \
    "/etc/hosts:^10.0.2.15	pc286\$" "/etc/resolv.conf:^nameserver 10.0.2.2\$"; do
    if ! python3 -I "$top/tools/fsck.py" -x "${want%%:*}" new.img |
        grep -q "${want#*:}"; then
        echo "$name: ${want%%:*} has no line ${want#*:}" >&2
        exit 1
    fi
done
# rc.conf is the system's but for the lines install wrote: none of it is
# lost.  netsetup once rewrote it through the diskette's /tmp, which had
# no room for it all.
set='^#* *\(hostname\|interface\|address\|netmask\|gateway\|mouse\)='
python3 -I "$top/tools/fsck.py" -x /etc/rc.conf root.fs | grep -v "$set" > rc.want
python3 -I "$top/tools/fsck.py" -x /etc/rc.conf new.img | grep -v "$set" > rc.got
if ! cmp -s rc.want rc.got; then
    echo "$name: /etc/rc.conf is not the system's, but for install's lines" >&2
    diff rc.want rc.got | head >&2
    exit 1
fi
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
    --hd "$out/new.img",$shape,xtide --until halting --net ne2k8:300:3 \
    --type "login: " "root" \
    --type "Password:" "Root286x" \
    --type "# " 'pkg info | wc -l; pkg check -a; echo "netinstall: ch""eck $?"' \
    --type "netinstall: check" 'echo "@ex""it 00"; shutdown -h now going down' \
    --boot $name-3
serial=$top/obj/tests/$name-3/serial.txt
if ! grep -q "UNIX (pc286)" "$serial" ||
    ! grep -q "^netinstall: check 0" "$serial"; then
    echo "$name: the system did not start from the disk it was" \
        "installed on with the name given, root did not log in with the" \
        "password given, or pkg check found a file changed" >&2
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

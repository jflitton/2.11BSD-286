#!/bin/sh
# Test that a machine with an empty hard disk can be installed over the
# network from the system's packages.  The test boots the machine three
# times.
#
# The first boot is from the emulated hard disk disk.img, with a blank
# diskette, mini.img, in the second diskette drive.  The system formats
# mini.img and makes it the install diskette (flformat,
# /usr/src/sys/i286stand/buildmini), as tests/install does.
#
# The test then makes the packages on the host.  The system's packages
# are made from the build's root (tools/pkg-base.py), and pkg's own
# package by tools/pkg-self.py.  Their index is signed with a key made
# for the test (tools/pkg-repo.py).  A web server on the host serves
# them, and also a second repository, fill: 600 packages that each hold
# only a directory, so that fill's index is longer than 64K.  pkg reads
# an index a line at a time, so an index of any size must work: install
# fetches both indexes, and pkg must then find fill599, the last package
# in fill.
#
# The second boot is from mini.img, with a blank hard disk, new.img,
# without even a label, and an NE2000 card on 86Box's SLiRP network,
# where the host is 10.0.2.2.  In the miniroot's shell, the test puts
# the server's address and the key in /etc/pkg.conf, and runs install
# as docs/install.md says, answering its questions, including a serial
# mouse on COM2.  install finds the card, so it must ask whether to
# install from the network or from diskettes, and offer the network.  The
# addresses come by DHCP, from SLiRP's DHCP server, as install offers.
# With ADDRESS=typed in the environment the test answers n to DHCP
# instead and types the addresses, for install's other way.  install sets up the network, labels new.img, makes a
# file system on it, installs the system there with pkg -r, makes the
# devices, writes the settings, writes the boot block, and asks for
# root's password.  The test types the password at the keyboard,
# because passwd reads it from the console.  Then the test installs the
# optional packages on new.img too.  The checks:
#
#	pkg installed itself before any other package;
#	new.img has gunzip, which the installed pkg uses to unpack
#	    packages.  The install used the miniroot's gunzip, so the
#	    install succeeding proves nothing about new.img's;
#	new.img's file system checks clean with fsck -n, which changes
#	    nothing, and is marked clean, so the third boot does not check
#	    it.  newfs marked it clean, and nothing since may clear the
#	    mark;
#	new.img holds what the build's root holds, name for name, except
#	    pkg's records in /var/db/pkg, /etc/pkg.conf, the password
#	    files, and the settings install wrote, which must match the
#	    answers given.
#
# The third boot is from new.img alone.  The system must come up named
# pc286, the name given; root must log in with the password given; and
# pkg check must find every package installed and every file as
# installed.  With DHCP, the new system must have got its address as it
# started (/etc/netstart runs dhclient), and dhclient must have put the
# address on pc286's line of /etc/hosts and SLiRP's name server in
# /etc/resolv.conf.
#
# obj/tests/netinstall-2/marks.txt has the time at which each of
# install's steps, and each package, began.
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

# disk.img, which holds the system, and mini.img, a diskette that was
# never formatted: every byte is 0xA5.
shape=977,5,17
geometry=$(python3 -I "$top/tools/mkdisk.py" -g $shape \
    -b "$stand/hdboot.bin" disk.img a=root.fs b=swap:8000 e=want.fs | tail -1)
python3 -I -c 'open("mini.img", "wb").write(b"\xa5" * 1474560)'

# The first boot: from disk.img, making mini.img.
TIMEOUT=${TIMEOUT:-3600} python3 -I "$top/tests/harness/runtest.py" \
    --hd disk.img,$geometry,xtide --fdb mini.img --until halting \
    --type "login: " "root" \
    --type "# " 'mkdir /tmp/w; mount /dev/wd0e /tmp/w; sh /tmp/w/make.sh > /tmp/out 2>&1; echo "netinstall: ma""de $?"' \
    --type "netinstall: made" 'sed "s/^#/:/" /tmp/out; umount /tmp/w; echo "@ex""it 00"; shutdown -h now going down' \
    --boot $name
if ! grep -q "^netinstall: made 0" "$out/serial.txt"; then
    echo "$name: the first boot did not make the install diskette" >&2
    exit 1
fi
python3 -I "$top/tools/fsck.py" mini.img
python3 -I "$top/tools/fsck.py" -x /miniroot mini.img > miniroot.fs
python3 -I "$top/tools/fsck.py" miniroot.fs

# Make the packages and their indexes, and start the web server on a
# free port on the host.  SLiRP sends the system's connections for
# 10.0.2.2 to the host's own address, 127.0.0.1.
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
    echo "$name: fill's index is not longer than 64K" >&2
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

# The second boot: from mini.img, installing onto new.img.  As in
# tests/install, the test types one command at the console keyboard to
# start a second shell on the serial port, and types the rest of the
# commands at the second shell.  new.img is a 40 MB drive (820
# cylinders, 6 heads, 17 sectors), as many a 286 has.  The test accepts
# the layout install offers, but with 4 MB of swap, so that the root
# holds every package.  A second, blank disk, big.img (504 MB: 1024
# cylinders, 16 heads, 63 sectors), is wd1.  Before install, the test runs
# partition three times, and writes no label:
#
#	on wd0 as install does when the sources are wanted.  partition must
#	    say that a 40 MB disk has no room for them, and exit with 2;
#	on wd0 for the system alone.  Swap of 32 MB leaves the root less
#	    than 18 MB, which partition must refuse, and ask again.  Swap
#	    of 1 MB must then give a root of 39 MB;
#	on wd1 with the sources.  partition must offer a /usr/src of 64
#	    MB, refuse the 32 MB typed, as the sources need 40, and ask
#	    again.
sectors=83640
shape=820,6,17
rm -f new.img big.img
# netsetup's questions, and what the new system's files must then say.
if [ "${ADDRESS:-dhcp}" = typed ]; then
    set -- --type "Hostname [pc286]: " "" \
        --type "(y or n) [y]: " "n" \
        --type "IP address: " "10.0.2.15" \
        --type "[255.255.255.0]: " "" \
        --type "Default router [10.0.2.1]: " "10.0.2.2" \
        --type "[10.0.2.2]: " "" \
        --type "start-up (y or n) [y]: " "n"
    settings='/etc/rc.conf:^address=10.0.2.15$
/etc/rc.conf:^ntpdate=NO$
/etc/rc.conf:^gateway=10.0.2.2$
/etc/hosts:^10.0.2.15	pc286$
/etc/resolv.conf:^nameserver 10.0.2.2$'
else
    set -- --type "Hostname [pc286]: " "" \
        --type "(y or n) [y]: " "" \
        --type "start-up (y or n) [y]: " "n"
    settings='/etc/rc.conf:^address=dhcp$
/etc/rc.conf:^ntpdate=NO$
/etc/hosts:^127.0.0.1	pc286$'
fi
dd if=/dev/zero of=new.img bs=512 count=0 seek=$sectors 2>/dev/null
dd if=/dev/zero of=big.img bs=512 count=0 seek=1032192 2>/dev/null
TIMEOUT=${TIMEOUT:-7200} python3 -I "$top/tests/harness/runtest.py" \
    --hd "$out/new.img",$shape,xtide --hd2 "$out/big.img",1024,16,63 \
    --fda "$out/mini.img" \
    --until halting --net ne2k8:300:3 --mark "..." \
    --key "# " 'sh < /dev/tty00 > /dev/tty00 2>&1' \
    --type "# " "echo server http://10.0.2.2:$port/repo/ > /etc/pkg.conf; echo key $pub >> /etc/pkg.conf; echo \"netinstall: con\"\"f \$?\"" \
    --type "netinstall: conf" "echo repo fill http://10.0.2.2:$port/fill/ $pub >> /etc/pkg.conf; echo \"netinstall: fi\"\"ll \$?\"" \
    --type "netinstall: fill" 'partition wd0 64; echo "netinstall: sm""all $?"' \
    --type "netinstall: small" 'partition wd0; echo "netinstall: ro""ot $?"' \
    --type "[16]: " "32" \
    --type "none) [0]: " "" \
    --type "[16]: " "1" \
    --type "none) [0]: " "" \
    --type "LOST. [n] " "n" \
    --type "netinstall: root" 'partition wd1 64; echo "netinstall: sr""c $?"' \
    --type "[16]: " "" \
    --type "none) [64]: " "32" \
    --type "[16]: " "" \
    --type "none) [64]: " "" \
    --type "LOST. [n] " "n" \
    --type "netinstall: src" 'date; install; echo "netinstall: in""stall $?"; date' \
    --type "(n or d)? [n] " "" \
    "$@" \
    --type "35 MB)? [n] " "" \
    --type "[none] " "com2" \
    --type "[wd0] " "" \
    --type "[16]: " "4" \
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
for step in "conf 0" "fill 0" "small 2" "root 1" "src 1" "install 0" \
    "gunzip 0" "search 0" "rest 0" "check 0"; do
    if ! grep -q "^netinstall: $step" "$serial"; then
        echo "$name: on the miniroot, the step that should print" \
            "\"netinstall: $step\" did not" >&2
        exit 1
    fi
done
# Each check: what partition must print, then what it shows.
for want in \
    "^partition: wd0: too small for the source code|refused the sources on 40 MB" \
    "^That leaves less than 18 MB for the root|refused 32 MB of swap on 40 MB" \
    "^  a  root        39 MB|gave a root of 39 MB for 1 MB of swap on 40 MB" \
    "^The source code needs a partition of at least 40 MB|refused a /usr/src of 32 MB"; do
    if ! grep -q "${want%%|*}" "$serial"; then
        echo "$name: partition never ${want#*|}" >&2
        exit 1
    fi
done
if ! grep -q '^fill599-1 ' "$serial"; then
    echo "$name: pkg did not find fill599, the last package in fill's" \
        "index, which is longer than 64K" >&2
    exit 1
fi
if grep -q 'file system full' "$serial"; then
    echo "$name: a file system filled up during the install" >&2
    exit 1
fi
if tr -d '\r' < "$serial" | grep -q '?  no$'; then
    echo "$name: fsck -n found something to fix on new.img" >&2
    exit 1
fi
if ! grep -q '^\[1/[0-9]*\] Installing pkg-' "$serial"; then
    echo "$name: pkg did not install itself first" >&2
    exit 1
fi
python3 -I "$top/tools/fsck.py" new.img
# new.img's file system must be marked clean, so that the third boot
# does not check it.
python3 -I - "$top/tools/fsck.py" new.img "$name" <<'EOF' || exit 1
import importlib.util, sys
spec = importlib.util.spec_from_file_location("fsck", sys.argv[1])
fsck = importlib.util.module_from_spec(spec)
spec.loader.exec_module(fsck)
if not fsck.Fs(fsck.partition(sys.argv[2], "a")).flags & 0x2000:
    sys.exit("%s: new.img's file system is not marked clean, so the "
             "third boot would check it" % sys.argv[3])
EOF
if ! dd if=new.img bs=512 count=1 2>/dev/null | cmp -s - "$stand/hdboot.bin"; then
    echo "$name: new.img does not begin with the boot block" >&2
    exit 1
fi
# Files left out when new.img is compared with the build's root: pkg's
# records of what it installed and its copies of the indexes
# (/var/db/pkg), which the build's root lacks; /etc/pkg.conf; the
# settings install wrote, which are checked against the answers given;
# and the password files, which root's new password changed.
pkgs='^/var/db/pkg/\|^/etc/pkg\.conf \|^/etc/rc\.conf \|^/etc/hosts \|^/etc/resolv\.conf '
pkgs="$pkgs"'\|^/etc/master\.passwd \|^/etc/passwd '
pkgs="$pkgs"'\|^/etc/passwd\.dir \|^/etc/passwd\.pag '
echo "/etc/rc.conf:^hostname=pc286\$
/etc/rc.conf:^interface=ne0\$
/etc/rc.conf:^netmask=255.255.255.0\$
/etc/rc.conf:^mouse=tty01\$
$settings" > settings.want
while read -r want; do
    if ! python3 -I "$top/tools/fsck.py" -x "${want%%:*}" new.img |
        grep -q "${want#*:}"; then
        echo "$name: ${want%%:*} has no line ${want#*:}" >&2
        exit 1
    fi
done < settings.want
# new.img's /etc/rc.conf must match the build's in every line except
# those install wrote: no line may be lost.  netsetup once rewrote
# rc.conf through the miniroot's /tmp, which had no room for the whole
# file, and lines were lost.
set='^#* *\(hostname\|interface\|address\|netmask\|gateway\|mouse\)='
python3 -I "$top/tools/fsck.py" -x /etc/rc.conf root.fs | grep -v "$set" > rc.want
python3 -I "$top/tools/fsck.py" -x /etc/rc.conf new.img | grep -v "$set" > rc.got
if ! cmp -s rc.want rc.got; then
    echo "$name: new.img's /etc/rc.conf differs from the build's in" \
        "lines install did not write" >&2
    diff rc.want rc.got | head >&2
    exit 1
fi
python3 -I "$top/tools/fsck.py" -l root.fs | grep -v "$pkgs" > root.want
python3 -I "$top/tools/fsck.py" -l new.img | grep -v "$pkgs" > root.got
if ! diff root.want root.got > root.diff; then
    head -20 root.diff >&2
    echo "$name: the root on new.img differs from the build's root:" \
        "$(grep -c '^[<>]' root.diff) lines of $out/root.diff" >&2
    exit 1
fi
npkg=$(ls repo/All | wc -l | tr -d ' ')

# The third boot: from new.img alone.
TIMEOUT=${TIMEOUT:-1800} python3 -I "$top/tests/harness/runtest.py" \
    --hd "$out/new.img",$shape,xtide --until halting --net ne2k8:300:3 \
    --type "login: " "root" \
    --type "Password:" "Root286x" \
    --type "# " 'pkg info | wc -l; pkg check -a; echo "netinstall: ch""eck $?"' \
    --type "netinstall: check" 'ifconfig ne0 | sed "s/^/if: /"; sed "s/^/hosts: /" /etc/hosts; sed "s/^/resolv: /" /etc/resolv.conf; echo "netinstall: ne""t"' \
    --type "netinstall: net" 'echo "@ex""it 00"; shutdown -h now going down' \
    --boot $name-3
serial=$top/obj/tests/$name-3/serial.txt
if ! grep -q "UNIX (pc286)" "$serial" ||
    ! grep -q "^netinstall: check 0" "$serial"; then
    echo "$name: the third boot, from new.img, did not come up named" \
        "pc286, root did not log in with the password given, or pkg" \
        "check found a changed file" >&2
    exit 1
fi
if ! tr -d '\r' < "$serial" | grep -q "^ *$npkg\$"; then
    echo "$name: pkg info does not list the $npkg packages installed" >&2
    exit 1
fi
if [ "${ADDRESS:-dhcp}" = dhcp ]; then
    for want in "if: .*inet 10.0.2.15 netmask 0xffffff00 " \
        "hosts: 10.0.2.15[[:space:]][[:space:]]*pc286" \
        "resolv: nameserver 10.0.2.3"; do
        if ! tr -d '\r' < "$serial" | grep -q "^$want"; then
            echo "$name: the third boot did not get its address by DHCP" \
                "as it started: no line \"$want\"" >&2
            exit 1
        fi
    done
fi
python3 -I "$top/tools/fsck.py" new.img
echo "$name: booted from the install diskette the system made, the" \
    "machine installed $npkg packages over the network onto the blank" \
    "new.img, $(wc -l < root.want | tr -d ' ') names matching the build's" \
    "root; and new.img then booted"

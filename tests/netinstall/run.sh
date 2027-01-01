#!/bin/sh
# Test that a machine with an empty hard disk can be installed over the
# network from the system's packages.  The test boots the machine four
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
# The second boot is from mini.img on a machine with no display adapter,
# the AT clone.  The miniroot's shell must come up on COM1.
#
# The third boot is from mini.img, with a blank hard disk, new.img,
# without even a label, and an NE2000 card on 86Box's SLiRP network,
# where the host is 10.0.2.2.  This machine has a display.  The test types
# -h at /boot's prompt, which puts the console on COM1, and does the whole
# install from there (docs/install.md).  tests/install and tests/flinstall
# install from the keyboard.  In the miniroot's shell, the test puts
# the server's address and the key in /etc/pkg.conf, and runs install
# as docs/install.md says, answering its questions, including a serial
# mouse on COM2.  install finds the card, so it must ask whether to
# install from the network or from diskettes, and offer the network.  The
# addresses come by DHCP, from SLiRP's DHCP server, as install offers.
# With ADDRESS=typed in the environment the test answers n to DHCP
# instead and types the addresses, for install's other way.  install
# sets up the network, labels new.img, makes a file system on it,
# installs the system there with pkg -r, makes the devices, writes the
# settings, writes the boot block, and asks for root's password, which
# passwd reads from the console.  install asks whether to install the C
# compiler and nroff: the test answers no to the compiler
# and takes nroff, which install offers.  Then the test installs the
# optional packages on new.img too.
#
# install must also ask whether the kernel comes from the network or from
# the install diskette.  Before the install, the test answers the
# diskette twice, on install's standard input, which then ends, so that
# install stops before it changes anything.  With no diskette in the
# drive, install must say that it takes the kernel from the network.
# With a blank diskette, it must say that it is not the install diskette
# and ask again.  In the install itself the test takes the network's
# kernel, which install offers.  With KERNEL_FROM=diskette in the
# environment it answers the diskette.  The server then has another
# kernel and another /boot, each with a line added at its end.  new.img
# must have the diskette's as /unix and /boot, and the server's kernel as
# /unix.old.
#
# The checks:
#
#	pkg installed itself before any other package;
#	after install, new.img has nroff and no compiler, as answered;
#	new.img has gunzip, which the installed pkg uses to unpack
#	    packages.  The install used the miniroot's gunzip, so the
#	    install succeeding proves nothing about new.img's;
#	new.img's file system checks clean with fsck -n, which changes
#	    nothing, and is marked clean, so the fourth boot does not check
#	    it.  newfs marked it clean, and nothing since may clear the
#	    mark;
#	new.img holds what the build's root holds, name for name, except
#	    pkg's records in /var/db/pkg, /etc/pkg.conf, the password
#	    files, and the settings install wrote, which must match the
#	    answers given.  With KERNEL_FROM=diskette it has /unix.old
#	    besides.
#
# The fourth boot is from new.img alone.  The system must come up named
# pc286, the name given; root must log in with the password given; and
# pkg check must find every package installed and every file as
# installed, but for /unix and /boot with KERNEL_FROM=diskette.  With
# DHCP, the new system must have got its address as it
# started (/etc/netstart runs dhclient), and dhclient must have put the
# address on pc286's line of /etc/hosts and SLiRP's name server in
# /etc/resolv.conf.
#
# obj/tests/netinstall-3/marks.txt has the time at which each of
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

# The second boot: from mini.img, with no display adapter.
CPU=at VIDEO=none TIMEOUT=${TIMEOUT:-300} \
    python3 -I "$top/tests/harness/runtest.py" --fda mini.img \
    --type "# " 'tty; echo "@ex""it 00"' \
    --boot $name-2
if ! grep -q "^Type \`install'" "$top/obj/tests/$name-2/serial.txt"; then
    echo "$name: with no display, the miniroot did not say to type install" >&2
    exit 1
fi

# Make the packages and their indexes, and start the web server on a
# free port on the host.  SLiRP sends the system's connections for
# 10.0.2.2 to the host's own address, 127.0.0.1.
rm -rf repo fill port key
mkdir -p repo/All fill/All
from=${KERNEL_FROM:-network}
served=$proto
if [ "$from" = diskette ]; then
    # The server's own kernel and /boot.  They are never started.
    for f in unix boot; do
        python3 -I "$top/tools/fsck.py" -x /$f root.fs > server.$f
        echo "the server's" >> server.$f
    done
    sed "s|^\(f /\(unix\) [^ ]*\) .*|\1 $out/server.\2|
        s|^\(f /\(boot\) [^ ]*\) .*|\1 $out/server.\2|" "$proto" > served.proto
    if [ "$(grep -c " $out/server\." served.proto)" != 2 ]; then
        echo "$name: $proto has no line for /unix or /boot" >&2
        exit 1
    fi
    served=served.proto
fi
# Version 2, because a package may need a base- package of a 1.x version or
# later (NEEDS in pkg-base.py).
python3 -I "$top/tools/pkg-base.py" packages "$served" 2 repo/All >/dev/null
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

# The third boot: from mini.img, installing onto new.img, with everything
# typed at the serial port.  new.img is a 40 MB drive (820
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
if [ "$from" = diskette ]; then
    set -- --type "this diskette (n or d)? [n] " "d" "$@"
else
    set -- --type "this diskette (n or d)? [n] " "" "$@"
fi
python3 -I -c 'open("blank.img", "wb").write(b"\xe5" * 1474560)'
dd if=/dev/zero of=new.img bs=512 count=0 seek=$sectors 2>/dev/null
dd if=/dev/zero of=big.img bs=512 count=0 seek=1032192 2>/dev/null
TIMEOUT=${TIMEOUT:-7200} python3 -I "$top/tests/harness/runtest.py" \
    --hd "$out/new.img",$shape,xtide --hd2 "$out/big.img",1024,16,63 \
    --fda "$out/mini.img" \
    --until halting --net ne2k8:300:3 --mark "..." \
    --type ": " "-h" \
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
    --diskette "netinstall: src" none \
    --type "netinstall: src" '(echo n; echo d) | install; s=$?; echo; echo "netinstall: em""pty $s"' \
    --diskette "netinstall: empty" blank.img \
    --type "netinstall: empty" '(echo n; echo d) | install; s=$?; echo; echo "netinstall: bl""ank $s"' \
    --diskette "netinstall: blank" mini.img \
    --type "netinstall: blank" 'date; install; echo "netinstall: in""stall $?"; date' \
    --type "from diskettes (n or d)? [n] " "" \
    "$@" \
    --type "35 MB)? [n] " "" \
    --type "(3 MB)? [y] " "n" \
    --type "(1 MB)? [y] " "" \
    --type "[none] " "com2" \
    --type "[wd0] " "" \
    --type "MBR? [whole] " "" \
    --type "[16]: " "4" \
    --type "none) [0]: " "" \
    --type "LOST. [n] " "y" \
    --type "New password:" "Root286x" \
    --type "Retype new password:" "Root286x" \
    --type "netinstall: install" 'mount /dev/wd0a /mnt && test -x /mnt/usr/local/gunzip; echo "netinstall: gun""zip $?"' \
    --type "netinstall: gunzip" 'test -x /mnt/usr/bin/nroff && test ! -f /mnt/bin/cc && test ! -d /mnt/usr/include; echo "netinstall: se""ts $?"' \
    --type "netinstall: sets" 'pkg -r /mnt search -r fill fill599; echo "netinstall: se""arch $?"' \
    --type "netinstall: search" 'pkg -r /mnt install -y -r main -x .; echo "netinstall: re""st $?"' \
    --type "netinstall: rest" 'umount /mnt && fsck -n -f /dev/rwd0a; echo "netinstall: ch""eck $?"' \
    --type "netinstall: check" 'echo "@ex""it 00"; sync; reboot -h' \
    --boot $name-3
serial=$top/obj/tests/$name-3/serial.txt
for step in "conf 0" "fill 0" "small 2" "root 1" "src 1" "empty 1" \
    "blank 1" "install 0" "gunzip 0" "sets 0" "search 0" "rest 0" "check 0"; do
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
# What install must say of the diskette, with none in the drive and then
# with a blank one, after which it must ask again.
tr -d '\r' < "$serial" > said
if ! sed -n '/^netinstall: src/,/^netinstall: empty/p' said |
    grep -q "The diskette can't be read.  The kernel will come from the network"; then
    echo "$name: with no diskette in the drive, install did not say that it" \
        "takes the kernel from the network" >&2
    exit 1
fi
sed -n '/^netinstall: empty/,/^netinstall: blank/p' said > said.blank
if ! grep -q 'That is not the install diskette' said.blank ||
    [ "$(grep -c 'this diskette (n or d)?' said.blank)" != 2 ]; then
    echo "$name: with a blank diskette in the drive, install did not say" \
        "that it is not the install diskette and ask again" >&2
    exit 1
fi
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
# new.img's file system must be marked clean, so that the fourth boot
# does not check it.
python3 -I - "$top/tools/fsck.py" new.img "$name" <<'EOF' || exit 1
import importlib.util, sys
spec = importlib.util.spec_from_file_location("fsck", sys.argv[1])
fsck = importlib.util.module_from_spec(spec)
spec.loader.exec_module(fsck)
if not fsck.Fs(fsck.partition(sys.argv[2], "a")).flags & 0x2000:
    sys.exit("%s: new.img's file system is not marked clean, so the "
             "fourth boot would check it" % sys.argv[3])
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
# With the diskette's kernel, /unix and /boot must be the diskette's, and
# /unix.old the server's.  The comparison with the build's root, below,
# has their modes and owners.
if [ "$from" = diskette ]; then
    pkgs="$pkgs"'\|^/unix\.old '
    for f in unix boot; do
        python3 -I "$top/tools/fsck.py" -x /$f mini.img > diskette.$f
        python3 -I "$top/tools/fsck.py" -x /$f new.img > new.$f
        if cmp -s diskette.$f server.$f || ! cmp -s diskette.$f new.$f; then
            echo "$name: new.img's /$f is not the install diskette's" >&2
            exit 1
        fi
    done
    python3 -I "$top/tools/fsck.py" -x /unix.old new.img > new.unix.old
    if ! cmp -s server.unix new.unix.old; then
        echo "$name: new.img's /unix.old is not the server's kernel" >&2
        exit 1
    fi
fi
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

# The fourth boot: from new.img alone.
TIMEOUT=${TIMEOUT:-1800} python3 -I "$top/tests/harness/runtest.py" \
    --hd "$out/new.img",$shape,xtide --until halting --net ne2k8:300:3 \
    --type "login: " "root" \
    --type "Password:" "Root286x" \
    --type "# " 'pkg info | wc -l; pkg check -a; echo "netinstall: ch""eck $?"' \
    --type "netinstall: check" 'ifconfig ne0 | sed "s/^/if: /"; sed "s/^/hosts: /" /etc/hosts; sed "s/^/resolv: /" /etc/resolv.conf; echo "netinstall: ne""t"' \
    --type "netinstall: net" 'echo "@ex""it 00"; shutdown -h now going down' \
    --boot $name-4
serial=$top/obj/tests/$name-4/serial.txt
changed=
check=0
if [ "$from" = diskette ]; then
    changed="/boot /unix "
    check=1
fi
if ! grep -q "UNIX (pc286)" "$serial" ||
    ! grep -q "^netinstall: check $check" "$serial" ||
    [ "$(tr -d '\r' < "$serial" |
        sed -n 's/^base-kernel-2: checksum mismatch for //p' | sort |
        tr '\n' ' ')" != "$changed" ] ||
    [ "$(tr -d '\r' < "$serial" | grep -c '^[a-z0-9-]*-1: ')" != \
        "$(echo $changed | wc -w | tr -d ' ')" ]; then
    echo "$name: the fourth boot, from new.img, did not come up named" \
        "pc286, root did not log in with the password given, or pkg" \
        "check found other changed files than \"$changed\"" >&2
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
            echo "$name: the fourth boot did not get its address by DHCP" \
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

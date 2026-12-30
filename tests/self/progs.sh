#!/bin/sh
# Test that the system builds its libraries, its programs, their data
# files and its manual from the upstream Makefiles of /usr/src, and
# installs them.  The test boots the system with its sources.  Using
# its own make, compiler, assembler and linker, the system runs in
# /usr/src what 2.11BSD's Makefile there is for:
#
#	make build
#	make installsrc
#
# make build does this, in order:
#
#	builds the C library and installs it;
#	builds the compiler with that library and installs the compiler;
#	builds the C library and the compiler again, with the installed
#	    ones, and installs them;
#	builds the other libraries and installs them;
#	builds everything else, share first and the manual last, and
#	    installs it.
#
# The root file system must then be as it was before.  That root is
# what the same Makefiles made on the build host (make -C usr/src,
# tools/build/build.sh).  The checks (tests/self/progs.py):
#
#	each installed file has the contents, mode, owner and group that
#	    the root had for it, and each library has the same members;
#	everything else is as it was, with nothing gone and nothing new;
#	each file the Makefiles installed on the build host was
#	    installed on the system too;
#	make reported no failure.  A Makefile that runs make in its
#	    subdirectories may carry on past a failure, so the end
#	    result alone does not show it.
#
# A pass shows that the system's make and shell read the Makefiles as
# the build host's do, and that the tools behave the same on the 286 as
# on the host.
#
#	sh tests/self/progs.sh [DIR ...]
#
# With DIR arguments, each a directory of usr/src with a Makefile
# (lib/libc, bin, usr.bin/yacc, share, man), the system instead runs
#
#	make
#	make install
#
# in each, in the order given.  Kermit's makefile has a target for each
# system, so there the first command is make bsd211, as in new/Makefile.
# Everything those directories' Makefiles installed on the build host
# must have been installed on the system.
#
# The whole build takes more than ten hours of 286 time.  The machine
# emulates the faster processor unless CPU=286 is in the environment,
# as in tests/self/changed.sh.  With ROOTFS set, that root file system
# is booted and no root is made.  With SHARE set, the test's directory
# in obj/tests has SHARE added to its name (tests/self/split.sh).
#
# Some differences are expected and not compared: a manual page shows
# the date it was formatted, so pages are compared without that date;
# the files listed in tests/self/differs are not built the same way
# each time, so their contents are not compared; and the files listed
# in tests/self/running change while the system runs.
#
# Run from the top of the repository after `. tools/env.sh`.
set -e
if [ "$EMU" = qemu ]; then
    echo "tests/self needs 86Box: the kernel is for a 286" >&2
    exit 2
fi
top=$(cd "$(dirname "$0")/../.." && pwd)
. "$top/tests/harness/system.sh"
export CPU=${CPU:-486}
dirs=$*
name=self$case-progs${SHARE:+-$SHARE}
out=$top/obj/tests/$name
mkdir -p "$out"
if [ -z "$ROOTFS" ]; then
    buildsys
    ROOTFS=$top/obj/root/root.fs
else
    buildbase
fi

cd "$out"
cp "$ROOTFS" root.fs
rm -rf fs
mkdir -p fs/src
python3 -I "$top/tools/srcmk.py" fs/src
# self.sh, the script the system runs.  make's output for each run goes
# to its own log file in /usr/src, and self.sh shows the end of the log
# if a run fails.  self.sh first writes /usr/src/made; the files newer
# than /usr/src/made afterwards are the ones the runs installed.
if [ -n "$dirs" ]; then
    runs=$dirs
else
    runs="build installsrc"
fi
cat > fs/make.sh <<EOF
PATH=/bin:/sbin:/usr/sbin:/usr/ucb:/usr/bin
export PATH
date
date > /usr/src/made
sleep 2
for d in $runs
do
	log=/usr/src/log.\`echo \$d | tr / .\`
	case "$dirs" in
	"")	run="cd /usr/src && make \$d" ;;
	*)	case \$d in
		new/kermit*)	target=bsd211 ;;
		*)		target= ;;
		esac
		run="cd /usr/src/\$d && make \$target && make install" ;;
	esac
	if (eval \$run) > \$log 2>&1
	then
		echo "self: made \$d"
	else
		tail -20 \$log
		echo "self: FAILED \$d"
	fi
done
find /bin /sbin /lib /etc /usr/bin /usr/ucb /usr/sbin /usr/libexec \\
    /usr/games /usr/local /usr/new /usr/share /usr/lib /usr/man /var/db \\
    /usr/dict /usr/libdata /usr/skel /var/log /usr/include \\
    -newer /usr/src/made -type f -print > /newer.list
sync
date
EOF
echo "f /make.sh 644 fs/make.sh" > want.proto
# Make the sources older than anything the system builds from them,
# whatever its clock says.
python3 -I "$top/tools/mkfs.py" -s 64000 -t $(($(date +%s) - 172800)) \
    fs/src/proto src.fs >/dev/null
python3 -I "$top/tools/mkfs.py" want.proto want.fs >/dev/null
geometry=$(python3 -I "$top/tools/mkdisk.py" -p -g 1000,16,17 \
    -b "$stand/hdboot.bin" -m "$stand/mbr.bin" self.img a=root.fs \
    b=swap:8000 d=src.fs e=want.fs | tail -1)
TIMEOUT=${TIMEOUT:-90000} python3 -I "$top/tests/harness/runtest.py" \
    --hd self.img,$geometry,xtide --until halting \
    --type "login: " "root" \
    --type "# " 'mount /dev/wd0d /usr/src; mount /dev/wd0e /mnt; sh /mnt/make.sh; echo "self: do""ne"' \
    --type "self: done" 'umount /mnt; umount /usr/src; echo "@ex""it 00"; shutdown -h now going down' \
    --boot $name

serial=$top/obj/tests/$name/serial.txt
if grep -q "^self: FAILED" "$serial"; then
    grep -B20 "^self: FAILED" "$serial" >&2
    echo "$name: the make run shown above failed ($out/self.img," \
        "/usr/src/log.*)" >&2
    exit 1
fi
if ! grep -q "^self: done" "$serial"; then
    echo "$name: self.sh did not get to the end" >&2
    exit 1
fi
# Find failures that make reported but carried on past.  make prints a
# line starting "*** " for a command that failed, unless it was told to
# ignore that command, when the line ends "(ignored)".  make's last line
# for a Makefile it could not carry on with ends "Stop.".
: > failed
for d in $runs; do
    python3 -I "$top/tools/fsck.py" -p d -x "/log.$(echo $d | tr / .)" \
        self.img | tr -d '\r' | grep -E '^\*\*\* |Stop\.$' |
        grep -v '(ignored)$' | sed "s|^|$d: |" >> failed || true
done
if [ -s failed ]; then
    cat failed >&2
    echo "$name: make reported the failures above ($out/self.img," \
        "/usr/src/log.*)" >&2
    exit 1
fi
python3 -I "$top/tools/fsck.py" -l root.fs > before.list
python3 -I "$top/tools/fsck.py" -p a -l self.img > after.list
python3 -I "$top/tools/fsck.py" -p a -x /newer.list self.img > newer.list
# With no DIR, check every directory usr/src's Makefile names.
python3 -I "$top/tests/self/progs.py" "$top" "$out" $name ${dirs:-$(sed -n \
    's/^[LS][IR][BC]DIR=//p' "$top/usr/src/Makefile")}

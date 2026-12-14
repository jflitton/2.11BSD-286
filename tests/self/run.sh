#!/bin/sh
# Test that the system can build itself.  The machine boots from a hard
# disk, self.img, that holds the sources on a file system of their own,
# /usr/src.  Using its own make, compiler, assembler and linker, the
# system builds /boot and the boot blocks there, from sys/i286stand's
# Makefile.  It also builds the kernel, from the Makefile that its own
# config writes in sys/PC from sys/conf/PC, together with the other
# files config writes.
#
# Each object file, the kernel, /boot and each file config writes must
# match, byte for byte, what the same sources produce on the build host
# with the system's own tools compiled for the host (obj/nstand,
# obj/nPC).  Partition e of self.img holds the host's copies for the
# comparison.
#
# The system then builds the kernel once more, so that its version line
# says it was made on the system, and installs that kernel and /boot
# (make; make install).  The machine restarts from self.img.  It must
# come up on the new kernel, with the previous kernel kept as
# /unix.old, and root must log in.
#
# PARTS says what to build: "stand", "kernel" or both (the default).
# The libraries, the programs, the data files and the manual are not
# built here.  The system builds those with usr/src's upstream Makefile
# (make build), and tests/self/progs.sh has it do that, just as
# upstream builds its kernel separately from them.
#
# TOOLS, TOOLS_KERNEL, TOOLS_PROGRAMS and TOOLS_BOOT work as in
# tests/system (tests/harness/system.sh).  They choose which tools built
# the system that then does the building.  Whichever tools built it,
# what that system builds is compared with the output of the system's
# own tools compiled for the host.  With ROOTFS set, that root file
# system is booted instead of the one made here.
#
# With HOST set, no machine boots.  The same Makefiles run on the build
# host, in seconds, under the host's make, with the system's compiler,
# assembler and linker compiled for the host (tests/self/host.sh).  The
# output is compared the same way.  A host run shows that the Makefiles
# name the right files, flags and order.  Only a run on the emulated
# machine shows that the tools behave the same on the 286 as on the
# host.  The same goes for config's output, because a host run does not
# run config.  For the libraries, the programs, share and the manual,
# the host test is tests/make/run.sh.
#
# With SHARE set, the test's directory in obj/tests has SHARE added to
# its name.  tests/self/split.sh boots two or three machines at once,
# each building its own share of the work, and SHARE keeps their
# directories apart.
#
# Run from the top of the repository after `. tools/env.sh`.
set -e
if [ "$EMU" = qemu ]; then
    echo "tests/self needs 86Box: the kernel is for a 286" >&2
    exit 2
fi
top=$(cd "$(dirname "$0")/../.." && pwd)
src=$top/usr/src
. "$top/tests/harness/system.sh"
name=self$case${HOST:+-host}${SHARE:+-$SHARE}
out=$top/obj/tests/$name
mkdir -p "$out"

if [ -z "$ROOTFS" ]; then
    buildsys
    ROOTFS=$top/obj/root/root.fs
else
    buildbase
fi
# Build on the host what the system must build, for the comparison.
mk -C "$src/sys/PC" TOOLS=native
mk -C "$src/sys/i286stand" TOOLS=native
npc=$top/obj/nPC
nstand=$top/obj/nstand

# Which parts to build: stand (/boot and the boot blocks), kernel.
PARTS=${PARTS:-"stand kernel"}
for p in $PARTS; do
    case $p in
    stand|kernel) ;;
    libc|libs|progs|data)
        echo "PARTS: the libraries, the programs, share and the manual" \
            "are tests/self/progs.sh's, and tests/make/run.sh's where" \
            "the system is built" >&2
        exit 2 ;;
    *)  echo "PARTS is of stand and kernel, not $p" >&2
        exit 2 ;;
    esac
done
has() {
    case " $PARTS " in *" $1 "*) return 0 ;; esac
    return 1
}

# Two file systems.  src.fs is /usr/src: the sources and their Makefiles
# (tools/srcmk.py), where the system leaves what it builds.  want.fs has
# each file as the host built it, in the directory where the system
# builds that file.  want.fs also has check.sh, which compares one
# directory's files, and self.sh, the script the system runs.  The
# kernel records the date it was built, so self.sh gives the system's
# build the date of the kernel built on the host, and the two kernels
# can match.
cd "$out"
cp "$ROOTFS" root.fs
rm -rf fs
mkdir -p fs/src
python3 -I "$top/tools/srcmk.py" fs/src
date=$(sed -n 's/.*(\(.*\)).*/\1/p' "$npc/vers.c")
: > want.proto
dirs=" "
# want DIRECTORY FILE...: the system must build the FILEs in that
# directory of /usr/src.
want() {
    d=$1
    shift
    p=
    for part in $(echo "$d" | tr / ' '); do
        p=$p/$part
        case $dirs in
        *" $p "*) ;;
        *)  echo "d $p 755" >> want.proto; dirs="$dirs$p " ;;
        esac
    done
    for f; do
        echo "f /$d/$(basename "$f") 644 $f" >> want.proto
    done
}
if has stand; then
    want sys/i286stand "$nstand"/*.bin "$nstand"/*.o "$nstand/boot" \
        "$nstand/memtest"
fi
# The files config writes in sys/PC and sys/h.  The host build of the
# kernel ran the host-compiled config to write them too
# (obj/nPC/config).
if has kernel; then
    want sys/PC $(make -s -C "$src/sys/PC" table | sed -n 's/^OBJS //p' |
        tr ' ' '\n' | sed "s|^|$npc/|") "$npc/unix" "$npc"/config/PC/*
    want sys/h "$npc/config/h/localopts.h"
fi
n=$(awk '$1 == "f" { n++ } END { print n + 0 }' want.proto)
cat > fs/check.sh <<'EOF'
n=0
for f in `ls /mnt/$1`
do
	if test -f /mnt/$1/$f
	then
		if cmp -s /mnt/$1/$f /usr/src/$1/$f
		then
			n=`expr $n + 1`
		else
			echo "DIFFERS $1/$f"
		fi
	fi
done
echo "same $1 $n"
EOF
{
    echo "PATH=/bin:/sbin:/usr/sbin:/usr/ucb:/usr/bin"
    echo "export PATH"
    echo "DATE=$date"
    echo "export DATE"
    echo "date"
    if has stand; then
        echo "cd /usr/src/sys/i286stand && make -k"
        echo "sh /mnt/check.sh sys/i286stand"
    fi
    if has kernel; then
        echo "cd /usr/src/sys/conf && ./config PC && cd ../PC && make -k"
        echo "sh /mnt/check.sh sys/PC; sh /mnt/check.sh sys/h"
    fi
    echo "date"
    echo 'echo "self: made"'
} > fs/self.sh
cat > fs/install.sh <<'EOF'
PATH=/bin:/sbin:/usr/sbin:/usr/ucb:/usr/bin
export PATH
DATE="made here"
export DATE
cd /usr/src/sys/i286stand && make install &&
cd /usr/src/sys/PC && make && make install &&
cmp /unix unix && cmp /boot ../i286stand/boot && echo "self: installed"
EOF
for f in check.sh self.sh install.sh; do
    echo "f /$f 644 fs/$f" >> want.proto
done
if [ -n "$HOST" ]; then
    . "$top/tests/self/host.sh"
    exit 0
fi
# Make the sources older than anything the system builds from them,
# whatever its clock says.
python3 -I "$top/tools/mkfs.py" -s 64000 -t $(($(date +%s) - 172800)) \
    fs/src/proto src.fs >/dev/null
python3 -I "$top/tools/mkfs.py" want.proto want.fs >/dev/null

geometry=$(python3 -I "$top/tools/mkdisk.py" -p -g 1000,16,17 \
    -b "$stand/hdboot.bin" -m "$stand/mbr.bin" self.img a=root.fs \
    b=swap:8000 d=src.fs e=want.fs | tail -1)
install='sh /mnt/install.sh; '
has kernel && has stand || install=
TIMEOUT=${TIMEOUT:-90000} python3 -I "$top/tests/harness/runtest.py" \
    --hd self.img,$geometry,xtide --until halting \
    --type "login: " "root" \
    --type "# " 'mount /dev/wd0d /usr/src; mount /dev/wd0e /mnt; sh /mnt/self.sh' \
    --type "self: made" "${install}umount /mnt; umount /usr/src" \
    --type "# " 'echo "@ex""it 00"; shutdown -h now going down' \
    --boot $name

serial=$out/serial.txt
if grep -q "^DIFFERS " "$serial"; then
    grep "^DIFFERS " "$serial" >&2
    echo "$name: the files listed above, as the system built them," \
        "differ from the host's" >&2
    exit 1
fi
got=$(tr -d '\r' < "$serial" | awk '/^same / { n += $3 } END { print n + 0 }')
if [ "$got" != "$n" ]; then
    echo "$name: only $got of $n files the system built match the host's" >&2
    exit 1
fi
if ! grep -q "halting" "$serial"; then
    echo "$name: the system did not come down" >&2
    exit 1
fi
python3 -I "$top/tools/fsck.py" self.img
python3 -I "$top/tools/fsck.py" -p d self.img
if [ -z "$install" ]; then
    echo "$name: the system built $n of its own files ($PARTS), each" \
        "identical to the host's"
    exit 0
fi
if ! grep -q "^self: installed" "$serial"; then
    echo "$name: the kernel and /boot were not installed" >&2
    exit 1
fi

# The second boot: on the kernel and /boot the system built.
TIMEOUT=${TIMEOUT:-600} python3 -I "$top/tests/harness/runtest.py" \
    --hd "$out/self.img",$geometry,xtide --until halting \
    --type "login: " "root" \
    --type "# " 'ls -l /unix /unix.old; echo "@ex""it 00"; shutdown -h now going down' \
    --boot $name-2
if ! grep -q "^2.11 BSD UNIX for the 286 (made here)" \
    "$top/obj/tests/$name-2/serial.txt"; then
    echo "$name: the system did not start on the kernel it made" >&2
    exit 1
fi
python3 -I "$top/tools/fsck.py" self.img
echo "$name: the system built $n of its own files ($PARTS), each" \
    "identical to the host's, installed its kernel and /boot, and" \
    "started on them"

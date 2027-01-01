#!/bin/sh
# Build the system on the host the way the system builds itself
# (docs/build-internals.md).  The build uses upstream's Makefiles, run by
# the host's make, with the system's commands in forms that run on the
# host (commands.sh).  It installs into a separate root, as `make
# install` installs into the system's own.  usr/src/GNUmakefile runs
# this script: make -C usr/src builds the system, and make -C usr/src
# root also makes the root file system, obj/root/root.fs, which the
# tests boot.
#
#	sh tools/build/build.sh [root]
#
# Settings from the environment, as the GNUmakefile passes them:
#
#	TOOLS		native: the system's own compiler, assembler and
#			linker, built for the host (tools/cc -ccom),
#			in obj/nbuild.  Or cross: the cross compiler, in
#			obj/build (docs/building-and-testing.md).
#	KERNEL, STAND	the kernel to install as /unix, and the directory
#			that holds /boot and the boot blocks.  By default
#			they come from the same kind of build: obj/nPC and
#			obj/nstand for native, obj/PC and obj/stand for
#			cross.  The kernel's and the boot programs' own
#			GNUmakefiles build them, as upstream builds them
#			separately.
#	ROOTDISK	the disk the root is on, for /etc/fstab.  By
#			default wd0, the first disk on the AT disk
#			controller.  Or sd0, the first SCSI disk, or
#			another.
#	ROOTSIZE	the root file system's size in 1K blocks.  By
#			default 28000, which leaves room for what a system
#			in use writes there.
#	STRIP		no, to keep the symbols in the root's programs
#	WHOLE		yes, to build everything again if a header has changed
#			since everything was last built.  A release is built
#			this way.  Without it, a changed header has only the
#			directories that use it built again.
#	SERVER		no, to start Python anew for each command (step 1).
#			The build then makes the same files, with more than
#			twice as much processor time.
#	JOBS		how many commands make may run at once.  By
#			default as many as the host has processors.
#			With 1 the build does one thing at a time.
#
# The steps, in OUT, which is obj/nbuild or obj/build:
#
#  1. Build the tools the build runs.  In obj/host: the system's
#     compiler, assembler and linker for the host
#     (usr/src/lib/ccom/i286), and its yacc, lex, nroff, eqn and zic
#     (host.mk).  In obj/nlib: the C library, built with those
#     (usr/src/lib/libc/i286).  And OUT/bin, the commands.  Then start
#     server.py, which runs those of them that are Python scripts, until
#     the build ends.  With the cross compiler, first build the
#     libraries that its programs link with, from its own objects.  The
#     Makefiles of the C library and the other libraries build them into
#     a separate root, OUT/xlib/dest.  Building them runs steps 2 and 4
#     in OUT/xlib, for lib/libc and usr.lib only.  obj/lib's C library
#     (usr/src/lib/libc/i286 TOOLS=cross) is installed in OUT/xlib/dest
#     first.  Steps 3 and 4 do not use these libraries, so the libraries
#     are built while those steps run.
#  2. Copy usr/src to OUT/root/usr/src, keeping what earlier builds
#     made there (stage.py).  Clean each directory whose Makefile or
#     sources have changed, and each where something was compiled that
#     includes a header that has changed.  When something every program
#     is built with has changed, rebuild everything.  That means the
#     compiler, its tools, or nroff and its macros, which format the
#     manual.  A header that is new or gone does too, because it can
#     change which file an #include finds.
#  3. Make the root, OUT/dest, from scratch.  etc's distribution target
#     makes its directories, /etc and /dev (usr/src/etc/Makefile).
#     tape.py adds the files of 2.11BSD's distribution that /usr/src
#     does not build.
#  4. Build the C library and the compiler and install them in
#     OUT/dest, then the other libraries, as make build in usr/src does,
#     but only once.  A system that builds itself already has a C
#     library.  The C library's Makefile links a program with the
#     installed C library before it installs the new one
#     (lib/libc/i286/sys's mkstubs).  So the root first gets
#     obj/nlib's C library, and make build's own replaces it.  make
#     build does everything twice, so that the newly built compiler
#     builds the library and itself.  Here the compiler that runs is the
#     one built for the host either way.  When a library has changed,
#     the programs are rebuilt.  When the C library has changed, the
#     compiler is rebuilt.
#  5. Build the rest: make in each of usr/src's SRCDIR, then make
#     installsrc to install what each built.  Before that, install the
#     scripts that the manual's Makefiles run, which a system has before
#     it builds anything.  A command that fails fails the build, and the
#     build says where (OUT/log).  Programs that upstream has but does
#     not build, and that were ported, are built too but not installed
#     (EXTRA).  The tests install them where they test them.  Last, warn
#     of each program whose deepest calls may need more stack than it
#     has (tools/stackuse.py), which is not an error.
#  6. Install the kernel and the boot programs, as their Makefiles
#     install them.  With root, record pkg as a package installed from
#     its repository (tools/pkg-self.py), then make the root file system
#     from OUT/dest (proto.py) and /usr/include (tools/ccproto.py).
#
# Steps 3 to 5 run only when one of their inputs has changed since they
# last finished.  Each file is compared by size and time
# (OUT/built-with).  The inputs are the sources except the kernel's,
# the headers, the tools, and the libraries the steps start with.
# Otherwise OUT/dest is kept as they left it, and only step 6 runs
# again.  A build with nothing changed takes seconds.
#
# Each program is also kept with its symbols in OUT/syms, under the
# name it is installed by (install.py).
#
# With JOBS, make builds the directories that a Makefile lists at once:
# lib/libc's parts, usr.lib's libraries and usr/src's SRCDIR.  libplot's
# parts are built at once before the rest of usr.lib, as it takes the
# longest.  Each directory is built one command at a time (rules.mk).  The
# directories' output is mixed in the log, and make's last lines name the
# directory that failed.
set -e
top=$(cd "$(dirname "$0")/../.." && pwd)
here=$top/tools/build
TOOLS=${TOOLS:-native}
case $TOOLS in
native) out=$top/obj/nbuild k=nPC s=nstand ;;
cross)  out=$top/obj/build k=PC s=stand ;;
*)      echo "build: TOOLS is native or cross" >&2; exit 2 ;;
esac
kernel=${KERNEL:-$top/obj/$k/unix}
stand=${STAND:-$top/obj/$s}
ROOTDISK=${ROOTDISK:-wd0}
ROOTSIZE=${ROOTSIZE:-28000}
export STRIP
JOBS=${JOBS:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 1)}
case $JOBS in
''|*[!0-9]*|0*) echo "build: JOBS is a number, 1 or more" >&2; exit 2 ;;
esac
# What the GNUmakefile's make passes on is not meant for the Makefiles
# run here.
unset MAKEFLAGS MFLAGS MAKELEVEL MAKEOVERRIDES
log=$out/log
mkdir -p "$log" "$top/obj/root"
# tests/run.sh reads obj/build.pid, and starts no run while this
# checkout builds: the tests boot obj/root/root.fs, which the build
# writes.
echo $$ > "$top/obj/build.pid"

step() {	# step NAME COMMAND...: run COMMAND, its output in OUT/log/NAME
    n=$1
    shift
    if ! "$@" > "$log/$n" 2>&1; then
        tail -20 "$log/$n" >&2
        echo "build: $n failed ($log/$n)" >&2
        exit 1
    fi
}

# mk [-j] DIR TARGET...: make each TARGET in DIR of O/root/usr/src, as
# the system's make would there.  "" makes the Makefile's first target.
# O is OUT or OUT/xlib.  When mkvar is set, it is passed to make too, as
# NAME=VALUE.  With -j, make runs up to JOBS commands at once.  mk fails
# if make fails for any TARGET, after making them all.
mk() {
    j=
    if [ "$1" = -j ]; then
        j=-j$JOBS
        shift
    fi
    d=$1
    shift
    s=0
    for t; do
        (cd "$o/root/usr/src/$d" && PATH="$o/bin:$PATH" &&
            MAKEFILES=$here/rules.mk && export PATH MAKEFILES &&
            make -r -k $j SHELL="$o/bin/sh" ${mkvar:+"$mkvar"} $t) || s=$?
    done
    return $s
}
mkvar=
o=$out

# The cross compiler's libraries are built in the background (step 1).
# If the build stops before they are done, they are stopped too:
# killtree stops process P and everything it started.
xpid=
killtree() {
    kill -s STOP "$1" 2>/dev/null
    for c in $(pgrep -P "$1"); do
        killtree "$c"
    done
    kill -s KILL "$1" 2>/dev/null
}
# serve NAME SCRIPT...: start server.py for the commands run after this,
# with its socket SOCKETS/NAME.  The socket has a short path of its own,
# because a socket's name has room for about 100 characters.  A server is
# a child of the shell whose commands it runs, so killtree finds those
# commands.  They run without the server until it is ready.
sockets=
spid=
serve() {
    [ "$SERVER" != no ] || return 0
    BUILD_SERVER=$sockets/$1
    export BUILD_SERVER
    shift
    LC_ALL=C python3 -I "$here/server.py" "$BUILD_SERVER" "$@" &
    spid=$!
}
unserve() {
    [ -n "$spid" ] || return 0
    killtree "$spid"
    wait "$spid" 2>/dev/null || :	# or the shell may report it as killed
    spid=
}
trap '[ -z "$xpid" ] || killtree "$xpid"; unserve; rm -f "$top/obj/build.pid"
    [ -z "$sockets" ] || rm -rf "$sockets"' EXIT
trap 'exit 130' INT TERM

# failed LOG...: if make reported a failure in a LOG, show it and fail
# the build.
failed() {
    f=$(cat "$@" | grep -E '^(g?make|make\[[0-9]+\]): \*\*\* ' |
        grep -v '(ignored)$' || true)
    if [ -n "$f" ]; then
        echo "$f" | head -20 >&2
        echo "build: what failed is in $*" >&2
        exit 1
    fi
}

# stop LOG: a command whose output is in LOG has failed.  Show what make
# reported failing there, or else the end of LOG, and fail the build.
stop() {
    failed "$1"
    tail -20 "$1" >&2
    echo "build: what failed is in $1" >&2
    exit 1
}

# 1.
step host sh -c "make -s -C '$top/usr/src/lib/ccom/i286' host &&
    make -s -f '$here/host.mk' &&
    make -s -C '$top/usr/src/lib/libc/i286' TOOLS=native &&
    if [ '$TOOLS' = cross ]; then
        make -s -C '$top/usr/src/lib/libc/i286' TOOLS=cross; fi"
xout=$out/xlib
if [ "$TOOLS" = cross ]; then
    step commands sh "$here/commands.sh" "$top" "$out" cross "$xout/dest"
else
    step commands sh "$here/commands.sh" "$top" "$out"
fi
sockets=$(mktemp -d "${TMPDIR:-/tmp}/build.XXXXXX")
serve out "$top/tools/cc" "$top/tools/ncc" "$here/strip.py"

# 2.  Sum what every program is built with, and the names of the system's
# headers.  If the sum has changed, rebuild everything.  The cross
# compiler's own tools count only for a cross build: a native build does
# not use them.
sum() {
    python3 -I - "$top" "$TOOLS" <<'END'
import hashlib, os, sys
top, tools = sys.argv[1:3]
h = hashlib.sha256()
names = [os.path.join(top, "obj/host/ccom", n)
         for n in sorted(os.listdir(os.path.join(top, "obj/host/ccom")))]
names += [os.path.join(top, n) for n in ("tools/cc", "tools/ncc",
          "tools/build/cc.py", "tools/build/ld.py", "tools/build/sh.py",
          "tools/build/script.py", "tools/build/rules.mk")]
# The manual is formatted with nroff and its macros, by nroff.py, which
# dates each page.
names += [os.path.join(top, n) for n in ("obj/host/nroff",
          "tools/build/nroff.py")]
names += [os.path.join(top, "obj/host/tmac", n)
          for n in sorted(os.listdir(os.path.join(top, "obj/host/tmac")))]
if tools == "cross":
    names += [os.path.join(top, n) for n in ("tools/cc286",
              "tools/cc286.h", "tools/commonize.py", "tools/build/as.py")]
for n in names:
    if os.path.isfile(n):
        h.update(n.encode() + b"\0" + open(n, "rb").read())
sys.path.insert(0, os.path.join(top, "tools/build"))
import headers
h.update(repr(sorted(headers.system(top).items())).encode())
print(h.hexdigest())
END
}
new=$(sum)
if [ "$new" != "$(cat "$out/made-with" 2>/dev/null)" ] ||
    { [ "$WHOLE" = yes ] && [ -s "$out/partial" ]; }; then
    rm -rf "$out/root" "$out/staged" "$out/libraries" "$out/sources" "$xout" \
        "$out/built-with" "$out/headers" "$out/header-sums" \
        "$out/partial" "$out/remade"
fi
step stage python3 -I "$here/stage.py" "$top" "$out"
echo "$new" > "$out/made-with"
for d in $(cat "$out/remade"); do
    mk "$d" clean || true
done > "$log/clean" 2>&1
: > "$out/remade"
awk -v d="$out/dest" '{ print $1; print d $1 }' "$top/usr/src/etc/dirs" \
    > "$out/dirs"

# libsum DIR...: a checksum of the libraries and objects in the DIRs of
# OUT/dest.  A library is summed by its members, since those are what a
# program is linked with.  An object may be installed under a library's
# name: libI77's libI66.a.  The time that mkvers puts in a Fortran
# library's Version is left out.  Otherwise every program would be
# rebuilt every time.
libsum() {
    python3 -I - "$top" "$out/dest" "$@" <<'END'
import hashlib, os, re, sys
sys.path.insert(0, os.path.join(sys.argv[1], "tools"))
import ar
MKVERS = re.compile(rb"(@\(#\)lib[FIU]77\.a\t)[A-Z][a-z]{2} [ 0-9][0-9] "
                    rb"[0-9]{2}:[0-9]{2}:[0-9]{2} [0-9]{4}")
h = hashlib.sha256()
for d in sys.argv[3:]:
    for dp, dn, fn in os.walk(os.path.join(sys.argv[2], d)):
        dn.sort()
        for n in sorted(fn):
            p = os.path.join(dp, n)
            if not n.endswith((".a", ".o")):
                continue
            data = open(p, "rb").read()
            if n.endswith(".a") and data[:8] == b"!<arch>\n":
                for name, data in ar.read(p):
                    if name != "__.SYMDEF":
                        h.update(name.encode() + b"\0" +
                                 MKVERS.sub(rb"\1", data))
            else:
                h.update(data)
print(h.hexdigest())
END
}

# inputs: a checksum of the inputs of steps 3 to 5, each file by its
# name, size and time.  The inputs are usr/src, usr/include, tools,
# obj/host, the C libraries of obj/nlib and obj/lib, the files tape.py
# copies, and TOOLS, ROOTDISK and STRIP.  The kernel's .c and .s files
# are left out, because no program is built from them.  The one
# exception is the table of system calls, which libc's stubs are made
# from.  The tools that make cards, packages and releases from a finished
# build are left out too (AFTER).
inputs() {
    python3 -I - "$top" "$TOOLS $ROOTDISK $STRIP" <<'END'
import hashlib, os, sys
top, env = sys.argv[1:3]
h = hashlib.sha256(env.encode() + b"\n")
def add(p):
    st = os.stat(p)
    h.update(b"%s %d %d\n" % (os.path.relpath(p, top).encode(), st.st_size,
                              st.st_mtime_ns))
def walk(d, keep=lambda p: True):
    for dp, dn, fn in os.walk(os.path.join(top, d)):
        dn[:] = sorted(n for n in dn if n != "__pycache__")
        for n in sorted(fn):
            p = os.path.join(dp, n)
            if keep(p) and os.path.isfile(p):
                add(p)
AFTER = ["card.py", "pkg-base.py", "pkg-diskettes.py", "pkg-publish.py",
         "pkg-repo.py", "pkg-upload.sh", "release.py", "release-check.py",
         "README.md"]
sys_ = os.path.join(top, "usr/src/sys") + os.sep
sysent = sys_ + "sys/init_sysent.c"
walk("usr/src", lambda p: not p.startswith(sys_) or p == sysent or
     not p.endswith((".c", ".s")))
for d in ("usr/include", "obj/host"):
    walk(d)
walk("tools", lambda p: os.path.basename(p) not in AFTER)
for lib in ("obj/nlib", "obj/lib"):
    for m in "sml":
        d = os.path.join(top, lib, m)
        if os.path.isdir(d):
            for n in sorted(os.listdir(d)):
                if os.path.isfile(os.path.join(d, n)):
                    add(os.path.join(d, n))
for line in open(os.path.join(top, "tools/build/tape.proto")):
    w = line.split()
    if len(w) >= 4 and w[0] == "f":
        add(os.path.join(top, w[3]))
print(h.hexdigest())
END
}

# Steps 3 to 5 run again only when their inputs differ from those of
# their last finished run (OUT/built-with).  Otherwise OUT/dest is put
# back as they left it, by removing what step 6 put there.  OUT/meta is
# put back the same way, from OUT/meta.5.
given=$(inputs)
if [ -d "$out/dest" ] && [ -s "$out/meta.5" ] &&
    [ "$given" = "$(cat "$out/built-with" 2>/dev/null)" ]; then
    remake=
    rm -f "$out/dest/unix" "$out/dest/boot" "$out/dest/memtest" \
        "$out/dest/mdec/wduboot" "$out/dest/mdec/sduboot" \
        "$out/dest/mdec/fluboot" "$out/dest/mdec/mbr"
    cp "$out/meta.5" "$out/meta"
    echo "build: ${out#$top/}/dest as it was: nothing it is made of has changed"
else
    remake=1
    rm -f "$out/built-with" "$out/meta.5"
fi

# 1, with the cross compiler: build its libraries, while steps 3 and 4
# run.
if [ "$TOOLS" = cross ] && [ -n "$remake" ]; then
    (
    mkdir -p "$xout/log"
    step xlib sh -c "sh '$here/commands.sh' '$top' '$xout' xlib '$xout/dest' &&
        python3 -I '$here/stage.py' '$top' '$xout'"
    spid=
    trap unserve EXIT
    serve xlib "$top/tools/cc" "$top/tools/ncc"
    rm -rf "$xout/dest"
    mkdir -p "$xout/dest/lib/m" "$xout/dest/lib/l" "$xout/dest/usr/lib/m" \
        "$xout/dest/usr/lib/l"
    : > "$xout/meta"
    sed "s,$out/dest,$xout/dest," "$out/dirs" > "$xout/dirs"
    # As in step 4, the C library's Makefile links a program with the
    # installed C library before it installs the new one.  Here that is
    # obj/lib's, a library in the format of the cross compiler's linker,
    # which tools/cc uses as it is.
    for m in s m l; do
        d=$xout/dest/lib/$m
        [ $m = s ] && d=$xout/dest/lib
        cp "$top/obj/lib/$m/crt0.o" "$d"
        cp "$top/obj/lib/$m/libc.lib" "$d/libc.a"
    done
    o=$xout
    for d in $(cat "$xout/remade"); do
        mk "$d" clean || true
    done > "$xout/log/clean" 2>&1
    : > "$xout/remade"
    # Skip the Fortran libraries.  No program is linked with them here,
    # and the cross compiler rejects their calls, which pass a char *
    # where the function declares another type.
    mkvar="SUBDIR=$(sed -n '/^SUBDIR=/,/[^\\]$/p' \
        "$top/usr/src/usr.lib/Makefile" | sed 's/^SUBDIR=//; s/\\$//' |
        tr -s ' \t\n' '\n\n\n' | grep -v -x -e '' -e 'lib[FIU]77' |
        tr '\n' ' ' | sed 's/ $//')"
    {
        mk -j lib/libc "" &&
            mk lib/libc install &&
            mk -j usr.lib/libplot "" &&
            mk -j usr.lib "" &&
            mk usr.lib install
    } > "$xout/log/lib" 2>&1 || stop "$xout/log/lib"
    failed "$xout/log/lib"
    ) &
    xpid=$!
    if [ "$JOBS" = 1 ]; then
        wait "$xpid" || exit 1
        xpid=
    fi
fi

if [ -n "$remake" ]; then
    # 3.
    rm -rf "$out/dest" "$out/syms"
    rm -f "$out/meta" "$out/devices"
    mkdir -p "$out/dest"
    : > "$out/meta"
    DISTRIBUTION=1 && export DISTRIBUTION
    step distribution mk etc "distribution DESTDIR=$out/dest"
    unset DISTRIBUTION
    step tape python3 -I "$here/tape.py" "$top" "$out"

    # 4.
    for m in s m l; do
        d=$out/dest/lib/$m
        [ $m = s ] && d=$out/dest/lib
        mkdir -p "$d"
        cp "$top/obj/nlib/$m/crt0.o" "$top/obj/nlib/$m/libc.a" "$d"
    done
    {
        mk -j lib/libc "" &&
            mk lib/libc install
    } > "$log/lib" 2>&1 || stop "$log/lib"
    # The compiler is linked with the C library and with nothing else
    # built here.  When the C library has changed, rebuild the compiler.
    libc=$(libsum lib)
    if [ -s "$out/libc" ] && [ "$libc" != "$(cat "$out/libc")" ]; then
        for d in lib/ccom lib/cpp lib/c2; do
            mk "$d" clean
        done >> "$log/clean" 2>&1 || true
    fi
    echo "$libc" > "$out/libc"
    {
        mk lib "ccom cpp c2" &&
            mk lib/ccom install &&
            mk lib/cpp install &&
            mk lib/c2 install &&
            mk -j usr.lib/libplot "" &&
            mk -j usr.lib "" &&
            mk usr.lib install
    } >> "$log/lib" 2>&1 || stop "$log/lib"
    # What upstream has but does not build (step 5): sendmail.MX, a
    # sendmail that finds where to send mail by MX records (tests/mx).
    EXTRA=usr.sbin/sendmail.MX
    libs=$(libsum lib usr/lib)
    if [ -s "$out/libraries" ] && [ "$libs" != "$(cat "$out/libraries")" ]; then
        for d in $(sed -n 's/^SRCDIR=//p' "$top/usr/src/Makefile") $EXTRA; do
            mk "$d" clean
        done > "$log/clean" 2>&1 || true
    fi
    echo "$libs" > "$out/libraries"

    # 5.  The programs are linked with step 1's libraries, which say
    # themselves if they failed.
    if [ -n "$xpid" ]; then
        wait "$xpid" || exit 1
        xpid=
    fi
    # usr/src's Makefile builds its directories in order, and two count
    # on it.  usr.bin's ranlib and xinstall link objects that bin's ar
    # and ls compile (VPATH).  bin's login compiles the files it shares
    # with libexec's getty itself, because getty is not built yet.  So
    # usr.bin and libexec are built after the others.
    srcdir=$(sed -n 's/^SRCDIR=//p' "$top/usr/src/Makefile")
    later="usr.bin libexec"
    first=
    for d in $srcdir; do
        case " $later " in
        *" $d "*) ;;
        *) first="$first $d" ;;
        esac
    done
    {
        (mk man scriptinstall) &&
            (mk usr.sbin/makewhatis install) &&
            mk -j . "$first" &&
            mk -j . "$later" &&
            mk . installsrc
    } > "$log/build" 2>&1 || stop "$log/build"
    for d in $EXTRA; do
        mk "$d" "" >> "$log/build" 2>&1 || stop "$log/build"
    done
    failed "$log/lib" "$log/build"
    python3 -I "$top/tools/stackuse.py" "$out/syms" > "$log/stack"
    if [ -s "$log/stack" ]; then
        echo "build: these programs' deepest calls may need more stack" \
            "than they have (tools/stackuse.py):" >&2
        sed 's/^/    /' "$log/stack" >&2
    fi
    cp "$out/meta" "$out/meta.5"
    echo "$given" > "$out/built-with"
fi

# 6.
for f in "$kernel" "$stand/boot" "$stand/memtest" "$stand/hdboot.bin" \
    "$stand/flboot.bin" "$stand/mbr.bin"; do
    if [ ! -f "$f" ]; then
        echo "build: no $f (make -C usr/src/sys/PC and sys/i286stand)" >&2
        exit 1
    fi
done
step kernel sh -c "PATH='$out/bin:$PATH' && cd '$out' &&
    install -c -o root -g kmem -m 744 '$kernel' /unix &&
    install -c -o root -g wheel -m 744 '$stand/boot' /boot &&
    install -c -o root -g wheel -m 744 '$stand/memtest' /memtest &&
    install -c -m 644 '$stand/hdboot.bin' /mdec/wduboot &&
    ln /mdec/wduboot /mdec/sduboot &&
    install -c -m 644 '$stand/flboot.bin' /mdec/fluboot &&
    install -c -m 644 '$stand/mbr.bin' /mdec/mbr"
if [ "$ROOTDISK" != wd0 ]; then
    sed "s,^/dev/wd0,/dev/$ROOTDISK," "$out/dest/etc/fstab" > "$out/fstab"
    cat "$out/fstab" > "$out/dest/etc/fstab"
    rm "$out/fstab"
fi
if [ "$1" = root ]; then
    # pkg, recorded as installed from its repository, so pkg upgrade
    # replaces it with the next
    python3 -I "$top/tools/pkg-self.py" record "$out/dest"
    python3 -I "$here/proto.py" "$top" "$out" > "$out/root.proto"
    python3 -I "$top/tools/ccproto.py" "$top" >> "$out/root.proto"
    step mkfs python3 -I "$top/tools/mkfs.py" -s "$ROOTSIZE" \
        "$out/root.proto" "$top/obj/root/root.fs"
    echo "build: obj/root/root.fs, the root of $TOOLS's build"
fi

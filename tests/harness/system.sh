# Build settings for the suites that boot the system as installed on a
# machine.  Sourced by tests/system, tests/network, tests/programs,
# tests/bench, tests/libc and tests/ccom, with top set to the top of the
# repository.  The system can be built two ways, both supported: by the
# cross compiler (Open Watcom), or by the system's own compiler,
# assembler and linker as built here (docs/toolchain.md).
#
#   TOOLS=native         build everything with the system's own tools:
#                        the kernel, the C library and the other
#                        libraries, every program on the disk, and the
#                        boot programs
#   TOOLS=cross          build everything with the cross compiler
#   TOOLS_KERNEL=        native or cross: build the kernel that way
#                        (usr/src/sys/PC, into obj/nPC or obj/PC),
#                        whatever TOOLS says
#   TOOLS_PROGRAMS=      the same for the programs (usr/src, which
#                        tools/build/build.sh builds with upstream's
#                        Makefiles in obj/nbuild or obj/build), and for
#                        the C library that tools/cc links the tests'
#                        own programs with (usr/src/lib/libc/i286,
#                        obj/nlib or obj/lib)
#   TOOLS_BOOT=          the same for /boot and the boot blocks
#                        (usr/src/sys/i286stand, obj/nstand or
#                        obj/stand)
#
# TOOLS is the Makefiles' own TOOLS variable, and each make run here is
# passed the setting for its part.  TOOLS_PROGRAMS and TOOLS_BOOT are
# exported, for the programs and the diskette boot sector that
# tests/harness/runtest.py builds.  Without TOOLS, the setting is
# DEFAULT, below: native, as in the Makefiles.  Whatever the setting,
# the libraries installed on the disk (for the system's own cc) and the
# compiler are built by the system's own tools, as make build builds
# them (lib, usr.lib).
#
# After this file is sourced, these variables say where the parts are:
#
#   kernel   the kernel that is /unix
#   bin      the programs, each with its symbols, under their installed
#            names
#   made     usr/src as the build's Makefiles left it, including what
#            they built there and did not install (ntp's ntest)
#   ccflag   the flag tools/cc needs to build a program the way the
#            programs in bin were built
#   stand    the boot programs, the boot sectors and /boot
#   case     the suffix of a suite's directory in obj/tests, so that one
#            case does not overwrite another: nothing for the cross
#            compiler, -n for the system's own tools, and -n followed by
#            k, p and b for their kernel, programs and boot programs when
#            they are not used for all three
#
# buildsys builds these parts, then the root file system from them,
# obj/root/root.fs, and fails if it cannot.  Run one case at a time:
# every case writes its root to that same file.
#
# BUILT, set by tests/run.sh -j, names the TOOLS setting the system is
# already built with.  When TOOLS_KERNEL, TOOLS_PROGRAMS and TOOLS_BOOT
# all equal BUILT, buildbase and buildsys do nothing.  Suites can then
# run side by side, and none rewrites obj/root/root.fs while another
# suite copies it.

DEFAULT=native

quiet() { grep -v '^cc \|^as \|^wlib \|^ar \|Warning!\|Note!\|^unix:' || true; }

# Run make quietly.  If it fails, end the suite.
mk() {
    if ! make -s "$@" > "$top/obj/tests/make.$$.log" 2>&1; then
        quiet < "$top/obj/tests/make.$$.log"
        rm -f "$top/obj/tests/make.$$.log"
        echo "$(basename "$0"): make $* failed" >&2
        exit 1
    fi
    quiet < "$top/obj/tests/make.$$.log"
    rm -f "$top/obj/tests/make.$$.log"
}

TOOLS=${TOOLS:-$DEFAULT}
TOOLS_KERNEL=${TOOLS_KERNEL:-$TOOLS}
TOOLS_PROGRAMS=${TOOLS_PROGRAMS:-$TOOLS}
TOOLS_BOOT=${TOOLS_BOOT:-$TOOLS}
export TOOLS_PROGRAMS TOOLS_BOOT
for v in "$TOOLS" "$TOOLS_KERNEL" "$TOOLS_PROGRAMS" "$TOOLS_BOOT"; do
    case $v in
    native|cross) ;;
    *) echo "$(basename "$0"): TOOLS and the others are native or cross" >&2
        exit 2 ;;
    esac
done
kernel=$top/obj/PC/unix
bin=$top/obj/build/syms
made=$top/obj/build/root/usr/src
ccflag=
stand=$top/obj/stand
if [ "$TOOLS_KERNEL" = native ]; then
    kernel=$top/obj/nPC/unix
fi
if [ "$TOOLS_PROGRAMS" = native ]; then
    bin=$top/obj/nbuild/syms
    made=$top/obj/nbuild/root/usr/src
    ccflag=-ccom
fi
if [ "$TOOLS_BOOT" = native ]; then
    stand=$top/obj/nstand
fi
case $TOOLS_KERNEL$TOOLS_PROGRAMS$TOOLS_BOOT in
crosscrosscross) case= ;;
nativenativenative) case=-n ;;
*)  case=-n
    if [ "$TOOLS_KERNEL" = native ]; then case=${case}k; fi
    if [ "$TOOLS_PROGRAMS" = native ]; then case=${case}p; fi
    if [ "$TOOLS_BOOT" = native ]; then case=${case}b; fi ;;
esac
mkdir -p "$top/obj/tests"

# Whether BUILT says the system is built already.
built() {
    [ -n "$BUILT" ] && [ "$TOOLS_KERNEL" = "$BUILT" ] &&
        [ "$TOOLS_PROGRAMS" = "$BUILT" ] && [ "$TOOLS_BOOT" = "$BUILT" ]
}

# Build the kernel, the boot programs and the C library.
buildbase() {
    ! built || return 0
    if [ "$TOOLS_KERNEL" = native ]; then
        mk -C "$top/usr/src/sys/PC" TOOLS=native
    else
        mk -C "$top/usr/src/sys/PC" TOOLS=cross
    fi
    if [ "$TOOLS_BOOT" = native ]; then
        mk -C "$top/usr/src/sys/i286stand" TOOLS=native
    else
        mk -C "$top/usr/src/sys/i286stand" TOOLS=cross
    fi
    if [ "$TOOLS_PROGRAMS" = native ]; then
        mk -C "$top/usr/src/lib/ccom/i286" host
        mk -C "$top/usr/src/lib/libc/i286" TOOLS=native
    else
        mk -C "$top/usr/src/lib/libc/i286" TOOLS=cross
    fi
}

# Build what buildbase builds, then the programs and the root file
# system from them, with upstream's Makefiles (usr/src/GNUmakefile).
buildsys() {
    ! built || return 0
    buildbase
    mk -C "$top/usr/src" TOOLS="$TOOLS_PROGRAMS" root KERNEL="$kernel" \
        STAND="$stand"
}

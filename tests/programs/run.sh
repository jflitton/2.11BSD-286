#!/bin/sh
# Test the programs that work on text and files, those for disks and
# file systems, and the games.  The system boots from a hard disk to
# multi-user mode.  A second disk gives disklabel and the other disk
# programs somewhere to write.  A blank diskette in the second drive is
# for mtools.  The test logs in as root on the first serial port and
# runs each check in tests/programs/checks.  The checks and the files
# they read are on a file system of their own.  A check is a few lines
# of shell and the exact output they must write, to the byte.  Then the
# test runs the programs that need a terminal: tty and mesg, more, man,
# script, lock, tset and clear, six games (battlestar, hack,
# backgammon, rogue, robots and hangman), window, ve, less, jove, tip,
# qterm and tk.  Last it stops the system with shutdown.  The file
# mtools left on the diskette is then read from the diskette image
# here, the way MS-DOS would read it.
# The kernel, /boot, the C library, the programs and the root file
# system are built as for a real machine, as in tests/system.
#
# TOOLS, TOOLS_KERNEL and TOOLS_PROGRAMS work as in tests/system
# (tests/harness/system.sh).  If ROOTFS is set, that root file system
# is booted instead of the one made here.  Give the kernel that is
# /unix in it as KERNEL.  Without KERNEL, the kernel the switches
# choose is used.
#
# Run from the top of the repository after `. tools/env.sh`.
set -e
if [ "$EMU" = qemu ]; then
    echo "tests/programs needs 86Box: the kernel is for a 286" >&2
    exit 2
fi
top=$(cd "$(dirname "$0")/../.." && pwd)
. "$top/tests/harness/system.sh"
out=$top/obj/tests/programs$case
mkdir -p "$out"
if [ -z "$ROOTFS" ]; then
    buildsys
    ROOTFS=$top/obj/root/root.fs
else
    buildbase
    kernel=${KERNEL:-$kernel}
fi

# The file system of checks.  Each check's shell lines go in /t, the
# output they must write in /x, and the files they read in /d.
# check.sh runs them all.  For each check it says whether the output
# was right, and prints what the check wrote if not.
cd "$out"
cp "$ROOTFS" root.fs
rm -rf checks
python3 -I "$top/tests/harness/checks.py" "$top/tests/programs/checks" checks
# The kernel as tools/strip.py strips it.  The system's strip must
# produce the same file from /unix, which keeps its symbols for ps and
# the like.
python3 -I "$top/tools/strip.py" "$kernel" checks/d/unix.stripped
# The sources of three manual pages.  The system's nroff must format
# them the same as the build's nroff did (tools/build/nroff.py).
cp "$top/usr/src/man/man1/ls.1" "$top/usr/src/bin/mkdir/mkdir.1" \
    "$top/usr/src/man/man1/csh.1" checks/d
# spell's stop list.  The system's spellin must make the same list from
# it as the build did.
cp "$top/usr/src/usr.bin/spell/stop" checks/d
# The time zone source tables.  The system's zic must make the same
# files from them as the build did.
(cd "$top/usr/src/share/zoneinfo" && cp asia australasia europe etcetera \
    northamerica pacificnew systemv "$out/checks/d")
# Files for gunzip, compressed here by Python's zlib.
python3 -I "$top/tests/programs/gzfiles.py" checks/d
# Packages for pkg, made by tools/pkg-build.py.
python3 -I "$top/tests/programs/pkgfiles.py" checks/d
{
    echo "d /t 755"; echo "d /x 755"; echo "d /d 755"
    echo "f /check.sh 644 checks/check.sh"
    echo "f /names 644 checks/names"
    for f in checks/t/* checks/x/* checks/d/*; do
        echo "f /${f#checks/} 644 $f"
    done
} > checks.proto
python3 -I "$top/tools/mkfs.py" -s 1500 checks.proto checks.fs >/dev/null

geometry=$(python3 -I "$top/tools/mkdisk.py" -p -g 977,5,17 \
    -b "$stand/hdboot.bin" -m "$stand/mbr.bin" programs.img a=root.fs b=swap:4000 d=checks.fs | tail -1)
# A second disk of 3.4 MB, the second drive on the AT disk controller,
# for disklabel to write a label on.  In multi-user mode the kernel
# will not let disklabel write the first disk's label, because that
# disk's partition a is the root.  The second disk's label has room for
# a file system in partition a, and an unused partition e.
spare=$(python3 -I "$top/tools/mkdisk.py" -p -g 100,4,17 spare.img a=fs:2000 \
    e=2000 | tail -1)
# A blank 1.44 MB diskette.  mformat makes it an MS-DOS diskette.
python3 -I -c 'open("dos.img", "wb").write(bytes(1474560))'

# Each step waits for text that only the system writes, as in
# tests/system.  A typed line is echoed, so text that a step waits for
# is split with quotes where it is typed.  The shell that script starts
# is ended with end of file (Ctrl-D): a shell at a terminal does not
# obey exit.
# window draws the space after a prompt as a cursor movement, so steps
# typed in window wait for window's own message instead.  window runs
# on a terminal of 132 columns by 50 lines.  It did not have the memory
# for that until it was built with the large model.  The q, the y and
# the newline can reach window together or separately.  window asks
# "Really quit [yn]?" on the screen only if the y has not arrived yet,
# so the next step waits for the shell's prompt after window exits.
# ve runs on the same terminal.  It is given a line to add at the end
# of a file, and it reports what it read and wrote.
# less's prompt shows how far into the file it is.  less finds a line
# and shows its help.  The help is another less, which the shell finds
# in /usr/local.  The Return after the q that ends the help answers the
# first less's "End of help".
# jove would take a Return as a new line of text.  So jove is given its
# text, then the write command and the file name, which a Return ends.
# The Return after the command that quits jove goes to the shell.
# tip opens the second serial port, which has nothing on it, and tip's
# escape (~.) ends the session.  qterm asks the terminal what type it
# is.  This terminal does not answer, so qterm takes the type from
# TERM.  tk pages output for a Tektronix 4014.  At the end it waits for
# a Return from the terminal.
CTRLD=$(printf '\004')
CTRLC=$(printf '\003')
CTRLP=$(printf '\020')
CTRLW=$(printf '\027')
CTRLX=$(printf '\030')
ESC=$(printf '\033')
# The steps: log in and run the checks, then the programs that need a
# terminal, then shut down.  With ONLY set, only the checks it names
# run (tests/harness/checks.py), and then the system stops.
set -- --type "login: " "root" \
    --type "# " 'mount /dev/wd0d /mnt; sh /mnt/check.sh; umount /mnt'
if [ -n "${ONLY:-}" ]; then
    set -- "$@" --type "checks: " 'echo "@ex""it 00"; shutdown -h now going down'
else
    set -- "$@" \
    --type "checks: " 'tty; mesg; mesg n; mesg; mesg y' \
    --type "is n" 'more /etc/services' \
    --type "--More--" ' ' \
    --type "--More--" 'q' \
    --type "# " 'ls -l /etc | more' \
    --type "--More--" 'q' \
    --type "# " 'man ls' \
    --type "--More--" 'q' \
    --type "# " 'script /tmp/ts' \
    --type "# " 'echo "in-sc""ript"' \
    --type "# " "${CTRLD}" \
    --type "Script done" 'echo ts-`grep -c "^in-script" /tmp/ts`' \
    --type "# " 'lock' \
    --type "Key: " 'kk' \
    --type "Again: " 'kk' \
    --type "time now is" 'wrong' \
    --type "Key: " 'kk' \
    --type "# " 'echo "ts""et-"`tset - -Q`; clear | od -c | sed 1q' \
    --type "# " '/usr/games/battlestar' \
    --type ">-: " 'quit' \
    --type "# " '/usr/games/hack' \
    --type "xprncd player" "${CTRLD}" \
    --type "# " '/usr/games/backgammon' \
    --type "rules of the game?" 'n' \
    --type "this program?" 'n' \
    --type "play both:" "${CTRLC}" \
    --type "# " '/usr/games/rogue -s' \
    --type "-more-" ' ' \
    --type "-more-" ' ' \
    --type "-more-" ' ' \
    --type "-more-" ' ' \
    --type "Rogueists" ' ' \
    --type "-more-" ' ' \
    --type "# " '/usr/games/robots' \
    --type "Directions:" "${CTRLC}" \
    --type "# " '/usr/games/hangman' \
    --type "Guess:" "${CTRLC}" \
    --type "# " 'stty rows 50 columns 132; window' \
    --type "Escape character is" 'echo "in-win""dow"; tty' \
    --type "in-window" "${CTRLP}" \
    --type "Command:" 'qy' \
    --type "# " 'cp /etc/services /tmp/sv; /usr/local/ve /tmp/sv' \
    --type "lines, " "Gototal ${ESC}:f" \
    --type "changed, line" ':w' \
    --type "lines, " ':q' \
    --type "# " 'echo "ve""-"`tail -1 /tmp/sv`' \
    --type "# " 'PATH=$PATH:/usr/local; less -m /etc/services' \
    --type "/etc/services (" '/^timed' \
    --type "525/udp" 'h' \
    --type "q when done" 'q' \
    --type "End of help" 'q' \
    --type "# " '/usr/new/jove /tmp/j' \
    --type "JOVE" "jove-text${CTRLX}${CTRLW}/tmp/j" \
    --type "characters." "${CTRLX}${CTRLC}" \
    --type "# " 'echo "jo""ve-"`cat /tmp/j`' \
    --type "# " 'tip com2' \
    --type "connected" '~.' \
    --type "EOT]" 'echo "ti""p-done"' \
    --type "# " '/usr/local/qterm; echo "qte""rm-$?"' \
    --type "# " 'echo "tk""-go"; tk /etc/motd > /tmp/tk.out; echo "tk-$? `wc -c < /tmp/tk.out`"' \
    --type "tk-go" '' \
    --type "# " 'echo "@ex""it 00"; shutdown -h now going down'
fi
TIMEOUT=${TIMEOUT:-2400} python3 -I "$top/tests/harness/runtest.py" \
    --hd programs.img,$geometry,xtide --hd2 spare.img,$spare --fdb dos.img \
    --until halting "$@" \
    --boot programs$case

serial=$out/serial.txt
if grep -q "^BAD " "$serial"; then
    tr -d '\r' < "$serial" | sed -n '/^BAD /,/^END /p' >&2
    echo "programs: those checks did not write what they must" >&2
    exit 1
fi
n=$(wc -l < checks/names | tr -d ' ')
if ! grep -q "^checks: $n ok, 0 bad" "$serial"; then
    echo "programs: not all $n checks ran" >&2
    exit 1
fi
if [ -n "${ONLY:-}" ]; then
    echo "programs: $n checks passed (ONLY=$ONLY)"
    exit 0
fi
for want in "^/dev/tty00" "^is y" "^is n" "--More--(.*%)" \
    "^     ls - list contents of directory" "^ts-1" \
    "Script started, file is /tmp/ts" "Script done, file is /tmp/ts" \
    "lock: /dev/tty00 on .* timeout in 15 minutes" "tset-vt100" \
    "^0000000  *033  *\[" "luxurious stateroom" "Your rating was" \
    "End f input" "cannot lock score file" \
    "Do you need instructions for this program?" "play both:" \
    "Rogueists" "Directions:" \
    "Word #:" "in-window" "/dev/ttyp[0-9]" "changed, line" "^ve-total" \
    "/etc/services ([0-9]*%)" "525/udp" "End of help" "^jove-jove-text" \
    "^.connected" "EOT]" "^tip-done" \
    'Terminal NOT recognized - defaults to "vt100"' "^qterm-0" \
    "^tk-0  *[1-9]" \
    "System going down IMMEDIATELY" "going down" \
    "System shutdown time has arrived" "halting"; do
    if ! grep -q -- "$want" "$serial"; then
        echo "programs: no \"$want\" in what the system wrote" >&2
        exit 1
    fi
done
python3 -I "$top/tools/fsck.py" programs.img
# Read the diskette using the layout in its boot sector.  The root
# directory must have WORDS.TXT, and the file's cluster chain in the
# first FAT must hold the words.
python3 -I - dos.img "$out/checks/d/words" <<'EOF2'
import struct, sys
d = open(sys.argv[1], "rb").read()
bps, spc, rsv, nfat, nroot, tot, media, spf = struct.unpack_from("<HBHBHHBH", d, 11)
root = (rsv + nfat * spf) * bps
data = root + nroot * 32
fat = d[rsv * bps:(rsv + spf) * bps]
for i in range(nroot):
    e = d[root + 32 * i:root + 32 * i + 32]
    if e[:11] == b"WORDS   TXT":
        c, size = struct.unpack_from("<HI", e, 26)
        got = b""
        while 2 <= c < 0xff8:
            got += d[data + (c - 2) * spc * bps:data + (c - 1) * spc * bps]
            v = struct.unpack_from("<H", fat, c * 3 // 2)[0]
            c = v >> 4 if c & 1 else v & 0xfff
        if got[:size] == open(sys.argv[2], "rb").read():
            sys.exit(0)
sys.exit("programs: the diskette has not WORDS.TXT as mtools wrote it")
EOF2
python3 -I "$top/tools/fsck.py" -p a spare.img
python3 -I "$top/tools/fsck.py" -p e spare.img
echo "programs: $n checks of the programs that work on text and files, of nroff and man, of tbl, eqn, refer, spell and the rest documents go through, of zic and /usr/adm's scripts, of disklabel, the file system checkers, dump, restor and the rest of the administrator's, and fstat, of the games, and of adb, lptest, crc, cxref, error, afio, ddd, welcome, mtools, kermit and rcs, of libmp, libvmf and libplot in each model, graph, plot and its filters, troff, tc, vgrind, mset and tn3270, and tty, mesg, more, man, script, lock, tset, clear, six games, window, ve, less, jove, tip, qterm, tk and shutdown at a terminal"

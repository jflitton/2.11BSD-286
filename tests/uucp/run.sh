#!/bin/sh
# Test UUCP.  The system boots with /etc/uucp/L.sys naming the system
# itself twice: as loop, called over TCP, and as ploop, called over a
# direct line that is a pty.  Running uucp.sh, root queues work for
# each and runs uucico to do the work.  Over TCP, inetd starts uucpd,
# which logs the call in as Uloop, a login whose shell is uucico, and
# the calling and answering uucico talk the t protocol.  Over the pty,
# the far end runs a uucico of its own, and the two talk g, the
# protocol for serial lines and modems.  Over TCP, uucp.sh sends a file
# and a program, and a letter by uux, which uuxqt hands to rmail and
# sendmail delivers.  Over the pty, uucp.sh sends a program and fetches
# a file.  Then clean.daily archives the logs, as /usr/adm/daily has it
# do.  The output of uuname, uusnap and uulog, what arrived, and what
# clean.daily left must match `expected`.
#
# TOOLS, TOOLS_KERNEL and TOOLS_PROGRAMS work as in tests/system
# (tests/harness/system.sh).
#
# Run from the top of the repository after `. tools/env.sh`.
set -e
if [ "$EMU" = qemu ]; then
    echo "tests/uucp needs 86Box: the kernel is for a 286" >&2
    exit 2
fi
top=$(cd "$(dirname "$0")/../.." && pwd)
here=$top/tests/uucp
. "$top/tests/harness/system.sh"
out=$top/obj/tests/uucp$case
mkdir -p "$out"
buildsys
proto=$top/obj/build/root.proto
dest=$top/obj/build/dest
if [ "$TOOLS_PROGRAMS" = native ]; then
    proto=$top/obj/nbuild/root.proto
    dest=$top/obj/nbuild/dest
fi
cd "$out"

# The files the test adds or changes in the root:
# - master.passwd: Uloop, the login that uucpd logs a system calling
#   over TCP in as, with no password;
# - L.sys, the systems to call, and L-devices, the line to call ploop
#   over;
# - USERFILE, which lets root send and fetch any file.  Upstream's
#   USERFILE keeps everyone to /usr/spool/uucppublic, and this one
#   still keeps the calling systems there;
# - inetd.conf, with upstream's commented-out line for uucpd turned on.
rm -rf etc && mkdir etc
cp "$dest/etc/master.passwd" etc/master.passwd
echo 'Uloop::67:1::0:0:UUCP login for loop:/usr/spool/uucppublic:/usr/sbin/uucico' \
    >> etc/master.passwd
python3 -I "$top/tools/mkpasswd.py" etc/master.passwd etc
cat > etc/L.sys <<'END'
loop Any TCP uucp localhost login: Uloop
ploop Any DIR 9600 ptyp7
END
echo 'DIR ptyp7 unused 9600 direct' > etc/L-devices
printf 'root, /\n, /usr/spool/uucppublic\n' > etc/USERFILE
sed 's/^#uucpd/uucpd/' "$dest/etc/inetd.conf" > etc/inetd.conf
sed -e "s,^\(f /etc/master.passwd [^ ]*\) .*,\1 $out/etc/master.passwd," \
    -e "s,^\(f /etc/passwd [^ ]*\) .*,\1 $out/etc/passwd," \
    -e "s,^\(f /etc/passwd.dir [^ ]*\) .*,\1 $out/etc/passwd.dir," \
    -e "s,^\(f /etc/passwd.pag [^ ]*\) .*,\1 $out/etc/passwd.pag," \
    -e "s,^\(f /etc/inetd.conf [^ ]*\) .*,\1 $out/etc/inetd.conf," \
    -e "s,^\(f /etc/uucp/L.sys [^ ]*\) .*,\1 $out/etc/L.sys," \
    -e "s,^\(f /etc/uucp/L-devices [^ ]*\) .*,\1 $out/etc/L-devices," \
    -e "s,^\(f /etc/uucp/USERFILE [^ ]*\) .*,\1 $out/etc/USERFILE," \
    "$proto" > root.proto
echo "f /root/uucp.sh 644 $here/uucp.sh" >> root.proto
python3 -I "$top/tools/mkfs.py" -s 24000 root.proto root.fs >/dev/null

geometry=$(python3 -I "$top/tools/mkdisk.py" -p -g 977,5,17 \
    -b "$stand/hdboot.bin" -m "$stand/mbr.bin" uucp.img \
    a=root.fs b=swap:4000 | tail -1)
TIMEOUT=${TIMEOUT:-900} python3 -I "$top/tests/harness/runtest.py" \
    --hd uucp.img,$geometry,xtide \
    --type "login: " root \
    --type "# " 'sh /root/uucp.sh; echo "@ex""it 00"' \
    --boot uucp$case

# The system's output from the first check to the last.
serial=$top/obj/tests/uucp$case/serial.txt
tr -d '\r' < "$serial" | sed -n '/^== names$/,/^== end$/p' |
    sed -e '/^$/d' > got
if ! diff "$here/expected" got; then
    echo "uucp: the system's output differs from $here/expected" >&2
    exit 1
fi
echo "uucp: files, programs and a letter sent and fetched by TCP and by g"

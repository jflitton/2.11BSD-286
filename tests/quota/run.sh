#!/bin/sh
# Test disk quotas.  The kernel as shipped has no quota support
# (sys/conf/PC), so the test builds a kernel from the same sources and
# options plus QUOTA, and boots that kernel.  /home is a file system of
# its own, which /etc/fstab marks rq, so at boot /etc/rc has quotacheck
# make /home's quota file and quotaon turn on its quotas.  A user,
# quser, has its home directory in /home.
#
# As root, quota.sh gives quser limits with edquota (ed.sh is the
# editor).  Then user.sh, run as quser, uses up quser's space: past the
# soft limits, where the kernel warns, up to the hard limits, where the
# kernel refuses more.  quser then logs in three times.  At each login,
# login has the kernel print a warning.  At the third login the kernel
# says that the soft limits have become hard, and user.sh finds them
# enforced.  Removing files gives their space back.  Root turns the
# quotas off, gives quser a file, has quotacheck count the file, turns
# the quotas on again and restarts the system.  After the restart, the
# limits and the counts are unchanged.  What quota, repquota and the
# kernel print must match `expected`.
#
# TOOLS, TOOLS_KERNEL and TOOLS_PROGRAMS work as in tests/system
# (tests/harness/system.sh).
#
# Run from the top of the repository after `. tools/env.sh`.
set -e
if [ "$EMU" = qemu ]; then
    echo "tests/quota needs 86Box: the kernel is for a 286" >&2
    exit 2
fi
top=$(cd "$(dirname "$0")/../.." && pwd)
here=$top/tests/quota
. "$top/tests/harness/system.sh"
out=$top/obj/tests/quota$case
mkdir -p "$out"
buildsys
proto=$top/obj/build/root.proto
dest=$top/obj/build/dest
if [ "$TOOLS_PROGRAMS" = native ]; then
    proto=$top/obj/nbuild/root.proto
    dest=$top/obj/nbuild/dest
fi
cd "$out"

# The kernel with quotas, in kernel/.
opts="$(sed -n 's/^OPTS=//p' "$top/usr/src/sys/PC/Makefile") -DQUOTA"
mk -C "$top/usr/src/sys/PC" TOOLS=$TOOLS_KERNEL O="$out/kernel" OPTS="$opts"

# Add quser, with no password, and build the password files again.
rm -rf etc && mkdir etc
cp "$dest/etc/master.passwd" etc/master.passwd
echo 'quser::100:31::0:0:Quota User:/home/quser:/bin/sh' >> etc/master.passwd
python3 -I "$top/tools/mkpasswd.py" etc/master.passwd etc
sed 's,^\(/dev/wd0b.*\)$,\1\
/dev/wd0d	/home	ufs	rq		1	2,' "$top/usr/src/etc/fstab" > etc/fstab
sed -e "s,^f /unix \([^ ]*\) .*,f /unix \1 $out/kernel/unix," \
    -e "s,^f /etc/fstab .*,f /etc/fstab 644 $out/etc/fstab," \
    -e "s,^f /etc/master.passwd .*,f /etc/master.passwd 600 $out/etc/master.passwd," \
    -e "s,^f /etc/passwd .*,f /etc/passwd 644 $out/etc/passwd," \
    -e "s,^f /etc/passwd.dir .*,f /etc/passwd.dir 644 $out/etc/passwd.dir," \
    -e "s,^f /etc/passwd.pag .*,f /etc/passwd.pag 644 $out/etc/passwd.pag," \
    "$proto" > root.proto
echo "f /root/quota.sh 644 $here/quota.sh" >> root.proto
echo "f /root/user.sh 644 $here/user.sh" >> root.proto
echo "f /root/ed.sh 755 $here/ed.sh" >> root.proto
python3 -I "$top/tools/mkfs.py" -s 24000 root.proto root.fs >/dev/null

# /home holds quser's directory with a .hushlogin in it, so login
# prints nothing but the quota warnings it has the kernel print.
: > hushlogin
printf 'd /quser 755:100.31\nf /quser/.hushlogin 644:100.31 %s\n' \
    "$out/hushlogin" > home.proto
python3 -I "$top/tools/mkfs.py" -s 2000 home.proto home.fs >/dev/null

# A Bourne shell at a terminal treats exit as meant for a script and
# keeps running.  It ends at the end of its input, ^D.
CTRLD=$(printf '\004')
geometry=$(python3 -I "$top/tools/mkdisk.py" -p -g 977,5,17 \
    -b "$stand/hdboot.bin" -m "$stand/mbr.bin" quota.img \
    a=root.fs b=swap:4000 d=home.fs | tail -1)
TIMEOUT=${TIMEOUT:-900} python3 -I "$top/tests/harness/runtest.py" \
    --hd quota.img,$geometry,xtide --resets 1 \
    --type "login: " root \
    --type "# " 'sh /root/quota.sh' \
    --type "# " "$CTRLD" \
    --type "login: " quser \
    --type "$ " 'quota' \
    --type "$ " "$CTRLD" \
    --type "login: " quser \
    --type "$ " 'quota' \
    --type "$ " "$CTRLD" \
    --type "login: " quser \
    --type "$ " 'sh /root/user.sh over' \
    --type "$ " "$CTRLD" \
    --type "login: " root \
    --type "# " 'sh /root/quota.sh check; reboot' \
    --type "login: " root \
    --type "# " 'sh /root/quota.sh after; echo "@ex""it 00"' \
    --boot quota$case

# The system's output from the first check up to the reboot, and after
# the reboot, with root's last-login times and dd's timings removed.
serial=$top/obj/tests/quota$case/serial.txt
tr -d '\r' < "$serial" |
    sed -n -e '/^== quota$/,/^== rebooting$/p' -e '/^== after$/,/^== end$/p' |
    sed -e '/^Last login:/d' -e 's/ in [0-9.]* secs .*//' -e '/^$/d' > got
if ! diff "$here/expected" got; then
    echo "quota: the system's output differs from $here/expected" >&2
    exit 1
fi
echo "quota: limits set, warned of, enforced, counted again and kept"

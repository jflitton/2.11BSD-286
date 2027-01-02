#!/bin/sh
# Test sendmail.MX, the sendmail that upstream has but does not build.
# sendmail.MX finds where to send a letter from the domain's MX
# records.  The host build builds sendmail.MX but does not install it
# (tools/build/build.sh).  This script installs it in a root file
# system as its Makefile would, as /usr/sbin/sendmail, setuid root and
# setgid kmem, with its messages and its help, and boots that root.
# Running mx.sh, root has sendmail:
# - deliver letters locally: plainly, through an alias rebuilt by
#   newaliases, and with the configuration frozen;
# - with named serving a domain whose relay has three MX records, send
#   a letter by SMTP to the one MX host that answers, which is this
#   machine's own sendmail daemon, and which delivers the letter
#   locally;
# - return a letter whose relay is not a host.
# The system's output must match `expected`.  Before that, on the host,
# Version.c must compile, as it is and as the Makefile makes it.
#
# TOOLS, TOOLS_KERNEL and TOOLS_PROGRAMS are as in tests/system
# (tests/harness/system.sh).
#
# Run from the top of the repository after `. tools/env.sh`.
set -e
if [ "$EMU" = qemu ]; then
    echo "tests/mx needs 86Box: the kernel is for a 286" >&2
    exit 2
fi
top=$(cd "$(dirname "$0")/../.." && pwd)
here=$top/tests/mx
. "$top/tests/harness/system.sh"
out=$top/obj/tests/mx$case
mkdir -p "$out"
buildsys
proto=$top/obj/build/root.proto
if [ "$TOOLS_PROGRAMS" = native ]; then
    proto=$top/obj/nbuild/root.proto
fi
mx=$made/usr.sbin/sendmail.MX
cd "$out"

# git does not keep the files' times, so version.c can be newer than
# Version.c in a clone.  The Makefile must then leave Version.c as it is,
# or the next build finds it changed and cleans the directory.  Without a
# Version.c, the Makefile makes it from version.c.  Either must compile.
# make does not fail when it does not: mkstrcc's last command is an rm.
version_o() {
    rm -f remade/src/Version.o
    (cd remade/src && PATH="$bin:$PATH" MAKEFILES=$top/tools/build/rules.mk &&
        export PATH MAKEFILES && make -r SHELL="$bin/sh" Version.o) \
        > remade.log 2>&1 || true
    [ -s remade/src/Version.o ] && return
    cat remade.log
    echo "mx: $1 does not compile" >&2
    return 1
}
bin=$(dirname "$proto")/bin
rm -rf remade
cp -Rp "$mx" remade
touch -t 203001010000 remade/src/version.c
version_o "Version.c, with a newer version.c,"
cmp remade/src/Version.c "$top/usr/src/usr.sbin/sendmail.MX/src/Version.c"
rm remade/src/Version.c
version_o "Version.c, made from version.c,"
grep -q "^generating Version.c" remade.log

python3 -I "$top/tools/strip.py" "$mx/src/sendmail" sendmail
sed -e "s,^f /usr/sbin/sendmail .*,f /usr/sbin/sendmail 6755:0.2 $out/sendmail," \
    -e "s,^\(f /usr/share/misc/sendmail.sr [^ ]*\) .*,\1 $mx/src/sendmail.sr," \
    -e "s,^\(f /usr/share/misc/sendmail.hf [^ ]*\) .*,\1 $mx/lib/sendmail.hf," \
    "$proto" > root.proto
echo "f /root/mx.sh 644 $here/mx.sh" >> root.proto
python3 -I "$top/tools/mkfs.py" -s 28000 root.proto root.fs >/dev/null

geometry=$(python3 -I "$top/tools/mkdisk.py" -p -g 977,5,17 \
    -b "$stand/hdboot.bin" -m "$stand/mbr.bin" mx.img \
    a=root.fs b=swap:4000 | tail -1)
TIMEOUT=${TIMEOUT:-600} python3 -I "$top/tests/harness/runtest.py" \
    --hd mx.img,$geometry,xtide \
    --type "login: " root \
    --type "# " 'sh /root/mx.sh; echo "@ex""it 00"' \
    --boot mx$case

# What the system wrote from the first part to the last.
serial=$top/obj/tests/mx$case/serial.txt
tr -d '\r' < "$serial" | sed -n '/^== local$/,/^== end$/p' |
    sed -e '/^$/d' > got
if ! diff "$here/expected" got; then
    echo "mx: the system's output differs from $here/expected" >&2
    exit 1
fi
echo "mx: letters delivered locally and through an MX record, and one returned"

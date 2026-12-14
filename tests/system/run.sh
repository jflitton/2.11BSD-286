#!/bin/sh
# Test the system.  It boots from a hard disk whose root file system
# was not unmounted cleanly.  /etc/rc has fsck check it, and the
# system restarts and comes up to multi-user mode.  Then the test does
# the following.  It logs in on the first serial port as root and uses
# the shell, the C shell, the editor, tcsh and some programs.  In the
# C shell, a file read a second time must be read without reading a
# block from the disk (the "0+" in time's line): the kernel's buffers
# keep file data when there are more than 64 of them.  It logs in on
# two of the console's screens with the keyboard and uses the editor
# there.  It turns the display off and on with sysctl, and finds that
# sysctl cannot change the clock's rate (kern.linehz), which the timer
# chip sets.  It makes the password database the way tools/mkpasswd.py
# made the one on the disk, and the two must be the same.  It adds a
# user with adduser, and makes, checks and mounts a file system.  It
# looks at the processes, the kernel's tables, the system's counters
# and the disk's with ps, pstat, vmstat and iostat.  It finds in the
# log what the kernel printed as it started, a line from logger, and
# the kernel's complaint when a small file system fills up.  It uses
# find, and reads the accounting, which it turns on, with lastcomm and
# sa.  It calculates with expr, awk, bc and dc, searches with egrep, and
# makes a file with make.  It has yacc and lex process awk's grammar and scanner, which
# must give what the yacc and lex the system was built with gave.
# It pings the loopback interface and logs in over it with telnet as
# the new user, in the C shell.  That user looks at its processes, the
# users and the connections with ps, w and netstat, gives cron a table
# and at a job, changes the full name with chfn and the password with
# passwd, and logs in again with the new password.  The test sets up
# the Ethernet interface with /etc/rc.conf and /etc/netstart, pings the
# network's gateway, shows the gateway's address with arp and flushes
# the routes with route.  It logs in from the host with telnet, sends
# a file each way, uses vi in a big window and uses Home, End and
# Delete in tcsh's line editor.  It runs the user's job
# with atrun, waits for cron to run the user's table, and halts the
# system.  The kernel, /boot, the C library, the programs and the root
# file system are all built as for a real machine (usr/src/sys/PC,
# usr/src/sys/i286stand, and usr/src's Makefiles, tools/build).
#
# The Ethernet card is 86Box's NETCARD, ne2k8 by default: an 8-bit
# NE2000, like the PicoMEM's.  ne2k is a 16-bit NE2000, and
# novell_ne1k an NE1000, with half the memory (tests/harness/runtest.py
# describes them, and docs/network.md says how the driver tells which
# it has).  3c503 is a 3C503 and 3c509b a 3C509B.  With TOOLS=cross
# the system is built by the cross compiler.  With TOOLS=native it is
# built by its own compiler, assembler and linker.  TOOLS_KERNEL,
# TOOLS_PROGRAMS and TOOLS_BOOT choose for the kernel, the programs or
# the boot programs alone.  With none of these set it is the default
# build (tests/harness/system.sh).  Each case has a directory of its
# own, obj/tests/system-n and so on.
#
# Run from the top of the repository after `. tools/env.sh`.
set -e
if [ "$EMU" = qemu ]; then
    echo "tests/system needs 86Box: the kernel is for a 286" >&2
    exit 2
fi
top=$(cd "$(dirname "$0")/../.." && pwd)
. "$top/tests/harness/system.sh"
out=$top/obj/tests/system$case
mkdir -p "$out"
buildsys

# Leave the root file system as a power cut would: its superblock not
# marked clean (MNT_CLEAN in fs_flags, usr/src/sys/h/fs.h).
cd "$out"
cp "$top/obj/root/root.fs" root.fs
python3 -I - root.fs <<'EOF'
import struct, sys
at = 1024 + struct.calcsize("<Hlh50lh100H4bllHhh12sHH")
with open(sys.argv[1], "r+b") as f:
    f.seek(at)
    flags, = struct.unpack("<H", f.read(2))
    assert flags & 0x2000, "root.fs is not marked clean"
    f.seek(at)
    f.write(struct.pack("<H", flags & ~0x2000))
EOF

# A file system holding awk's grammar and scanner, and the C made from
# them by the yacc and lex that build the system's programs (obj/host).
# The system's own yacc and lex must make the same C.
rm -rf gram && mkdir gram
cp "$top/usr/src/bin/awk/awk.g.y" "$top/usr/src/bin/awk/awk.lx.l" gram
(cd gram && "$top/obj/host/yacc" -d awk.g.y >/dev/null &&
    mv y.tab.c awk.g.c && mv y.tab.h awk.g.h &&
    "$top/obj/host/lex" awk.lx.l && mv lex.yy.c awk.lx.c)
for f in gram/*; do echo "f /${f#gram/} 644 $f"; done > gram.proto
python3 -I "$top/tools/mkfs.py" -s 400 gram.proto gram.fs >/dev/null

# An IDE disk divided by a partition table, like tests/kernel's first
# disk.  The root is in partition a, a swap area in b, and room for a
# file system in d.  Partition e has room for a file system too small
# to hold the kernel.  The yacc and lex file system is in f.
geometry=$(python3 -I "$top/tools/mkdisk.py" -p -g 977,5,17 \
    -b "$stand/hdboot.bin" -m "$stand/mbr.bin" system.img a=root.fs b=swap:4000 d=fs:4000 e=fs:200 f=gram.fs | tail -1)

# Each text to type waits for something only the system writes.  A
# typed line is echoed, so text that a step waits for is split with
# quotes where it is typed.  A text may hold several lines, which the
# terminal keeps until the program reads them.  It may hold an escape
# for vi, or other control characters for tcsh's line editor.  --type
# types on the serial port.  --key types on the keyboard, once the
# screen shows what it waits for (see tests/harness/runtest.py).
CR=$(printf '\r')
ESC=$(printf '\033')
TAB=$(printf '\t')
CTRLA=$(printf '\001')
CTRLP=$(printf '\020')
CTRLR=$(printf '\022')
CTRLU=$(printf '\025')
CTRLD=$(printf '\004')
DEL=$(printf '\177')
# Keys as an xterm sends them in the keypad mode vi sets.
KHOME=${ESC}OH
KEND=${ESC}OF
KDELETE=${ESC}[3~
# Home and End as an xterm sends them in its normal mode, which tcsh
# leaves it in, and as the console's screens send them.  Page Up.
XHOME=${ESC}[H
XEND=${ESC}[F
VHOME=${ESC}[1~
VEND=${ESC}[4~
KPGUP=${ESC}[5~
# /etc/services with its last newline kept.  The host sends it three
# times.
services=$(cat "$top/usr/src/etc/services"; echo x)
services=${services%x}
# The card's interface, and what the kernel says when it finds it.
case ${NETCARD:-ne2k8} in
3c509b)	iface=ep0 found="ep0 at 0x300 irq 10: " ;;
3c503)	iface=ec0 found="ec0 at 0x300 irq 5: " ;;
*)	iface=ne0 found="ne0 at 0x300 irq 3: " ;;
esac
# With 1 MB (MEM=1024, tests/harness/runtest.py) the kernel has 64
# buffers, which keep no file data, so the second read reads the disk.
reread="% 0+"
if [ "${MEM:-4096}" -le 1024 ]; then
    reread=sw
fi
TIMEOUT=${TIMEOUT:-600} python3 -I "$top/tests/harness/runtest.py" \
    --hd system.img,$geometry,xtide --until halting --resets 1 \
    --net ${NETCARD:-ne2k8} \
    --term xterm-ghostty:200x80 \
    --key "*Marking file system clean" '{Alt-F1}' \
    --type "login: " "root" \
    --type "# " 'accton /usr/adm/acct; echo "she""ll-ok" $HOME' \
    --type "shell-ok /root" 'cd /tmp; mkdir dir; cd dir; pwd' \
    --type "/tmp/dir" 'cp /etc/motd m; cmp /etc/motd m && echo "sa""me"' \
    --type "same" 'for i in a b c; do echo "x$i"; done' \
    --type "xc" 'sh -c "exit 3"; echo "status $?"' \
    --type "status 3" "echo ta${TAB}x${DEL}${DEL}b\"\"-ok" \
    --type "tab-ok" "echo ret${CTRLR}yped\"\"-ok" \
    --type "retyped-ok" 'echo /dev/*' \
    --type "/dev/wd1h" 'ls -l /etc | grep pass""wd' \
    --type "master.passwd" 'csh -f' \
    --type "# " 'set prompt = "c""sh% "; echo "in-c""sh"' \
    --type "in-csh" 'set l = (a b c); @ n = 40 + 2; echo "n=$#l $l[2] v$n"' \
    --type "n=3 b v42" 'foreach f (/etc/mo* /etc/gr*)' \
    --type "? " 'echo "f:$f"' \
    --type "? " 'end' \
    --type "f:/etc/group" 'echo "hi""st" one' \
    --type "hist one" '!! two' \
    --type "hist one two" 'alias say echo "sa""id"; echo "ali""ased"' \
    --type "aliased" 'say xy' \
    --type "said xy" 'if (-d /tmp && ! -e /nonesuch) echo "is""dir"' \
    --type "isdir" 'sh -c "exit 4"; echo "st=$status"' \
    --type "st=4" 'echo $nosuch' \
    --type "Undefined variable" 'cd /tmp; pushd /etc; dirs' \
    --type "/etc /tmp" 'sleep 30 &' \
    --type "[1] " 'kill %1' \
    --type "Terminated" 'time sleep 1' \
    --type "sw" 'cat /usr/share/misc/termcap > /dev/null; time cat /usr/share/misc/termcap > /dev/null' \
    --type "$reread" 'exit' \
    --type "# " 'ex /tmp/e' \
    --type "[New file]" "a${CR}alpha beta${CR}gamma${CR}.${CR}1s/beta/delta/p" \
    --type "alpha delta" 's/a\(/x/' \
    --type "in regular expression" 'w' \
    --type "2 lines, 18 char" 'q' \
    --type "# " 'ex -r' \
    --type "No files saved." 'vi /tmp/e' \
    --type 'e" 2 lines, 18 char' "Goepsilon${ESC}1Gdd:wq" \
    --type 'e" 2 lines, 14 char' 'echo `cat /tmp/e`' \
    --type "gamma epsilon" 'tcsh -f' \
    --type "# " 'set prompt = "t""csh% "; echo "host-"$HOSTTYPE' \
    --type "host-i286" "cho t\"\"csh-ed\"\"it${CTRLA}e" \
    --type "tcsh-edit" "cat /etc/mot${TAB}" \
    --type "for the 286" "${CTRLP}" \
    --type "for the 286" 'ls-F /usr/ucb' \
    --type "view*" 'sleep 30 &' \
    --type "[1] " 'jobs' \
    --type "Running" 'kill %1' \
    --type "Terminated" 'exit' \
    --key "login: " 'root' \
    --key "# " 'echo abcX{Backspace}d' \
    --key "# " 'echo "te""rm-$TERM"' \
    --key "# " 'vi /tmp/k' \
    --key '*"/tmp/k" [New file]' "ione${CR}two${CR}three${ESC}1GOzero${ESC}" \
    --key "*zero" '1G{Down}{Down}dd:wq' \
    --key "# " '{Alt-F2}' \
    --key "login: " 'root' \
    --key "# " 'who am i' \
    --key "# " "echo wr${CTRLU}echo ri\"\"ght" \
    --key "# " "echo 'AZ!@#\$%^&*()_+{}|:<>?~'" \
    --key "# " '{Alt-F1}' \
    --type "# " 'sysctl -w machdep.screen_off=2' \
    --display "screen_off: 600 -> 2" 'off {Shift}' \
    --display "" 'on' \
    --type "# " 'sysctl -w machdep.screen_off=0; sysctl -w kern.linehz=50; sysctl kern.linehz' \
    --type "# " 'cp /etc/master.passwd /tmp/mp; mkpasswd -p /tmp/mp; cmp /tmp/mp.dir /etc/passwd.dir && cmp /tmp/mp.pag /etc/passwd.pag && cmp /tmp/mp.orig /etc/passwd && echo "db-s""ame"' \
    --type "# " '/usr/local/adduser' \
    --type "Login name: " 'guest' \
    --type "Full name: " 'Guest User' \
    --type "Group [staff]: " 'guest' \
    --type "Other groups: " 'wheel,staff' \
    --type "Shell [/bin/tcsh]: " '' \
    --type "Home directory [/home/guest]: " '' \
    --type "Uid [100]: " '' \
    --type "Add this user [y]: " '' \
    --type "New password:" 'Gu3st-pw' \
    --type "Retype new password:" 'Gu3st-pw' \
    --type "# " 'sleep 3; grep guest /etc/group; ls -lga /home/guest; newfs wd0d' \
    --type "# " 'fsck /dev/rwd0d' \
    --type "# " 'mount /dev/wd0d /mnt; cp /etc/termcap /etc/motd /mnt; mkdir /mnt/d; df /mnt' \
    --type "# " 'umount /mnt; fsck -p /dev/rwd0d; fsck -f /dev/rwd0d' \
    --type "# " 'ps axl | grep "[i]netd"; vmstat -s | grep "system c""alls"; iostat; pstat -T' \
    --type "# " 'echo dmesg-`dmesg | grep -c "mem  *="`; logger -t test "lo""gged"; sleep 2; grep "t: log""ged" /usr/adm/messages /usr/adm/debuglog' \
    --type "# " 'newfs wd0e >/dev/null; mount /dev/wd0e /mnt; cp /unix /mnt; umount /mnt; logger -t test woken; sleep 2; grep "unix: [a-z/]" /usr/adm/messages' \
    --type "# " 'find /usr/spool -type d -print; find /tmp -name mp.orig -exec echo "fou""nd" {} \; ; echo acct-`lastcomm cmp | grep -c tty00`; sa -m' \
    --type "# " 'echo ex-`expr 3 + 4 \* 5`-`expr abcdef : "ab\(.*\)f"`-`expr substr abcdef 2 3`; echo eg-`egrep -c "^(root|daemon):" /etc/passwd`; echo "2^64; scale=10; 4*a(1)" | bc -l; echo "16 o 255 p" | dc' \
    --type "# " 'awk "BEGIN { printf \"%d %5.2f %s|\", 7/2, 22/7, substr(\"awkward\", 1, 3); print sqrt(2), int(exp(1)*100), length(\"four\") }" </dev/null' \
    --type "# " 'awk "\$3 == \"swap\" { print \"awk-\" NR \"-\" NF \"-\" \$1 } { n += length(\$2) } END { print \"len-\" n }" /etc/fstab' \
    --type "# " 'echo a b a c a b | awk "{ for (i = 1; i <= NF; i++) c[\$i]++ } END { print \"cnt-\" c[\"a\"] c[\"b\"] c[\"c\"]; n = split(\"x:y:z\", f, \":\"); print \"spl-\" n f[3] }"' \
    --type "# " "cd /tmp; echo 'b: a' >Makefile; echo '${TAB}cp a b; echo made-\$@-from-\$?' >>Makefile; echo 1 >a; make; make; cd /" \
    --type "# " 'mount /dev/wd0f /mnt; cd /mnt; yacc -d awk.g.y; cmp y.tab.c awk.g.c && cmp y.tab.h awk.g.h && echo "yacc""-same"; lex awk.lx.l; cmp lex.yy.c awk.lx.c && echo "lex""-same"; cd /; umount /mnt' \
    --type "# " 'ifconfig lo0' \
    --type "netmask" 'ping -c 2 127.0.0.1' \
    --type "packet loss" 'telnet 127.0.0.1' \
    --type "login: " 'guest' \
    --type "Password:" 'not-the-pw' \
    --type "login: " 'guest' \
    --type "Password:" 'Gu3st-pw' \
    --type "% " 'echo "tel""net-in"; who; echo "as-gu""est"; ls -l /etc/passwd; cat /etc/master.passwd' \
    --type "% " 'sleep 20 & ps axu | grep "[s]leep 20"; w -s | grep "^gu""est"; echo "est-`netstat -n | grep -c ESTAB`"; kill %1' \
    --type "% " 'crontab -l; echo "* * * * * date >/tmp/gcron" >ct; crontab ct; crontab -l | grep gcron; echo "echo ran >/tmp/gat" | at 2359; atq' \
    --type "% " "setenv EDITOR ed; chfn${CR}!sleep 2${CR}/^Full Name/s/Guest User/Gus Guest/${CR}w${CR}q" \
    --type "% " 'sleep 3; grep guest /etc/passwd; passwd' \
    --type "Old password:" 'Gu3st-pw' \
    --type "New password:" 'N3w-gu3st' \
    --type "Retype new password:" 'N3w-gu3st' \
    --type "% " 'sleep 3' \
    --type "% " "${CTRLD}" \
    --type "foreign host" 'telnet 127.0.0.1' \
    --type "login: " 'guest' \
    --type "Password:" 'N3w-gu3st' \
    --type "% " 'echo "new""-pw-ok"' \
    --type "new-pw-ok" "${CTRLD}" \
    --type "foreign host" ". /etc/rc.conf; interface=$iface address=10.0.2.15 gateway=10.0.2.2; . /etc/netstart; ifconfig $iface" \
    --type "broadcast 10.0.2.255" 'ping -c 3 10.0.2.2; route add default 10.0.2.2 1' \
    --type "File exists" 'arp -a; route -f; echo "fl""ushed"' \
    --telnet "login: " 'root' \
    --telnet "# " 'echo "over""-ne0" $TERM; who' \
    --telnet "(10.0.2.2)" "cat >/tmp/in; echo \"in\"\"-done\"
$services$services$services${CTRLD}" \
    --telnet "in-done" 'cat /etc/services /etc/services /etc/services >/tmp/s3; cmp /tmp/s3 /tmp/in && echo "sa""me-in"; dd if=/etc/termcap bs=512 count=40 2>/dev/null; echo "dd""-done"' \
    --telnet "dd-done" "echo \"era\"\"x${DEL}se-ok\"; vi /tmp/bs" \
    --telnet "[New file]" "ione${CR}twoX${DEL}${CR}three${ESC}${KHOME}dd${KEND}${KDELETE}:wq" \
    --telnet "# " 'cat /tmp/bs; echo "vi""-done"' \
    --telnet "vi-done" 'tcsh; echo "sh""-again"' \
    --telnet "# " "Xecho \"te\"\"rm\"${XHOME}${KDELETE}${XEND}\"-keys\"" \
    --telnet "term-keys" "Xecho \"vt\"\"220\"${VHOME}${KDELETE}${VEND}\"-keys\"" \
    --telnet "vt220-keys" "${KDELETE}${KPGUP}"'echo "in-tc""sh-$?tcsh"' \
    --telnet "in-tcsh-1" 'exit' \
    --telnet "sh-again" 'top -s 1' \
    --telnet "COMMAND" 'q' \
    --telnet "# " 'echo "top""-done"' \
    --telnet "top-done" "${CTRLD}" \
    --type "flushed" 'cd /usr/spool/at; mv 2* 1999.001.0000.aa; /usr/libexec/atrun; cd /; while test ! -f /tmp/gcron; do sleep 5; done; echo "wai""ted"' \
    --type "waited" 'ls -l /tmp/gat /tmp/gcron; atq; echo cronlog-`grep -c "(guest) CMD (date" /usr/adm/cron`; echo tabs-`ls /var/cron/tabs`; echo "cr""on-done"' \
    --type "cron-done" 'sleep 5; who; cat /tmp/k; echo "@ex""it 00"; sync; reboot -h' \
    --boot system$case

serial=$out/serial.txt
for want in "shell-ok /root" "/tmp/dir" "same" "xa" "xb" "xc" "status 3" \
    "/dev/acctlog /dev/console /dev/consolectl /dev/errlog /dev/fl0 /dev/fl1 " "master.passwd" \
    "in-csh" "n=3 b v42" "f:/etc/motd" "f:/etc/group" "hist one two" \
    "said xy" "isdir" "st=4" "nosuch: Undefined variable" "/etc /tmp" \
    "Terminated *sleep 30" "[0-9.]*u [0-9.]*s 0:0[12] " \
    "alpha delta" "More \\\\('s than \\\\)'s in regular expression" \
    "No files saved." "screen_off: 600 -> 2" "screen_off: 2 -> 0" \
    "kern.linehz: Operation not permitted" "kern.linehz = 60" \
    'e" 2 lines, 14 characters' "gamma epsilon" \
    "host-i286" "tcsh-edit" "view\\*" "Running *sleep 30" \
    "lo0: flags=9<UP,LOOPBACK>" "inet 127.0.0.1 netmask 0xff000000" \
    "2 packets transmitted, 2 packets received" "Connected to 127.0.0.1" \
    "db-same" "Added guest, uid 100, in /home/guest." \
    "Also in: wheel staff" "^wheel:\*:0:root,guest" "^staff:\*:10:guest" \
    "rw-r--r-- *1 guest *guest .* .cshrc" \
    "guest:\*:100:31:Gus Guest,,,:/home/guest:/bin/tcsh" \
    "newfs: /sbin/mkfs -m 2 -n [0-9]* -i 4096 -s 2000 /dev//*rwd0d" "m/n = 2 " \
    "\*\* Phase 5 - Check Free List" "\*\* File system is clean; not checking" \
    "^/dev/wd0d .* /mnt" "/dev/rwd0d: file system is clean; not checking" \
    "^5 files, " \
    "selwait .* inetd" " [0-9][0-9]* system calls" " tin tout bps tps msps" \
    "[0-9]/ *[0-9]* processes" "swapmap entries, .* kB used" \
    "dmesg-3" "/usr/adm/messages:.* test: logged" \
    "/usr/adm/debuglog:.* test: logged" "unix: phys mem  = [0-9]" \
    "unix: /mnt: file system full" "^/usr/spool/at/past" "found /tmp/mp.orig" \
    "acct-[1-9]" "^root  *[0-9]*  *[0-9.]*cpu" \
    "ex-23-cde-bcd" "eg-2" "^18446744073709551616" "^3.1415926532" "^FF" \
    "^3  3.14 awk|1.41421 271 4" "awk-2-6-/dev/wd0b" "len-5" "cnt-321" \
    "spl-3z" "made-b-from-a" "\`b' is up to date" "yacc-same" "lex-same" \
    "(ptyp0)" "Login incorrect" "telnet-in" "guest  *ttyp0 .*(localhost)" \
    "^guest  *[0-9]*  *0  *[0-9]* p0  *0:00 sleep 20" "^guest  *p0 " "est-2" \
    "no crontab for guest" "^\* \* \* \* \* date >/tmp/gcron" \
    " 1st .* 23:59  *guest  *[0-9]*  *stdin" \
    "rw-r--r--  1 guest .*/tmp/gat" "rw-r-----  1 guest .*/tmp/gcron" \
    "no files in queue" "cronlog-[1-9]" "tabs-guest" "cron-done" \
    "/etc/master.passwd: Permission denied" "Changing password for guest" \
    "new-pw-ok" "Connection closed by foreign host" \
    "$found" \
    "inet 10.0.2.15 netmask 0xffffff00 broadcast 10.0.2.255" \
    "3 packets transmitted, 3 packets received" "File exists" \
    "(10.0.2.2) at " "default  *10.0.2.2  *done" \
    "root  *console" "root  *ttyv1" "root  *tty00" "halting"; do
    if ! grep -q "$want" "$serial"; then
        echo "system: no \"$want\" in what the system wrote" >&2
        exit 1
    fi
done
if ! tr -d '\r' < "$serial" | grep -a -A2 '^zero$' | tr '\n' ' ' |
    grep -q '^zero one three $'; then
    echo "system: /tmp/k is not as vi on the console left it" >&2
    exit 1
fi
# A tab erased and a line typed again.  The terminal driver reads back
# the characters waiting in the queue, from the segment that holds the
# character blocks.  It does this to find how wide the tab was (seven
# columns, after "# echo ta"), and to write the line again after ^R.
if ! python3 -I - "$serial" <<'EOF'
import sys
text = open(sys.argv[1], "rb").read()
sys.exit(not (b"# echo ta" + b" " * 7 + b"x\b \b" + b"\b" * 7 + b'b""-ok\r' in text
    and b"# echo ret^R\r\necho retyped" in text))
EOF
then
    echo "system: a tab was not erased, or a line not typed again, as typed" >&2
    exit 1
fi
# The user could read the password database, but not root's
# master.passwd.
if ! tr -d '\r' < "$serial" | grep -a -A1 '^as-guest$' |
    grep -q '^-rw-r--r--  1 root '; then
    echo "system: the user could not find out who owns /etc/passwd" >&2
    exit 1
fi

# What came over telnet from the host.  The login, with TERM set to
# xterm, which telnetd made of xterm-ghostty, and DEL as the erase
# character.  The file the host sent.  The first 20K of /etc/termcap,
# with the terminal's newlines, and its tabs expanded if the terminal
# was set to expand them.  vi in a window of 200 by 80: its last line
# is on the window's last line, it takes DEL for erase too, and it
# gets Home (to the top of the screen) from the termcap and End and
# Delete from root's .exrc.  tcsh, with the keys /etc/csh.cshrc binds.
# Each typed line starts with an X and ends with text typed after End.
# Its echo prints only if Home went to the line's start, Delete removed
# the X and End went back to the end.  The first line has the keys as
# an xterm sends them and the second as the console's screens send
# them.  Then Delete and Page Up on an empty line: tcsh must still be
# running, and the line must still be empty, for the echo to print
# in-tcsh-1.  top in that window: its two screen copies in curses take
# most of top's data segment.
python3 -I - "$out/telnet.txt" "$made/share/termcap/termcap" <<'EOF'
import re, sys
text = open(sys.argv[1], encoding="latin-1").read().replace("\r\n", "\n")
termcap = open(sys.argv[2], encoding="latin-1").read()[:20480]
bad = [w for w in ("erase DEL, kill ^U, intr ^C", "over-ne0 xterm\n",
                   "same-in", "dd-done", "\nerase-ok\n", "\033[80;1H",
                   "\ntwo\nhree\nvi-done", "\nterm-keys\n",
                   "\nvt220-keys\n", "\nin-tcsh-1\n", "\nsh-again\n",
                   "COMMAND", "Mem  :", "\ntop-done") if w not in text]
if "Screen too large" in text:
    bad.append("vi's window")
if "Cannot allocate" in text or "too large" in text:
    bad.append("top's window")
if not re.search(r"root\s+ttyp\d.*\(10\.0\.2\.2\)", text):
    bad.append("who on a pseudo-terminal")
lines = termcap.split("\n")
expanded = "\n".join(l.expandtabs(8) for l in lines)
if termcap not in text and expanded not in text:
    bad.append("/etc/termcap as it is")
if bad:
    sys.exit("system: telnet did not show %s" % ", ".join(bad))
EOF

# What the screens showed.  What /etc/rc printed as the system came
# up: fsck said it was checking the root, which was not clean, then,
# after the restart, found it clean.  vi's screen, all 25 lines of it,
# as the console's terminal drew it.  What the keyboard typed, with the
# Backspace key erasing a character on the screen too, as root's
# .profile sets it to.
python3 -I - "$out/screen.txt" <<'EOF'
import re, sys
screens = open(sys.argv[1], encoding="utf-8").read().split("=" * 80 + "\n")
rows = [s.split("\n")[:25] for s in screens]
lines = {r for s in rows for r in s}
vi = ["zero", "one", "two", "three"] + ["~"] * 20
want = ["/dev/wd0a: not unmounted cleanly; checking it takes minutes on a large disk",
        "/dev/wd0a: Marking file system clean",
        "/dev/wd0a: file system is clean; not checking",
        "starting system logger", "clearing /tmp",
        "standard daemons: update cron.",
        "starting network daemons: inetd.",
        "# echo abcd", "abcd", "term-pccons", "right",
        "AZ!@#$%^&*()_+{}|:<>?~"]
bad = [w for w in want if w not in lines]
if not any(s[:24] == vi for s in rows):
    bad.append("vi's screen")
if not any(re.search(r"root\s+ttyv1", r) for r in lines):
    bad.append("who am i on ttyv1")
if bad:
    sys.exit("system: the screens did not show %s" % ", ".join(bad))
EOF
python3 -I "$top/tools/fsck.py" system.img
python3 -I "$top/tools/fsck.py" -x /tmp/dir/m system.img | grep -q "for the 286"
python3 -I "$top/tools/fsck.py" -p d system.img
python3 -I "$top/tools/fsck.py" -p d -x /termcap system.img |
    cmp -s - "$made/share/termcap/termcap"
python3 -I "$top/tools/fsck.py" -p f system.img
echo "system: checked its root, logged in on a serial port, the screens and over telnet by the loopback interface and the Ethernet card, turned the display off and on again, could not change the clock's rate, used sh, csh, vi and tcsh, added a user with a password, made a file system, read the log and the accounting, used expr, awk, egrep, bc, dc and make, had yacc and lex make what the build's made, ran the user's jobs with cron and at, and halted"

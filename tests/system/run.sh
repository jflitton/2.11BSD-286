#!/bin/sh
# Test the system.  The machine boots from a hard disk whose root file
# system was not unmounted cleanly.  /etc/rc has fsck check the root,
# the system restarts, and it comes up to multi-user mode.  Then the
# test does the following.
#
# As root on the first serial port, the test:
# - logs in, and root's .profile shows the hints for a new system:
#   root has no password, and there are no user accounts;
# - uses sh, csh, vi, tcsh and some programs.  csh and tcsh must run,
#   without rehash, a program put in a directory of their path after
#   they hashed the path, and a program moved from one such directory to
#   another.  In csh, reading a file a second time must read no block
#   from the disk (the "0+" in time's line): the kernel's buffers keep
#   file data when there are more than 64 buffers;
# - turns the display off and on with sysctl, and finds that sysctl
#   cannot change the clock's rate (kern.linehz), which the timer chip
#   sets;
# - makes the password database the way tools/mkpasswd.py made the one
#   on the disk, and the two must be identical;
# - adds a user with adduser, in group wheel, and makes, checks and
#   mounts a file system;
# - looks at the processes, the kernel's tables, the system's counters
#   and the disk's counters with ps, pstat, vmstat and iostat;
# - finds in the log what the kernel printed as it started, a line from
#   logger, and the kernel's complaint when a small file system fills
#   up;
# - uses find, turns accounting on, and reads it with lastcomm and sa;
# - calculates with expr, awk, bc and dc, searches with egrep, and
#   makes a file with make;
# - has the system's yacc and lex process awk's grammar and scanner.
#   The C they make must be identical to what the build's yacc and lex
#   made;
# - adds a file to /etc/sudoers.d that has sudo mail root each time it
#   runs.  visudo -c must find /etc/sudoers and that file good, and
#   /etc/motd not a sudoers file.
#
# On two of the console's screens, with the keyboard, the test logs in
# and uses vi.
#
# Over the loopback interface, the test pings, and logs in with telnet
# as the new user, in csh.  The new user pages through a file in vi
# with Page Down and Page Up.  Only the .exrc that adduser gave the user
# maps those keys: without it, vi changes the case of a letter and the
# cursor stays on the first line.  The new user looks at its processes,
# the users and the connections with ps, w and netstat, gives cron a
# table and at a job, changes its full name with chfn and its password
# with passwd, and logs in again with the new password.  Before chfn the
# new user uses sudo.  sudo -l asks for the password, refuses a wrong
# one, and lists what wheel may run.  sudo then runs whoami as root and
# id as daemon without asking again.  After sudo -k, sudo -n must fail.
# sudo then asks for the password again and runs sh, which reads a line
# typed at the terminal.  The terminal must echo the line, and sh must
# get it: sudo must leave the terminal as it was before it asked.  It
# used to set the terminal from whatever the kernel's stack held, which
# left it without echo, or worse.
# sudoedit, with cp as the editor, must make a file in /etc that root
# owns.  Afterwards root finds each of these in /usr/adm/authlog, which
# only root may read, none of them in /usr/adm/messages, and sudo's
# mail to root.  A message logger sends to authpriv must go to authlog
# too, and not to messages.
#
# On the Ethernet, the test sets up the interface with /etc/rc.conf and
# /etc/netstart, pings the network's gateway, shows the gateway's
# address with arp, and flushes the routes with route.  Then the host
# logs in with telnet, sends a file each way, uses vi in a big window,
# and uses Home, End and Delete in tcsh's line editor.
#
# Then the test runs the new user's at job with atrun and waits for cron
# to run the new user's table.
#
# Last, the test stops cron, sets the date to 3 February 2031, and
# presses Ctrl-Alt-Del.  init logs the reboot, stops every process and
# reboots, and the system restarts with its root clean: fsck does not
# check it.  Root logs in on the screen, finds init's line in the log,
# and halts the system.  A root that was not clean would show on the
# screen as fsck checking it.  The date must still be in February 2031
# after the restart: only the clock chip could have kept it, and date
# set the chip (resettodr, usr/src/sys/i286/clock.c).  cron is stopped
# because it runs its tables for every minute of the years skipped.
# Before the restart the test makes start-up scripts in
# /usr/local/etc/rc.d, and an /etc/rc.local.  As the system starts again,
# /etc/rc must run the scripts in order of name, with rc.conf's
# variables, go on past one that exits and one with a syntax error, leave
# alone a file whose name does not end in .sh, and run rc.local last.
# A program that rc.local starts with & must still run after root logs in.
# The test also sets named=YES in /etc/rc.conf and renames named, as if its
# package were not installed.  /etc/rc must say which package to install,
# and must not say that named has started.
#
# A second boot, in an 86Box started again, finds the clock chip at the
# host's date, years behind the root's last write.  The kernel must say
# so and take the root's time (usr/src/sys/sys/init_main.c).
#
# The kernel, /boot, the C library, the programs and the root file
# system are all built as for a real machine (usr/src/sys/PC,
# usr/src/sys/i286stand, usr/src's Makefiles, and tools/build).
#
# NETCARD chooses 86Box's Ethernet card: ne2k8, the default, an 8-bit
# NE2000 like the PicoMEM's; ne2k, a 16-bit NE2000; novell_ne1k, an
# NE1000, with half an NE2000's memory; 3c503, a 3C503; 3c509b, a
# 3C509B; or 3c529, a 3C529, which puts the system on a PS/2 Model 50
# with 2 MB.  tests/harness/runtest.py describes them, and
# docs/network.md says how the driver tells which card it has.  TOOLS=cross builds the
# system with the cross compiler, and TOOLS=native with the system's
# own compiler, assembler and linker.  TOOLS_KERNEL, TOOLS_PROGRAMS and
# TOOLS_BOOT choose the tools for the kernel, the programs or the boot
# programs alone.  With none of these set, the build is the default one
# (tests/harness/system.sh).  Each case has its own directory,
# obj/tests/system-n and so on.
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

# gram.fs, a file system holding awk's grammar and scanner, and the C
# that the build's yacc and lex (obj/host) made from them.  The system's
# own yacc and lex must make the same C.
rm -rf gram && mkdir gram
cp "$top/usr/src/bin/awk/awk.g.y" "$top/usr/src/bin/awk/awk.lx.l" gram
(cd gram && "$top/obj/host/yacc" -d awk.g.y >/dev/null &&
    mv y.tab.c awk.g.c && mv y.tab.h awk.g.h &&
    "$top/obj/host/lex" awk.lx.l && mv lex.yy.c awk.lx.c)
for f in gram/*; do echo "f /${f#gram/} 644 $f"; done > gram.proto
python3 -I "$top/tools/mkfs.py" -s 400 gram.proto gram.fs >/dev/null

# system.img, an IDE disk with a PC partition table, like case wd in
# tests/kernel.  The root is in partition a, a swap area in b, and room
# for a file system in d.  Partition e has room for a file system too
# small to hold the kernel.  gram.fs is in f.
geometry=$(python3 -I "$top/tools/mkdisk.py" -p -g 977,5,17 \
    -b "$stand/hdboot.bin" -m "$stand/mbr.bin" system.img a=root.fs b=swap:4000 d=fs:4000 e=fs:200 f=gram.fs | tail -1)

# How the test types (see tests/harness/runtest.py):
#
# - --type types on the serial port, and --key types on the keyboard
#   once the screen shows the text it waits for.
# - Each text to type waits for text that only the system writes.  The
#   system echoes each typed line, so any text that a later step waits
#   for is split with quotes where it is typed, and the echo does not
#   match.
# - A text may hold several lines; the terminal keeps them until the
#   program reads them.  A text may also hold an escape for vi, or
#   other control characters for tcsh's line editor.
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
# leaves the xterm in, and as the console's screens send them.  Page Up
# and Page Down.
XHOME=${ESC}[H
XEND=${ESC}[F
VHOME=${ESC}[1~
VEND=${ESC}[4~
KPGUP=${ESC}[5~
KPGDN=${ESC}[6~
# $services is /etc/services with its final newline kept, which a plain
# $(cat) would drop.  Over telnet the host types it three times into
# cat, and the system compares what arrived with three copies of its
# own /etc/services.
services=$(cat "$top/usr/src/etc/services"; echo x)
services=${services%x}
# The card's interface, and what the kernel says when it finds it.
case ${NETCARD:-ne2k8} in
3c509b)	iface=ep0 found="ep0 at 0x300 irq 10: " ;;
3c529)	iface=ep0 found="ep0 at 0x200 irq 3: " ;;
3c503)	iface=ec0 found="ec0 at 0x300 irq 5: " ;;
*)	iface=ne0 found="ne0 at 0x300 irq 3: " ;;
esac
# csh reads /usr/share/misc/termcap, which is 143K, twice.  The second
# read comes from the buffers if they can hold it.  With 4 MB of memory
# there are 256 buffers of 1K.  With 2 MB, as the Model 50 here has, 128,
# and with 1 MB (MEM=1024, tests/harness/runtest.py) 64, which keep no
# file data, so there the second read reads the disk again.
reread="% 0+"
if [ "${MEM:-4096}" -lt 4096 ] || [ "$NETCARD" = 3c529 ]; then
    reread=sw
fi
# The run takes a little over 600 emulated seconds.
TIMEOUT=${TIMEOUT:-900} python3 -I "$top/tests/harness/runtest.py" \
    --hd system.img,$geometry,xtide --until halting --resets 2 \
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
    --type "st=4" 'mkdir /tmp/na /tmp/nb; echo "echo mo""ved-ok" > /tmp/na/moved; chmod 755 /tmp/na/moved; set path = ($path /tmp/na /tmp/nb); echo "ha""shed"' \
    --type "hashed" 'mv /tmp/na/moved /tmp/nb; echo "echo fr""esh-ok" > /tmp/nb/fresh; chmod 755 /tmp/nb/fresh; fresh; moved' \
    --type "moved-ok" 'echo $nosuch' \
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
    --type "Terminated" 'mkdir /tmp/ta /tmp/tb; echo "echo tmo""ved-ok" > /tmp/ta/tmoved; chmod 755 /tmp/ta/tmoved; set path = ($path /tmp/ta /tmp/tb); echo "tha""shed"' \
    --type "thashed" 'mv /tmp/ta/tmoved /tmp/tb; echo "echo tfr""esh-ok" > /tmp/tb/tfresh; chmod 755 /tmp/tb/tfresh; tfresh; tmoved' \
    --type "tmoved-ok" 'exit' \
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
    --type "# " 'echo "Defaults mail_always" >/etc/sudoers.d/mail; chmod 440 /etc/sudoers.d/mail; visudo -c; visudo -c -f /etc/motd; echo "visudo-$?"' \
    --type "visudo-" 'ifconfig lo0' \
    --type "netmask" 'ping -c 2 127.0.0.1' \
    --type "packet loss" 'telnet 127.0.0.1' \
    --type "login: " 'guest' \
    --type "Password:" 'not-the-pw' \
    --type "login: " 'guest' \
    --type "Password:" 'Gu3st-pw' \
    --type "% " 'echo "tel""net-in"; who; echo "as-gu""est"; ls -l /etc/passwd; cat /etc/master.passwd' \
    --type "% " "awk 'BEGIN { for (i = 1; i <= 99; i++) print \"line\" i }' </dev/null >pg; vi pg" \
    --type '"pg" 99 lines' "${KPGDN}${KPGDN}${KPGUP}:.w pgat${CR}:q!" \
    --type "% " 'echo "pg""-at-`cat pgat`"' \
    --type "% " 'sleep 20 & sleep 1; ps axu | grep "[s]leep 20"; w -s | grep "^gu""est"; echo "est-`netstat -n | grep -c ESTAB`"; kill %1' \
    --type "% " 'crontab -l; echo "* * * * * date >/tmp/gcron" >ct; crontab ct; crontab -l | grep gcron; echo "echo ran >/tmp/gat" | at 2359; atq' \
    --type "% " 'sudo -l' \
    --type "Password:" 'not-the-pw' \
    --type "Password:" 'Gu3st-pw' \
    --type "% " 'echo "who-`sudo whoami`"; echo "id-`sudo -u daemon id`"; sudo -k; sudo -n true; echo "n-$status"' \
    --type "% " "sudo sh -c 'echo rd-a\"\"sk; read a; echo rd-got-\$a'; sudo -k" \
    --type "Password:" 'Gu3st-pw' \
    --type "rd-ask" 'yes' \
    --type "% " 'echo "edited" >/tmp/gse; setenv SUDO_EDITOR "cp /tmp/gse"; sudoedit /etc/gedit; unsetenv SUDO_EDITOR' \
    --type "Password:" 'Gu3st-pw' \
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
    --type "cron-done" 'logger -p authpriv.info -t test "pri""vate"; sleep 2; echo priv-`grep -c "test: private" /usr/adm/authlog`-`grep -c "test: private" /usr/adm/messages`; ls -l /etc/gedit /usr/adm/authlog; echo "ged-`cat /etc/gedit`"; echo "lo""gs"' \
    --type "logs" 'sed -n "s/.*sudo: *guest : /alog /p" /usr/adm/authlog; echo "msgs-`grep -c sudo: /usr/adm/messages`"; echo "mail-`grep -c SECURITY /usr/spool/mail/root`"; echo "su""do-done"' \
    --type "sudo-done" 'mkdir /usr/local/etc /usr/local/etc/rc.d; cd /usr/local/etc/rc.d; echo "echo one >/tmp/rcd; exit 1" >1.sh; echo "if then" >2.sh; echo "echo no >>/tmp/rcd" >3.sh.pkgnew; echo "ma""de-1"' \
    --type "made-1" "echo 'echo rcd-\$screen_off >>/tmp/rcd; echo -n \" four\"' >4.sh; echo 'sleep 9999 & echo local-\$screen_off >>/tmp/rcd; exit 1' >/etc/rc.local; cd /; echo \"ma\"\"de-2\"" \
    --type "made-2" 'mv /usr/sbin/named /usr/sbin/named-; echo named=YES >>/etc/rc.conf; echo "ma""de-3"' \
    --type "made-3" 'sleep 5; who; cat /tmp/k; kill `ps ax | grep "[c]ron *$" | sed "s/^ *//;s/ .*//"`; date -u 3102030405 >/dev/null; echo "cad-n""ow" >/dev/console' \
    --key "*cad-now" '{Ctrl-Alt-Del}' \
    --key "login: " 'root' \
    --key "# " 'echo rc-`cat /tmp/rcd`-`ps ax | grep -c "[s]leep 9999"` >/dev/tty00' \
    --key "# " 'n=`grep -c "init: rebooting on SIGINT" /usr/adm/messages`; set `date -u`; echo "cm""os-$2-$3-$6" >/dev/tty00; echo "sig""int-$n" >/dev/tty00; echo "@ex""it 00" >/dev/tty00; sync; reboot -h' \
    --boot system$case

serial=$out/serial.txt
for want in "root has no password.  Use the passwd command" \
    "No user accounts yet.  Use the adduser command" "shell-ok /root" "/tmp/dir" "same" "xa" "xb" "xc" "status 3" \
    "/dev/acctlog /dev/console /dev/consolectl /dev/errlog /dev/fl0 /dev/fl1 " "master.passwd" \
    "in-csh" "n=3 b v42" "f:/etc/motd" "f:/etc/group" "hist one two" \
    "said xy" "isdir" "st=4" "^fresh-ok" "^moved-ok" \
    "nosuch: Undefined variable" "/etc /tmp" \
    "Terminated *sleep 30" "[0-9.]*u [0-9.]*s 0:0[12] " \
    "alpha delta" "More \\\\('s than \\\\)'s in regular expression" \
    "No files saved." "screen_off: 600 -> 2" "screen_off: 2 -> 0" \
    "kern.linehz: Operation not permitted" "kern.linehz = 60" \
    'e" 2 lines, 14 characters' "gamma epsilon" \
    "host-i286" "tcsh-edit" "view\\*" "Running *sleep 30" "^tfresh-ok" \
    "^tmoved-ok" \
    "lo0: flags=9<UP,LOOPBACK>" "inet 127.0.0.1 netmask 0xff000000" \
    "2 packets transmitted, 2 packets received" "Connected to 127.0.0.1" \
    "db-same" "Added guest, uid 100, in /home/guest." \
    "Also in groups: wheel staff" "^wheel:\*:0:root,guest" "^staff:\*:10:guest" \
    "rw-r--r-- *1 guest *guest .* .cshrc" \
    "rw-r--r-- *1 guest *guest .* .exrc" "pg-at-line[1-9][0-9]" \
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
    "^/etc/sudoers: parsed OK" "^/etc/sudoers.d/mail: parsed OK" \
    "^parse error in /etc/motd" "^visudo-1" \
    "usual lecture from the local System" "Sorry, try again" \
    "User guest may run the following commands" "(ALL : ALL) ALL" \
    "^who-root" "^id-uid=1(daemon) gid=1(daemon)" \
    "a password is required" "^n-1" \
    "^-rw-r--r--  1 root .*/etc/gedit" "^-rw-------  1 root .*/usr/adm/authlog" \
    "^ged-edited" "^alog TTY=ttyp0 ; PWD=/home/guest ; USER=root ; COMMAND=list" \
    "^alog TTY=ttyp0 ; PWD=/home/guest ; USER=root ; COMMAND=/usr/bin/whoami" \
    "^alog TTY=ttyp0 ; PWD=/home/guest ; USER=daemon ; COMMAND=/usr/bin/id" \
    "^alog a password is required ; TTY=ttyp0 ; PWD=/home/guest ; USER=root ; COMMAND=/bin/true" \
    "^alog TTY=ttyp0 ; PWD=/home/guest ; USER=root ; COMMAND=sudoedit /etc/gedit" \
    "^msgs-0" "^mail-[1-9]" "^priv-1-0" \
    "$found" \
    "inet 10.0.2.15 netmask 0xffffff00 broadcast 10.0.2.255" \
    "3 packets transmitted, 3 packets received" "File exists" \
    "(10.0.2.2) at " "default  *10.0.2.2  *done" \
    "root  *console" "root  *ttyv1" "root  *tty00" "cmos-Feb-3-2031" "sigint-1" \
    "rc-one rcd-600 local-600-1" "halting"; do
    if ! grep -q "$want" "$serial"; then
        echo "system: no \"$want\" in what the system wrote" >&2
        exit 1
    fi
done
if ! tr -d '\r' < "$serial" | grep -a -A2 '^rd-ask$' | tr '\n' ' ' |
    grep -q '^rd-ask yes rd-got-yes '; then
    echo "system: the answer typed to sh under sudo was not echoed, or sh" \
        "did not get it" >&2
    exit 1
fi
if ! tr -d '\r' < "$serial" | grep -a -A2 '^zero$' | tr '\n' ' ' |
    grep -q '^zero one three $'; then
    echo "system: /tmp/k is not as vi on the console left it" >&2
    exit 1
fi
# Erasing a tab, and retyping a line with ^R.  For both, the terminal
# driver reads back the characters waiting in its input queue, from the
# segment that holds the character blocks.  For the tab, it does this to
# find how wide the tab was: seven columns, after "# echo ta".  For ^R,
# it does this to write the line again.
if ! python3 -I - "$serial" <<'EOF'
import sys
text = open(sys.argv[1], "rb").read()
sys.exit(not (b"# echo ta" + b" " * 7 + b"x\b \b" + b"\b" * 7 + b'b""-ok\r' in text
    and b"# echo ret^R\r\necho retyped" in text))
EOF
then
    echo "system: the terminal driver did not erase the tab, or did not" \
        "retype the line after ^R" >&2
    exit 1
fi
# The new user, logged in over the loopback interface, lists
# /etc/passwd, which everyone may read, and tries to read
# /etc/master.passwd, which only root may read.  ls must show
# /etc/passwd's mode and its owner, root.
if ! tr -d '\r' < "$serial" | grep -a -A1 '^as-guest$' |
    grep -q '^-rw-r--r--  1 root '; then
    echo "system: the user could not find out who owns /etc/passwd" >&2
    exit 1
fi

# What the host's telnet session must have shown:
# - the login, with TERM set to xterm, which telnetd made of
#   xterm-ghostty, and DEL as the erase character.  root's .profile
#   still says root has no password, but no longer that there are no
#   user accounts, because the test has added one;
# - the file the host sent, received intact;
# - the first 20K of /etc/termcap, with the terminal's newlines, and its
#   tabs expanded if the terminal was set to expand them;
# - vi in a window of 200 by 80: vi's last line is on the window's last
#   line, vi takes DEL for erase too, and vi gets Home (to the top of
#   the screen) from the termcap and End and Delete from root's .exrc;
# - tcsh with the keys /etc/csh.cshrc binds.  Each typed line starts
#   with an X and ends with text typed after End.  The line's echo
#   prints only if Home went to the line's start, Delete removed the X
#   and End went back to the end.  The first line has the keys as an
#   xterm sends them (term-keys) and the second as the console's screens
#   send them (vt220-keys);
# - Delete and Page Up on an empty line in tcsh: tcsh must still be
#   running, and the line must still be empty, for the echo to print
#   in-tcsh-1;
# - top in that window.  top's two screen copies in curses take most of
#   top's data segment.
python3 -I - "$out/telnet.txt" "$made/share/termcap/termcap" <<'EOF'
import re, sys
# telnetd sends a carriage return that ends what it read from the
# pseudo-terminal as CR NUL, as for one with no line feed after it, and
# the line feed comes with what it reads next.  A terminal shows CR NUL
# LF as it shows CR LF.  newline="" keeps Python from changing each CR
# to a newline as it reads the file.
text = open(sys.argv[1], encoding="latin-1", newline="").read().replace("\r\0\n", "\n").replace("\r\n", "\n")
termcap = open(sys.argv[2], encoding="latin-1").read()[:20480]
bad = [w for w in ("erase DEL, kill ^U, intr ^C", "over-ne0 xterm\n",
                   "root has no password.  Use the passwd command to set one.\n",
                   "same-in", "dd-done", "\nerase-ok\n", "\033[80;1H",
                   "\ntwo\nhree\nvi-done", "\nterm-keys\n",
                   "\nvt220-keys\n", "\nin-tcsh-1\n", "\nsh-again\n",
                   "COMMAND", "Mem  :", "\ntop-done") if w not in text]
if "No user accounts yet" in text:
    bad.append("root's hints without the adduser one")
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

# What the console's screens must have shown:
# - what /etc/rc printed as the system came up: fsck said it was
#   checking the root, which was not clean, and after the restart said
#   the root was clean;
# - vi's screen, all 25 lines of it, as the console's terminal drew it;
# - what the keyboard typed, with the Backspace key also erasing a
#   character on the screen, as root's .profile sets it to;
# - after Ctrl-Alt-Del, on the login screen of the restarted system,
#   fsck saying the root was clean, and /etc/rc saying that named is not
#   installed.  The screen the test waited for before pressing the keys
#   shows "cad-now", and the next is that one.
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
cad = [i for i, s in enumerate(rows) if any("cad-now" in r for r in s)]
if not cad or cad[0] + 1 >= len(rows) or \
        "/dev/wd0a: file system is clean; not checking" not in rows[cad[0] + 1]:
    bad.append("a clean root after Ctrl-Alt-Del")
if not cad or not {"named not started: type `pkg install named'",
                   "starting network daemons: inetd."} <= set(rows[cad[0] + 1]):
    bad.append("that named is not installed")
if bad:
    sys.exit("system: the screens did not show %s" % ", ".join(bad))
EOF
python3 -I "$top/tools/fsck.py" system.img
python3 -I "$top/tools/fsck.py" -x /usr/adm/messages system.img |
    grep -q "init: rebooting on SIGINT"
python3 -I "$top/tools/fsck.py" -p d system.img
python3 -I "$top/tools/fsck.py" -p d -x /termcap system.img |
    cmp -s - "$made/share/termcap/termcap"
python3 -I "$top/tools/fsck.py" -p f system.img

# The second boot: 86Box sets the clock chip from the host as it starts,
# and the root was last written in 2031.
TIMEOUT=${TIMEOUT:-900} python3 -I "$top/tests/harness/runtest.py" \
    --hd "$out/system.img",$geometry,xtide --until halting \
    --type "login: " "root" \
    --type "# " 'dmesg | grep "^clock"; set `date -u`; echo "ye""ar-$6"; echo "@ex""it 00"; sync; reboot -h' \
    --boot system$case-clock
serial=$top/obj/tests/system$case-clock/serial.txt
for want in "^clock [0-9]* days behind root" "^year-2031"; do
    if ! tr -d '\r' < "$serial" | grep -q "$want"; then
        echo "system: no \"$want\" from the second boot, with the clock chip behind the root" >&2
        exit 1
    fi
done
echo "system: checked its root, logged in on a serial port, the screens and over telnet by the loopback interface and the Ethernet card, turned the display off and on again, could not change the clock's rate, used sh, csh, vi and tcsh, ran programs put in the path after csh and tcsh started, added a user with a password, made a file system, read the log and the accounting, used expr, awk, egrep, bc, dc and make, had yacc and lex make what the build's made, ran the user's jobs with cron and at, rebooted with Ctrl-Alt-Del with the root left clean and the date that was set, halted, and started again with the root's time for a clock chip years behind"

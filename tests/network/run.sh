#!/bin/sh
# Test the network's programs.  Boot the system from a hard disk to
# multi-user with an Ethernet card, log in on the first serial port as
# root, and add two users, guest and ftp.  Then have the system run each
# of the checks in tests/network/checks, which are on a file system of
# their own (tests/harness/checks.py):
# - the interface brought up, and inetd given more daemons to start;
# - ntp's check of its arithmetic;
# - finger and fingerd;
# - tcpd's rules, with a connection it refuses;
# - rsh, rcp and rexecd;
# - tftp;
# - ftp as a user, as users it must refuse, and as the anonymous user;
# - wget, from a web server on the host (httpd.py), from ftpd, following
#   links, and with an https URL through a proxy there;
# - uweb, with wget and nc fetching from it, requests for files outside
#   its directory, more clients at once than it has files for, and
#   directories to list;
# - ping, wget and rsh while other connections are stalled, and hold as
#   many network buffers as the kernel lets them (stalld.py);
# - tinyirc -dumb, with an IRC server on the host (ircd.py);
# - nc, whois and traceroute;
# - the daemons that keep the network informed (rwhod, timed, ntpd and
#   routed), with the programs that query them;
# - ntp -s and ntp -sf, which set the clock from an NTP server on the
#   host (ntpd.py);
# - hunt, which looks for a game by broadcasting on the Ethernet;
# - named, identd and rdist;
# - news: inews posts to a news server on the host (nntpd.py), and
#   newsetup and rn -c find its articles;
# - nntpd, serving news written by hand as B news would keep it, with
#   mkgrdates; nntpxmit offering it articles; and nntpxfer fetching
#   them from the server on the host;
# - trpt, with the trace of an rsh;
# - lpr and lpd, to a printer that is a file and to the same printer
#   over the network, with lpq, lprm, lpc and pac;
# - mail: newaliases, which must make the same database as
#   tools/mkaliases.py; /bin/mail and Mail sending through sendmail;
#   Mail and from(1) reading mail; sendmail's SMTP server; an alias;
#   msgs; vacation; popper; ex's preserve, which mails the user; cron,
#   which mails what a job printed; and rmail and sendbug, which mail
#   the user ftp.
# Then use the programs that need a terminal:
# - rn, where root reads the two articles, after the page rn shows a
#   new user once;
# - tinyirc, full-screen, with a nick that the server refuses, two
#   channels, and a connection that the server drops;
# - rlogin as a user with a password, and as one /etc/hosts.equiv lets
#   in without one, one inside the other, and rlogin's escape;
# - biff and comsat, which tell the user logged in from the host with
#   telnet that mail has come;
# - talk between root on the serial port and that user, whom tcpd let
#   through.
# comsat may still be running from an earlier letter, and it rereads who
# is logged in only every 15 seconds.  So root sends the letter for biff
# 15 seconds after the user logs in from the host.  The kernel, /boot,
# the C library, the programs and the root file system are built as they
# would be for a real machine, as in tests/system.
#
# The Ethernet card is 86Box's NETCARD, ne2k8 if it is not set, as in
# tests/system.  TOOLS, TOOLS_KERNEL and TOOLS_PROGRAMS are also as
# there.  With ROOTFS set, that root file system is booted instead of
# the one built here, with the kernel that is /unix in it, as in
# tests/programs.  It can be one the system built itself
# (tests/self/progs.sh).
# Run from the top of the repository after `. tools/env.sh`.
set -e
if [ "$EMU" = qemu ]; then
    echo "tests/network needs 86Box: the kernel is for a 286" >&2
    exit 2
fi
top=$(cd "$(dirname "$0")/../.." && pwd)
. "$top/tests/harness/system.sh"
out=$top/obj/tests/network$case
mkdir -p "$out"
buildsys

# checks.fs, the file system that holds the checks, on partition d.  It
# also holds ntp's arithmetic test, ntest, which ntp's Makefile runs
# after building ntp, and rexec.in, the request a client of rexecd sends: a
# port for errors (none here), a user, a password and a command.
cd "$out"
cp "${ROOTFS:-$top/obj/root/root.fs}" root.fs
rm -rf checks
# The setup check brings the network up, which every other check needs,
# so it runs whatever ONLY names.
if [ -n "${ONLY:-}" ]; then
    ONLY="setup $ONLY"
    export ONLY
fi
python3 -I "$top/tests/harness/checks.py" "$top/tests/network/checks" checks
python3 -I "$top/tools/strip.py" "$made/usr.sbin/ntp/ntest" checks/d/ntest
python3 -I "$top/tests/network/httpd.py" -w checks/d/big.bin
printf '0\0guest\0Gu3st-pw\0echo rexec-$USER; echo err >&2\0' > checks/d/rexec.in
{
    echo "d /t 755"; echo "d /x 755"; echo "d /d 755"
    echo "f /check.sh 644 checks/check.sh"
    echo "f /names 644 checks/names"
    for f in checks/t/* checks/x/* checks/d/*; do
        echo "f /${f#checks/} 644 $f"
    done
} > checks.proto
python3 -I "$top/tools/mkfs.py" -s 400 checks.proto checks.fs >/dev/null

geometry=$(python3 -I "$top/tools/mkdisk.py" -p -g 977,5,17 \
    -b "$stand/hdboot.bin" -m "$stand/mbr.bin" network.img a=root.fs b=swap:4000 d=checks.fs | tail -1)

# Timing rules for the terminal steps:
#
# - Each typed line waits for text that only the system writes, as in
#   tests/system.
# - A program that sets up the terminal as it starts, as rlogin does,
#   discards whatever was typed before.  So a line meant for the remote
#   side of an rlogin waits for that side's greeting.
# - The second rlogin runs inside the first.  rlogin's escape is read by
#   the first rlogin, and closing the first ends both.
# - rn discards what was typed before each of its prompts, unless it is
#   given -T.  Without -T, whether the Return after each key reached the
#   next prompt would depend on how fast the machine is.  With -T, rn
#   takes keys in order, so they are all typed at once: a space for the
#   page rn shows a new user, y to read the group, n for the second
#   article, q to leave the group, and q to leave rn.
# - tinyirc gets a ^Z before the word "act".  root's shell is sh, which
#   has no job control, so the ^Z must do nothing.  The words "drop",
#   "act" and "/quit" are typed with a letter missing, which is put in
#   after the Left arrow.  A terminal sends an arrow as ESC [ or as
#   ESC O, so both are used.  ESC [ 5 ~ is Page Up, which must do nothing.
#   Two Up arrows bring back "act", to say it again.  Before "/quit" is
#   mended, two Up and two Down arrows must come back to it.
# - Before the telnet from the host, a loop waits until both rlogin
#   sessions are gone: their rlogind and guest's processes.  They free
#   their pseudo-terminals some time after the escape, and until then
#   telnetd may find ttyp0 and ttyp1 still in use.
# - The user waits 5 seconds before answering root's talk.  talk writes
#   on the user's terminal first, and leaves its invitation with talkd
#   after that.  An answer that comes in between finds no invitation, and
#   then each side calls the other for good.
# - talk draws with cursor motions.  Its last line, "[Connection
#   closing. Exiting]", is written over the line before it, starting at
#   the first character where the two lines differ.
CTRLC=$(printf '\003')
CTRLD=$(printf '\004')
CTRLZ=$(printf '\032')
ESC=$(printf '\033')
# A news server for rn and nntpxfer on the host (nntpd.py), which the
# system reaches at 10.0.2.2.  The news check adds the name newshost to
# /etc/hosts and rn's server file, then removes it from /etc/hosts, so
# that telnetd and who still see the host as 10.0.2.2.  The rn step at
# the terminal adds the name back only while rn runs.
# A web server for wget, at 10.0.2.2 port 8286 (httpd.py).
# An NTP server for ntp, at 10.0.2.2 (ntpd.py).
# An IRC server for tinyirc, at 10.0.2.2 port 8667 (ircd.py).
# The other end of the stalled connections, at 10.0.2.2 port 8868
# (stalld.py).
rm -f posted commands requests irc
python3 -I "$top/tests/network/nntpd.py" "$out" &
nntpd=$!
python3 -I "$top/tests/network/httpd.py" "$out" &
httpd=$!
python3 -I "$top/tests/network/ntpd.py" &
ntpd=$!
python3 -I "$top/tests/network/ircd.py" "$out" &
ircd=$!
python3 -I "$top/tests/network/stalld.py" &
stalld=$!
trap 'kill $nntpd $httpd $ntpd $ircd $stalld 2>/dev/null' EXIT
# The steps: log in and run the checks, then the steps that need a
# terminal, then stop.  With ONLY set, only the checks it names run
# (tests/harness/checks.py), and then the system stops.
set -- --type "login: " "root" \
    --type "# " '/usr/local/adduser' \
    --type "Login name: " 'guest' \
    --type "Full name: " 'Guest User' \
    --type "Group [staff]: " 'guest' \
    --type "Other groups: " '' \
    --type "Shell [/bin/tcsh]: " '/bin/sh' \
    --type "Home directory [/home/guest]: " '' \
    --type "Uid [100]: " '' \
    --type "Add this user [y]: " '' \
    --type "New password:" 'Gu3st-pw' \
    --type "Retype new password:" 'Gu3st-pw' \
    --type "# " 'sleep 3; /usr/local/adduser' \
    --type "Login name: " 'ftp' \
    --type "Full name: " 'Anonymous FTP' \
    --type "Group [staff]: " 'guest' \
    --type "Other groups: " '' \
    --type "Shell [/bin/tcsh]: " '/bin/sh' \
    --type "Home directory [/home/ftp]: " '' \
    --type "Uid [101]: " '' \
    --type "Add this user [y]: " '' \
    --type "New password:" 'N0-0ne-in' \
    --type "Retype new password:" 'N0-0ne-in' \
    --type "# " 'sleep 3; mount /dev/wd0d /mnt; sh /mnt/check.sh; umount /mnt'
if [ -n "${ONLY:-}" ]; then
    set -- "$@" --type "checks: " 'echo "@ex""it 00"; sync; reboot -h'
else
    set -- "$@" \
    --type "checks: " 'cp /etc/hosts /tmp/hosts; echo "10.0.2.2 newshost" >> /etc/hosts; /usr/new/rn -T' \
    --type "[MORE]" ' ynqq' \
    --type "# " 'cp /tmp/hosts /etc/hosts; /usr/local/tinyirc taken 10.0.2.2 8667' \
    --type "New Nick? " 'tester' \
    --type "Welcome to the test" '/join #one' \
    --type "#one formed" '/join #two' \
    --type "#two formed" 'escape' \
    --type "plain text" "drp${ESC}[Do" \
    --type "Joined #two again" "${CTRLZ}ct${ESC}OD${ESC}OD${ESC}[5~a" \
    --type "bob waves" '/me waves' \
    --type "* tester waves" "${ESC}[A${ESC}OA" \
    --type "bob waves" "/qit${ESC}[A${ESC}[A${ESC}[B${ESC}OB${ESC}[D${ESC}[Du" \
    --type "Closing Link" 'rlogin localhost -l guest' \
    --type "$ " 'who am i; echo "rl""-in" $TERM `tty`' \
    --type "rl-in" "${CTRLD}" \
    --type "# " 'rm /home/guest/.rhosts; rlogin localhost -l guest' \
    --type "Password:" 'Gu3st-pw' \
    --type "Last login" 'echo "rl""-pw"; rsh localhost echo "rsh""-equiv"' \
    --type "rsh-equiv" 'rlogin localhost' \
    --type "Last login" 'echo "rl""-two" `tty`' \
    --type "rl-two" '~.' \
    --type "Closed connection." 'while ps ax | grep "[r]logind" >/dev/null || ps axu | grep "^guest " >/dev/null; do sleep 1; done; echo "rl""-gone"' \
    --type "rl-gone" 'who' \
    --telnet "login: " 'guest' \
    --telnet "Password:" 'Gu3st-pw' \
    --telnet "$ " 'echo "tel""-in" $TERM; mesg; biff y; biff; who' \
    --type "# " 'sleep 20; echo comsat-body | mail guest' \
    --telnet "comsat-body" '' \
    --type "# " 'talk guest' \
    --telnet "respond with" 'sleep 5; talk root@pc286' \
    --telnet "established" 'hello-from-guest' \
    --type "hello-from-guest" 'hello-from-root' \
    --telnet "hello-from-root" "${CTRLC}" \
    --type "Exiting]" 'echo "after""-talk"' \
    --telnet "$ " "${CTRLD}" \
    --type "after-talk" 'sleep 2; who; echo "@ex""it 00"; sync; reboot -h'
fi
TIMEOUT=${TIMEOUT:-1200} python3 -I "$top/tests/harness/runtest.py" \
    --hd network.img,$geometry,xtide --until halting \
    --net ${NETCARD:-ne2k8} --term vt100:80x24 "$@" \
    --boot network$case

serial=$out/serial.txt
if grep -q "^BAD " "$serial"; then
    tr -d '\r' < "$serial" | sed -n '/^BAD /,/^END /p' >&2
    echo "network: those checks did not write what they must" >&2
    exit 1
fi
n=$(wc -l < checks/names | tr -d ' ')
if ! grep -q "^checks: $n ok, 0 bad" "$serial"; then
    echo "network: not all $n checks ran" >&2
    exit 1
fi
if [ -n "${ONLY:-}" ]; then
    echo "network: $n checks passed (ONLY=$ONLY)"
    exit 0
fi
# The test types a command when rlogin shows "Last login", before the
# remote shell has written its prompt.  The echo of the whole command
# may then come before the prompt, and the command's output follows the
# prompt on the same line.  So rl-pw and rl-two are searched for
# anywhere in a line, not only at its start.  The quotes inside the
# typed commands stop the echoed command from matching.
for want in "^rl-in vt100 /dev/ttyp0" "pc286.guest  *ttyp0 .*(localhost)" \
    "Connection closed\." "rl-pw" "^rsh-equiv" "rl-two /dev/ttyp1" \
    "^Closed connection." "Waiting for your party to respond" \
    "Connection established" "hello-from-guest" "^after-talk" \
    "^root  *tty00" "halting"; do
    if ! grep -q -- "$want" "$serial"; then
        echo "network: no \"$want\" in what the system wrote" >&2
        exit 1
    fi
done
# Check that rn at the terminal showed both articles, and removed the
# extra dot the server adds to a line that starts with a dot.  Check
# that the server was asked for the group and both articles, and got
# the article inews posted, with the From and Path lines inews added.
for want in "first-article-body" ".a line that begins with a dot" \
    "second-article-body"; do
    if ! grep -a -q -- "$want" "$serial"; then
        echo "network: rn did not show \"$want\"" >&2
        exit 1
    fi
done
if grep -a -q "^\.\.a line" "$serial"; then
    echo "network: rn showed a line's doubled dot" >&2
    exit 1
fi
for want in "^GROUP test.news" "^ARTICLE 1" "^ARTICLE 2" "^POST"; do
    if ! grep -q -- "$want" commands; then
        echo "network: the news server was not asked \"$want\"" >&2
        exit 1
    fi
done
for want in "^Newsgroups: test.news" \
    "^From: root@pc286.uucp (System Administrator)" "^Path: pc286!root" \
    "^posted-from-the-286"; do
    if ! grep -q -- "$want" posted; then
        echo "network: no \"$want\" in the article inews posted" >&2
        exit 1
    fi
done
# tinyirc at the terminal must keep the last two lines out of the part of
# the screen that scrolls, and give the whole screen back at the end.  It
# must drop the escape character from what bob says.  irc has the commands
# of the terminal's two connections last.  On the second, tinyirc must
# join both channels again, and still have the terminal after the ^Z.
for want in "$ESC\[1;22r" "$ESC\[0;0r" "<bob> \[2Jplain text" "\* bob waves"; do
    if ! grep -a -q -- "$want" "$serial"; then
        echo "network: no \"$want\" in what tinyirc wrote" >&2
        exit 1
    fi
done
n2=$(tail -1 irc | sed 's/ .*//')
for want in "JOIN #one" "JOIN #two" "PRIVMSG #two :.ACTION waves" "QUIT :"; do
    if ! grep -q "^$n2 $want" irc; then
        echo "network: tinyirc did not send \"$want\" after the connection was dropped" >&2
        exit 1
    fi
done
if [ "$(grep -c "^$n2 PRIVMSG #two :act$" irc)" != 2 ]; then
    echo "network: tinyirc did not send \"act\" twice, typed and brought back" >&2
    exit 1
fi
# What the user logged in from the host saw:
# - the login, which tcpd let through to telnetd;
# - comsat's notice that mail had come, with a bell after the address,
#   and the letter root sent, not the one before it;
# - talk's announcement, written to the terminal by the daemon;
# - what root typed.
for want in "tel-in vt100" "^is y" "guest  *ttyp0 .*(10.0.2.2)" \
    "New mail for guest@pc286.* has arrived" "^comsat-body" \
    "Message from Talk_Daemon@pc286" \
    "talk: connection requested by root@pc286" \
    "talk: respond with:  talk root@pc286" "Connection established" \
    "hello-from-root" "closing. Exiting"; do
    if ! grep -a -q -- "$want" "$out/telnet.txt"; then
        echo "network: no \"$want\" in what telnet showed" >&2
        exit 1
    fi
done
# comsat must show root's new letter, starting at the offset /bin/mail
# reported for it, and not the cron job's letter just before it.
if grep -a -q "Cron Daemon" "$out/telnet.txt"; then
    echo "network: comsat showed the cron job's letter, not root's new one" >&2
    exit 1
fi
python3 -I "$top/tools/fsck.py" network.img
echo "network: $n checks of the network's programs, the printers', mail and news, and rn, tinyirc, rlogin, biff and talk at terminals, one of them a telnet from the host"

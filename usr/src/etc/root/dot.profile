stty dec
case "$TERM" in
pccons)	# the 286's screens, whose Backspace sends BS
	echo 'erase ^H, kill ^U, intr ^C'
	stty erase \^H;;
*)	echo 'erase DEL, kill ^U, intr ^C';;
esac
PATH=/bin:/sbin:/usr/sbin:/etc:/usr/ucb:/usr/bin:/usr/new:/usr/local
export PATH
HOME=/root
export HOME
export TERM
umask 22
# 80286: hints for a new system, each shown until it is done.  Users
# that adduser makes have uids from 100 up; nobody's is 32767.
awk -F: '
$1 == "root" && $2 == "" { print "root has no password.  Use the passwd command to set one." }
$3 >= 100 && $3 < 32767 { users++ }
END {
	if (users == 0) {
		print "No user accounts yet.  Use the adduser command to add one for yourself."
		print "New users get tcsh, a shell with history, completion and arrow keys."
	}
}' /etc/master.passwd

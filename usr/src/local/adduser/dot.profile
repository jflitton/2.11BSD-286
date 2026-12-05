# A new user's .profile.  adduser copies it from /usr/skel.  The Bourne
# shell runs it at login.
stty dec
case "$TERM" in
pccons)	stty erase \^H;;	# the 286's screens, whose Backspace sends BS
esac
PATH=/bin:/usr/ucb:/usr/bin:/usr/games:/usr/local:/usr/new
export PATH
umask 22

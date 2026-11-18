# A new user's .login.  adduser copies it from /usr/skel.  The C shell
# runs it at login, after .cshrc.
stty dec
if ("$TERM" == pccons) stty erase ^H	# the 286's screens send BS

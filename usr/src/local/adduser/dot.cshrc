# A new user's .cshrc.  adduser copies it from /usr/skel.  Every C shell
# runs it.
umask 22
set path=(/bin /usr/ucb /usr/bin /usr/games /usr/local /usr/new)
if ($?prompt) then
	set history=30
	set filec
	set prompt="\!% "
	if ($?tcsh) set prompt="%n@%m:%~%% "
endif

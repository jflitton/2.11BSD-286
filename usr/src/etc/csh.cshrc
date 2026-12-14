# Read by every tcsh as it starts, before the user's own .cshrc.  The
# C shell does not read it.
#
# Keys for tcsh's line editor.  tcsh knows the arrow keys.  These give
# it Home, End and Delete as an xterm sends them, in its normal mode and
# in keypad mode, and as the console's screens send them, the VT220's
# way.  Insert, Page Up and Page Down only beep, where their escape
# sequences would beep and leave a ~ in the line.
if ($?prompt) then
	bindkey "\e[H" beginning-of-line
	bindkey "\eOH" beginning-of-line
	bindkey "\e[1~" beginning-of-line
	bindkey "\e[F" end-of-line
	bindkey "\eOF" end-of-line
	bindkey "\e[4~" end-of-line
	bindkey "\e[3~" delete-char
	bindkey "\e[2~" undefined-key
	bindkey "\e[5~" undefined-key
	bindkey "\e[6~" undefined-key
endif

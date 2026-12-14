#
# Builds adventure on the running system the way upstream's Makefile
# does (usr/src/games/adventure/Makefile).  The one difference: a.out
# is not compiled by this Makefile, because it is built with the rest
# of the system.  a.out reads the game's text from glorkz, saves its own
# memory image as advent, and appends the messages to that file.
# advent is then installed as /usr/games/adventure.  As root:
#
#	cd /usr/games/lib/adventure; make install
#
advent:	a.out glorkz
	rm -f advent
	echo y | ./a.out

install: advent
	install -c -s -m 755 advent /usr/games/adventure

clean:
	rm -f advent

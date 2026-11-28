#       Makefile        2.0 (2.11BSD) 2025/11/29

# Created by Stan Barber; Mon Apr  6 13:25:27 CDT 1987

# 80286: the pages that config.sh makes from the .dst files, with this
# system's paths, are kept here, and make does not make them again: a
# build on another machine (tools/build/sh.py) would change config.sh's
# paths to ones on that machine.  After changing a .dst file, run
# "make pages".  The pages are installed formatted, in new's manual
# directory, with nntpxmit's from ../xmit.
MANDIR	= /usr/new/man

# from here down should be constant
SHELL	= /bin/sh
MACROS	= -man
MANPAGES= nntpd.8c mkgrdates.8c getactive.1
CATPAGES= nntpd.0 mkgrdates.0 getactive.0 nntpxmit.0
EXTRACT	= ./config.sh

all: $(CATPAGES)
	@echo "Done"

pages:
	$(EXTRACT) nntpd.dst nntpd.8c
	$(EXTRACT) mkgrdates.dst mkgrdates.8c
	$(EXTRACT) getactive.dst getactive.1

nntpd.0: nntpd.8c
	/usr/man/manroff nntpd.8c > nntpd.0

mkgrdates.0: mkgrdates.8c
	/usr/man/manroff mkgrdates.8c > mkgrdates.0

getactive.0: getactive.1
	/usr/man/manroff getactive.1 > getactive.0

nntpxmit.0: ../xmit/nntpxmit.1
	/usr/man/manroff ../xmit/nntpxmit.1 > nntpxmit.0

install: $(CATPAGES)
	install -c -o root -g staff -m 444 nntpd.0 mkgrdates.0 $(MANDIR)/cat8
	install -c -o root -g staff -m 444 getactive.0 nntpxmit.0 $(MANDIR)/cat1

clean:
	-rm -f $(CATPAGES)

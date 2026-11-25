#
# Makefile				Makefile for the Pidentd daemon
#
# This program is in the public domain and may be used freely by anyone
# who wants to. 
#
# Update: 26 September 2024 - add idecrypt.0 to install target
#
# Last update: 13 December 1996 - 1.0 (2.11BSD)
#
# Please send bug fixes/bug reports to: Peter Eriksson <pen@lysator.liu.se>

BINDIR=/usr/sbin
EXECDIR=/usr/libexec
CONFDIR=/etc
MANDIR=/usr/man/cat8

# Global compile-time and link-time options
#
# Please note the the INCLUDE_CRYPT option needs a DES library. You can
# find a free one on ftp.lysator.liu.se in pub/libraries or on
# ftp.funet.fi in pub/crypt/libdes.
#
# GDEFS=-DINCLUDE_EXTENSIONS -DINCLUDE_PROXY -DINCLUDE_CRYPT \
#	-DSTRONG_LOG -DALLOW_FORMAT
#
# The second line above once ended in a \.  2.11BSD's make carries a
# line that ends in \ on past an empty line, so it took the GDEFS below
# as part of the comment too.

GDEFS=-DSTRONG_LOG -DDPATH_CONFIG='\"$(CONFDIR)/identd.conf\"' \
	-DPATH_DESKEY='\"$(CONFDIR)/identd.key\"'

# GLIBS=-lident -ldes
GLIBS=

CFLAGS=-O -DNO_KVM
LDFLAGS=-i

all: identd identconn identd.0 idecrypt.0

#
# End of system-type definitions --------------------------------------
#
identd: 
	@(cd src ; make CC="$(CC)" LDFLAGS="$(LDFLAGS)" LIBS="$(GLIBS)" CFLAGS="$(CFLAGS) $(GDEFS)" KSRC=2.11bsd identd)


identd.8: identd.man
	sed -e 's,xCONFDIRx,$(CONFDIR),g' $? > $@

identd.0: identd.8
	/usr/man/manroff identd.8 > identd.0

idecrypt.0: idecrypt.man
	/usr/man/manroff idecrypt.man > idecrypt.0

identconn: identconn.sh
	cat $? > $@

install: identd identd.0 idecrypt.0 identconn itest idecrypt
	install -c -o root -g staff -m 444 identd.0 $(MANDIR)/identd.0
	install -c -m 755 identd $(EXECDIR)/identd
	install -c -m 755 identconn $(BINDIR)/identconn
	install -c -o root -g staff -m 444 idecrypt.0  $(MANDIR)/idecrypt.0
	install -c -m 755 idecrypt $(BINDIR)/idecrypt
	install -c -o root -g kmem -m 2555 itest ${BINDIR}/itest

tests:
	(cd testdir ; make)

clean:
	-rm -f identd idecrypt itest identconn *.o *.0
	(cd src ; make clean)
	(cd testdir ; make clean)

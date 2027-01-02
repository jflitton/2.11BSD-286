# The other tools that building the system on the host needs,
# besides the system's compiler, assembler and linker
# (usr/src/lib/ccom/i286).  The host's C compiler builds them in
# obj/host.  tools/build/build.sh runs host.mk first.  host.mk needs GNU
# make.
#
# The tree's yacc and lex are built, so that the parsers and scanners in
# the system's programs are exactly what upstream's yacc and lex make of
# the grammars.  Whatever the host has under those names is not
# used.  Both are pre-ANSI C, and the compiler is told to accept them as
# they are.  The compiler keeps its built-in knowledge of the library
# functions.  On a machine where a function such as printf is called
# differently from other functions, a program that calls printf without
# declaring it depends on that knowledge.  index is the exception: lex
# has its own.  This yacc uses the larger of its two table sizes,
# because its items are twice as big where a pointer is twice the size
# of an int.  This yacc reads the tree's yaccpar.  This lex keeps a
# pointer or a number in a long, and reads the tree's ncform.  The tables
# this yacc and lex write are the same as the system's own yacc and lex
# write (tests/system).

TOP:=	$(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../..)
SRC=	$(TOP)/usr/src
H=	$(TOP)/obj/host
HOSTCC?=	cc
HOSTCFLAGS= -std=gnu89 -w -fno-strict-aliasing -fsigned-char \
	-Wno-return-mismatch -Wno-error=int-conversion
YSRC=	$(SRC)/usr.bin/yacc
LSRC=	$(SRC)/usr.bin/lex
TM=	$(SRC)/share/tmac
MDOC=	doc doc-ditroff doc-common doc-nroff doc-syms
HTMAC=	$(addprefix $(H)/tmac/tmac.,an an.new an6n an6t $(MDOC))

all:	$(H)/yacc $(H)/lex $(H)/nroff $(H)/eqn $(H)/zic $(HTMAC) \
	$(H)/term/tabtn300.tab $(H)/term/tabcrt.tab

$(H) $(H)/tmac $(H)/term:
	mkdir -p $@

$(H)/yacc: $(addprefix $(YSRC)/,y1.c y2.c y3.c y4.c dextern files yaccpar) \
		| $(H)
	@echo hostcc yacc
	@$(HOSTCC) $(HOSTCFLAGS) -Wno-error=implicit-function-declaration \
	    -Wno-error=implicit-int -DHUGE '-DPARSER="$(YSRC)/yaccpar"' \
	    -o $@ $(filter %.c,$^)

# yacc writes its output files, under fixed names, in the directory it
# runs in.  So it runs in a directory made for it.
$(H)/lex: $(addprefix $(LSRC)/,lmain.c sub1.c sub2.c header.c ldefs.c once.c \
		parser.y ncform nrform) $(H)/yacc
	@echo hostcc lex
	@rm -rf $(H)/lex.d && mkdir $(H)/lex.d && cd $(H)/lex.d && \
	    $(H)/yacc $(LSRC)/parser.y && mv y.tab.c ../lex.y.c && \
	    cd .. && rm -rf lex.d
	@$(HOSTCC) $(HOSTCFLAGS) -Wno-error=implicit-function-declaration \
	    -Wno-error=implicit-int -fno-builtin-index -Dunix -DINTPTR=long \
	    '-DNCFORM="$(LSRC)/ncform"' '-DNRFORM="$(LSRC)/nrform"' \
	    -I$(LSRC) -o $@ $(addprefix $(LSRC)/,lmain.c sub1.c sub2.c \
	    header.c) $(H)/lex.y.c

# nroff, which formats the manual exactly as the system's nroff would
# (tests/programs checks this).  It is the system's nroff, except that
# it looks for its macros in tmac/ and its printer tables in term/ of
# the directory it runs in.  It runs in its own directory, where tmac/
# and term/ are (tools/build/nroff.py).  The macros are the system's,
# except that they look for each other in tmac/ where the system's say
# /usr/share/tmac/.  mdoc's macros, which are the doc macros and the
# files they read, have their comments removed, as share/tmac's
# Makefile installs them (strip.sed).  The only printer table built is
# the line printer's.  The system also has that table as tabtn300 and
# tabcrt, and so does this build: phantasia's help is formatted with
# -Ttn300, and backgammon's rules with -Tcrt.  This nroff is linked with
# when.c, so the date a page says it was printed on is the one
# nroff.py gives it.  Its <sgtty.h> is tools/hostsgtty.h.  Two of its
# files define sjbuf, which -fcommon makes one variable, as on the system.
NR=	$(SRC)/usr.bin/roff
NROFF=	$(addprefix common_source/,ni.c nii.c n1.c n2.c n3.c n4.c n5.c) \
	nroff/n6.c $(addprefix common_source/,n7.c n8.c n9.c) nroff/n10.c \
	common_source/hytab.c nroff/ntab.c common_source/suftab.c
$(H)/nroff: $(addprefix $(NR)/,$(NROFF)) $(wildcard $(NR)/common_source/*.h) \
		$(TOP)/tools/build/when.c $(TOP)/tools/hostsgtty.h | $(H)
	@echo hostcc nroff
	@mkdir -p $(H)/nroff.h
	@cp $(TOP)/tools/hostsgtty.h $(H)/nroff.h/sgtty.h
	@$(HOSTCC) $(HOSTCFLAGS) -Wno-error=implicit-function-declaration \
	    -Wno-error=implicit-int -fcommon -DNROFF \
	    '-D_PATH_TMAC="tmac/"' '-D_PATH_TERMTAB="term/"' \
	    -I$(H)/nroff.h -I$(NR)/common_source -o $@ \
	    $(addprefix $(NR)/,$(NROFF)) $(TOP)/tools/build/when.c
$(filter-out $(addprefix %.,$(MDOC)),$(HTMAC)): $(H)/tmac/%: $(TM)/% | $(H)/tmac
	LC_ALL=C sed 's,/usr/share/tmac/,tmac/,' $< > $@
$(filter $(addprefix %.,$(MDOC)),$(HTMAC)): $(H)/tmac/tmac.%: $(TM)/% \
		$(TM)/strip.sed | $(H)/tmac
	LC_ALL=C sed -f $(TM)/strip.sed $< | \
	    LC_ALL=C sed 's,/usr/share/tmac/,tmac/,' > $@
NT=	$(NR)/nroff_term
$(H)/term/tabtn300.tab: $(NT)/tablpr.c $(NT)/mktab.c $(NR)/common_source/tw.h \
		| $(H)/term
	@$(HOSTCC) $(HOSTCFLAGS) -Wno-error=implicit-function-declaration \
	    -Wno-error=implicit-int -I$(NR)/common_source -o $(H)/mktablpr \
	    $(NT)/mktab.c $(NT)/tablpr.c
	$(H)/mktablpr > $@
$(H)/term/tabcrt.tab: $(H)/term/tabtn300.tab
	cp $< $@

# eqn, which man1's Makefile runs on eqn(1)'s page before nroff.  It is
# the system's eqn, with yacc's value type a long, the size of a pointer
# on the host (usr/src/usr.bin/eqn/e.h).  Its io.c defines getline and
# inline, which must not clash with the host's getline and inline.  Its
# own declarations of C library functions are used, not the compiler's.
ESRC=	$(SRC)/usr.bin/eqn
EQN=	diacrit.c eqnbox.c font.c fromto.c funny.c glob.c integral.c io.c \
	lex.c lookup.c mark.c matrix.c move.c over.c paren.c pile.c shift.c \
	size.c sqrt.c text.c
$(H)/eqn.d/e.c: $(ESRC)/e.y $(H)/yacc
	@rm -rf $(H)/eqn.d && mkdir $(H)/eqn.d && cd $(H)/eqn.d && \
	    $(H)/yacc -d $< && mv y.tab.c e.c && mv y.tab.h e.def
$(H)/eqn: $(H)/eqn.d/e.c $(addprefix $(ESRC)/,$(EQN) e.h)
	@echo hostcc eqn
	@$(HOSTCC) $(HOSTCFLAGS) -Wno-error=implicit-function-declaration \
	    -Wno-error=implicit-int -fno-builtin -DYYSTYPE=long \
	    -D_POSIX_C_SOURCE=200112L -Dinline=e_inline -I$(H)/eqn.d \
	    -I$(ESRC) -o $@ $(H)/eqn.d/e.c $(addprefix $(ESRC)/,$(EQN))

# zic, which makes the time zone files exactly as the system's own zic
# makes them (tests/programs).  The zone files' numbers are four bytes,
# high byte first, on any machine.  This zic is built for a 32-bit time_t
# (tools/hostzic.h), and it expects sums of times to wrap around.
ZI=	$(SRC)/share/zoneinfo
$(H)/zic: $(addprefix $(ZI)/,zic.c scheck.c ialloc.c) \
		$(TOP)/usr/include/tzfile.h $(TOP)/tools/hostzic.h | $(H)
	@echo hostcc zic
	@mkdir -p $(H)/include
	@cp $(TOP)/usr/include/tzfile.h $(H)/include
	@$(HOSTCC) $(HOSTCFLAGS) -Wno-error=implicit-function-declaration \
	    -Wno-error=implicit-int -fwrapv -include $(TOP)/tools/hostzic.h \
	    -I$(H)/include -o $@ $(filter %.c,$^)

.PHONY:	all

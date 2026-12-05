# The built-in rules of the system's make (usr/src/bin/make/files.c),
# for this machine's make.  tools/build/build.sh runs that make without
# its own built-in rules (make -r) and with this file in MAKEFILES.  So
# a Makefile that relies on a built-in rule gets the rule it gets on
# the system, and gets no rule that the system's make lacks.
.SUFFIXES:
.SUFFIXES: .out .a .o .c .f .y .l .s
YACC=yacc
YFLAGS=
LEX=lex
LFLAGS=
CC=cc
AS=as
CFLAGS=
FC=f77
FFLAGS=
LOADLIBES=

.c.a:
	$(CC) $(CFLAGS) -c $<
	ar r $@ $*.o
	rm -f $*.o

.c.o:
	$(CC) $(CFLAGS) -c $<

.s.o:
	$(AS) -o $@ $<

.y.o:
	$(YACC) $(YFLAGS) $<
	$(CC) $(CFLAGS) -c y.tab.c
	rm y.tab.c
	mv y.tab.o $@

.l.o:
	$(LEX) $(LFLAGS) $<
	$(CC) $(CFLAGS) -c lex.yy.c
	rm lex.yy.c
	mv lex.yy.o $@

.y.c:
	$(YACC) $(YFLAGS) $<
	mv y.tab.c $@

.l.c:
	$(LEX) $(LFLAGS) $<
	mv lex.yy.c $@

.s.out .c.out .o.out:
	$(CC) $(CFLAGS) $< $(LOADLIBES) -o $@

.y.out:
	$(YACC) $(YFLAGS) $<
	$(CC) $(CFLAGS) y.tab.c $(LOADLIBES) -ly -o $@
	rm y.tab.c

.l.out:
	$(LEX) $(LFLAGS) $<
	$(CC) $(CFLAGS) lex.yy.c $(LOADLIBES) -ll -o $@
	rm lex.yy.c

# The system's make runs one command at a time, and the Makefiles count
# on it: libc's compiles each file under one name for every model, then
# moves it.  build.sh's own make may run several directories of a
# Makefile at once (JOBS), but each make that a Makefile's command
# starts runs one command at a time, as on the system.
ifneq ($(MAKELEVEL),0)
.NOTPARALLEL:
endif

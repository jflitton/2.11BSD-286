# The C library for the 286 in the small, medium and large models,
# built on the machine where the system is built.  GNU make reads this
# file before Makefile, which is the system's own.  On the 286,
# upstream's Makefiles in .., in its subdirectories and in this
# directory build the same library (docs/build-internals.md).  This file
# builds it from the same files, with the same flags, in the same order.
#
# From the top of the repository, after `. tools/env.sh`:
#
#	make -C usr/src/lib/libc/i286
#
# builds obj/nlib/M/crt0.o and obj/nlib/M/libc.a for each model M.
# crt0.o is the start-up code that every program is linked with first,
# and libc.a is the library.  M is s for the small model, m for the
# medium and l for the large.  MODEL=s, MODEL=m or MODEL=l builds only
# that one.  This file needs GNU make.  It uses the system's own tools
# (TOOLS=native, below) unless TOOLS=cross selects the cross compiler.
# Then it builds obj/lib/M/crt0.o and libc.lib.
#
# In the medium model the code is far: each file's code is a segment
# of its own, and every function returns far.  The data is near, in one
# segment, as in the small model.  The C is the same for both models,
# compiled with -ms or -mm.  For the medium model the assembly is
# assembled with -DFAR (crt/DEFS.inc), and the system call stubs are
# generated for it.
#
# The large model has the medium model's code, and its data takes as
# many segments as it needs.  Every pointer is far, and DS holds
# whatever segment was used last (docs/memory-model.md).  The C is
# compiled with -ml, and the assembly is assembled with -DFARDATA as
# well.  Its malloc is gen/lmalloc.c, which gets segments from the
# system; the other models' malloc moves the break instead.  The large
# model also has the routines that compiled code calls for arithmetic
# on __huge pointers (crt/pia.s).  Only the cross compiler has __huge.
#
# Each variable that a file defines without a value gets common storage
# (tools/commonize.py), as for programs (tools/cc).
#
# With TOOLS=native the library is built by the system's own tools,
# compiled for this machine.  The system's compiler compiles the C
# (tools/ncc -O, ../../cpp/i286, ../../ccom/i286 and ../../c2/i286),
# and the system's assembler (../../../bin/as/i286) assembles the same
# assembly source.  The output goes to obj/nlib/M: crt0.o and libc.a.
# These are objects in the system's own format (a.out.h), in an
# archive of the system's kind with ranlib's table (tools/ar.py).
# tools/cc -ccom has the system's linker link programs with it.  That
# compiler gives such variables common storage itself.  The library is
# rebuilt whenever any of the tools is.  It includes alloca
# (gen/alloca.s), which the cross compiler has inline and which its
# library lacks.
#
# The library holds the tree's portable C, as ../Makefile and the
# Makefiles of its subdirectories list it, with this directory in place
# of ../pdp:
#
#	csu	start-up code
#	sys	the system call stubs, generated from sys/syscalls.tab by
#		sys/mkstubs.c, and the calls that need more than a stub
#	gen	setjmp and longjmp; the floating-point routines that the
#		PDP-11 has in assembly; of its string routines, index,
#		strcmp, strcpy, strlen and strncmp; and memchr and
#		memcpy.  The PDP-11's other assembly (bcopy and the like)
#		is replaced by the C in ../gen that it stood in for.
#	net	byte order
#	crt	the routines that compiled code calls for long arithmetic
#
# Left out: gen/fakcu.c, an empty _cleanup for exit() to call in a
# program without stdio.  It relies on the order of the PDP-11's
# library, which ld reads once.  Here the linker took it in place of
# stdio's _cleanup, so stdio output was not flushed at exit.  Every
# program gets stdio's _cleanup.
#
# Left out: stdio/fpfcom.c, printf's floating-point code for a program
# that uses no floating point.  On the PDP-11 ld takes it unless the
# compiler's mark of a program with floating point, fltused, pulls in
# stdio/pfcom.c.  This compiler makes no such mark, so every program
# that formats gets the real pfcom.c.
#
# nlist is gen/nlist.c unchanged, with gen/nsym.c here in place of
# ../pdp/gen/nsym.c.  nlist reads this system's object format, which
# the headers describe (sys/exec.h, a.out.h).
#
# The small model's library has the profiling monitor, mon.c and
# mcount.s.  A program linked with mcrt0.o for profiling uses it (csu,
# ../Makefile's DFLMON).  Only the system's Makefiles build mcrt0.o and
# the profiling library, libc_p.a: nothing is profiled on the build
# machine.
#
# Left out: gmon, gprof's profiling, which upstream does not build
# either; and the PDP-11's compat-2.9.

TOP:=	$(abspath ../../../../..)
# Which tools build the library: the system's own compiler, assembler
# and linker, compiled for this machine (TOOLS=native), or the cross
# compiler's (TOOLS=cross).  CCOM is set for native.  Do not set it on
# the command line.
TOOLS?=	native
ifeq ($(filter native cross,$(TOOLS)),)
$(error TOOLS is native or cross)
endif
override CCOM:=	$(if $(filter native,$(TOOLS)),1)
LIBC:=	$(TOP)/usr/src/lib/libc
MD:=	$(LIBC)/i286

ifeq ($(MODEL),)

all clean:
	@$(MAKE) --no-print-directory MODEL=s $@
	@$(MAKE) --no-print-directory MODEL=m $@
	@$(MAKE) --no-print-directory MODEL=l $@

.PHONY:	all clean

else

ifeq ($(filter $(MODEL),s m l),)
$(error MODEL is s, m or l)
endif
# The flags that tell the assembly the model (crt/DEFS.inc).
FAR=	$(if $(filter m l,$(MODEL)),-DFAR) $(if $(filter l,$(MODEL)),-DFARDATA)

O=	$(TOP)/obj/$(if $(CCOM),nlib,lib)/$(MODEL)
OBJ=	$(O)/obj

ifeq ($(CCOM),)
CC=	$(TOP)/tools/cc286
# Warnings turned off.  131: a call to a function with no prototype.
# 107: a function that returns no value.  The tree's C is full of both.
# 121: a name after #endif.
CFLAGS=	-m$(MODEL) -I$(TOP)/usr/include -wcd=131 -wcd=107 -wcd=121
else
CC=	$(TOP)/tools/ncc
CFLAGS=	-O -m$(MODEL) -I$(TOP)/usr/include
NCC:=	$(TOP)/tools/ncc $(addprefix $(TOP)/obj/host/ccom/,cpp c0 c1 c2 as)
endif
ifeq ($(CCOM),)
AS=	nasm -f obj -I$(MD)/crt/ $(FAR)
SAS=	nasm -f obj
LIBC_A=	$(O)/libc.lib
else
AS=	$(TOP)/obj/host/ccom/as -m$(MODEL) -I$(MD)/crt $(FAR)
SAS=	$(TOP)/obj/host/ccom/as -m$(MODEL)
LIBC_A=	$(O)/libc.a
endif

GEN=	abort alarm atoi atol calloc closedir crypt ctime ctype_ daemon \
	devname disklabel err execvp fstab gcvt getenv getgrent \
	getgrgid getgrnam getlogin getgrouplist gethostname getpagesize \
	getpass getpwent getloadavg getmntinfo getttyent getttynam \
	getusershell getwd initgroups isatty isctype malloc mktemp ndbm \
	nlist opendir perror popen psignal qsort random readdir regex scandir \
	seekdir setmode sethostname setenv siglist signal siginterrupt \
	sigsetops sleep strcasecmp strftime swab sysctl syslog system \
	swapdevname syserrlst telldir time timezone ttyname ttyslot ualarm \
	usleep valloc strdup uname wait wait3 waitpid
# what ../pdp/gen has in assembly but this directory's gen does not
GENC=	abs bcmp bcopy bzero fabs ffs frexp insque remque rindex strcat \
	strncat strncpy
# and what ../pdp/gen has in C
PDPGEN=	atof ecvt setjmperr
STDIO=	clrerr exit fclose fdopen findfp fflush fopen fprintf fpurge fread \
	freopen fseek ftell fwrite fscanf fvwrite getc getchar getw makebuf \
	rget fputc printf putc putchar putw rewind scanf setbuf setbuffer \
	setvbuf snprintf sscanf stdio tmpfile tmpnam tempnam sprintf ungetc \
	vfprintf vfscanf vprintf vscanf vsnprintf vsprintf wbuf flags \
	refill wsetup pfcom acvt puts fputs fgetc fgets gets fgetln
STDLIB=	getopt getsubopt strtol strtoul imaxabs imaxdiv lconv localeconv \
	setlocale strtomax strtod
STRING=	strcspn strpbrk strerror strsep strspn strstr strtok
COMPAT41= ftime gtty nice pause rand stty times utime
COMPAT43= creat gethostid sethostid sigcompat setregid setreuid setrgid \
	setruid
# ../pdp/gen's index and rindex also define strchr and strrchr; ours don't
COMPAT5= memccpy memcmp memset strchr strrchr
INET=	inet_addr inet_network inet_netof inet_ntoa inet_lnaof inet_maddr
NET=	getnbyaddr getnbyname getnent getpent getpname getproto getsbyname \
	getsbyport getsent herror rcmd res_comp res_debug res_init \
	res_mkquery res_query res_send rexec ruserpass
NAMED=	gethnamadr sethostent
NS=	ns_addr ns_ntoa
MDSYS=	brk execl execle execv iovec setlogin sigaction sigaltstack
MDGENC=	nsym
MDSYSS=	sigtramp
MDGEN=	ldexp modf setjmp index memchr memcpy strcmp strcpy strlen strncmp \
	$(if $(CCOM),alloca)
MDCSUC=	$(if $(filter s,$(MODEL)),mon)
MDCSU=	$(if $(filter s,$(MODEL)),mcount)
MDNET=	htons
CRT=	i4m i4d chp $(if $(filter l,$(MODEL)),pia)

COBJS=	$(GEN) $(GENC) $(PDPGEN) $(STDIO) $(STDLIB) $(STRING) $(COMPAT41) \
	$(COMPAT43) $(COMPAT5) $(INET) $(NET) $(NAMED) $(NS) $(MDSYS) \
	$(MDGENC) $(MDCSUC)
SOBJS=	$(MDSYSS) $(MDGEN) $(MDNET) $(CRT) $(MDCSU)
OBJS=	$(addprefix $(OBJ)/,$(addsuffix .o,$(COBJS) $(SOBJS)))

all:	$(O)/crt0.o $(LIBC_A)

$(OBJ) $(OBJ)/sys:
	mkdir -p $@

# Every object is rebuilt when any header changes.  Crude, but never
# wrong.
HDRS:=	$(wildcard $(TOP)/usr/include/*.h $(TOP)/usr/src/sys/h/*.h \
	$(TOP)/usr/src/sys/i286/*.h $(LIBC)/stdio/*.h) $(NCC)

define compile
	@echo cc $(notdir $<)
	@cd $(OBJ) && { $(CC) $(CFLAGS) $(1) -o $*.o $< > $*.log 2>&1; r=$$?; \
	    cat $*.log; \
	    if [ $$r != 0 ] || grep -q 'Error!' $*.log; \
	    then rm -f $*.o; exit 1; fi; }
	$(if $(CCOM),,@python3 -I $(TOP)/tools/commonize.py $(OBJ)/$*.o)
endef

# the large model's own file: lmalloc.c in place of malloc.c
ifeq ($(MODEL),l)
$(OBJ)/%.o: $(MD)/gen/l%.c $(HDRS) | $(OBJ)
	$(call compile)
endif
$(OBJ)/%.o: $(LIBC)/gen/%.c $(HDRS) | $(OBJ)
	$(call compile)
# this directory's gen before ../pdp/gen, which has a nsym.c too
$(OBJ)/%.o: $(MD)/gen/%.c $(HDRS) | $(OBJ)
	$(call compile)
$(OBJ)/%.o: $(LIBC)/pdp/gen/%.c $(HDRS) | $(OBJ)
	$(call compile)
$(OBJ)/%.o: $(LIBC)/stdio/%.c $(HDRS) | $(OBJ)
	$(call compile,-I$(LIBC)/stdio)
$(OBJ)/%.o: $(LIBC)/stdlib/%.c $(HDRS) | $(OBJ)
	$(call compile)
$(OBJ)/%.o: $(LIBC)/string/%.c $(HDRS) | $(OBJ)
	$(call compile)
$(OBJ)/%.o: $(LIBC)/compat-4.1/%.c $(HDRS) | $(OBJ)
	$(call compile)
$(OBJ)/%.o: $(LIBC)/compat-43/%.c $(HDRS) | $(OBJ)
	$(call compile)
$(OBJ)/%.o: $(LIBC)/compat-sys5/%.c $(HDRS) | $(OBJ)
	$(call compile)
$(OBJ)/%.o: $(LIBC)/inet/%.c $(HDRS) | $(OBJ)
	$(call compile)
$(OBJ)/%.o: $(LIBC)/net/%.c $(HDRS) | $(OBJ)
	$(call compile)
$(OBJ)/%.o: $(LIBC)/net/named/%.c $(HDRS) | $(OBJ)
	$(call compile)
$(OBJ)/%.o: $(LIBC)/ns/%.c $(HDRS) | $(OBJ)
	$(call compile)
$(OBJ)/%.o: $(MD)/sys/%.c $(HDRS) | $(OBJ)
	$(call compile)
$(OBJ)/%.o: $(MD)/csu/%.c $(HDRS) | $(OBJ)
	$(call compile)

$(OBJ)/%.o: $(MD)/sys/%.s $(MD)/crt/DEFS.inc $(NCC) | $(OBJ)
	@echo as $(notdir $<)
	@$(AS) -o $@ $<
# An explicit rule for each.  ../gen and ../compat-sys5 have C files of
# the same names, which a pattern rule above would choose instead.
$(addprefix $(OBJ)/,$(addsuffix .o,$(MDGEN))): $(OBJ)/%.o: $(MD)/gen/%.s \
	    $(MD)/crt/DEFS.inc $(NCC) | $(OBJ)
	@echo as $(notdir $<)
	@$(AS) -o $@ $<
$(OBJ)/%.o: $(MD)/net/%.s $(MD)/crt/DEFS.inc $(NCC) | $(OBJ)
	@echo as $(notdir $<)
	@$(AS) -o $@ $<
$(OBJ)/%.o: $(MD)/crt/%.s $(MD)/crt/DEFS.inc $(NCC) | $(OBJ)
	@echo as $(notdir $<)
	@$(AS) -o $@ $<
$(OBJ)/%.o: $(MD)/csu/%.s $(MD)/crt/DEFS.inc $(NCC) | $(OBJ)
	@echo as $(notdir $<)
	@$(AS) -o $@ $<

$(O)/crt0.o: $(MD)/csu/crt0.s $(MD)/crt/DEFS.inc $(NCC) | $(OBJ)
	$(AS) -o $@ $<

# The system call stubs, one file each, so that a program gets only the
# calls it makes.  Each is checked against the kernel's table of calls.
# sys/mkstubs.c writes them.  Here it is compiled for this machine, as
# the system compiles it for itself when it builds its library
# (tools/srcmk.py).  STUBS lists their names, with the error path
# (cerror) among them, in the order the library holds them.
HOSTCC=	cc
HOSTCFLAGS= -std=gnu89 -w
MKSTUBS= $(TOP)/obj/host/mkstubs
STUBS:=	$(shell { echo cerror; awk '$$1 !~ /^\#/ && NF { sub(/=.*/, "", $$1); \
	print $$1 }' $(MD)/sys/syscalls.tab; } | LC_ALL=C sort)
STUBOBJS= $(addprefix $(OBJ)/sys/,$(addsuffix .o,$(STUBS)))

$(MKSTUBS): $(MD)/sys/mkstubs.c
	@mkdir -p $(@D)
	$(HOSTCC) $(HOSTCFLAGS) -o $@ $<

$(OBJ)/sys/made: $(MD)/sys/syscalls.tab $(MKSTUBS) \
		$(TOP)/usr/include/syscall.h $(TOP)/usr/src/sys/sys/init_sysent.c \
		$(NCC) | $(OBJ)/sys
	rm -f $(OBJ)/sys/*.s $(OBJ)/sys/*.o
	$(MKSTUBS) -m $(MODEL) -k $(TOP)/usr/src/sys/sys/init_sysent.c \
	    -d $(OBJ)/sys $(MD)/sys/syscalls.tab $(TOP)/usr/include/syscall.h
	cd $(OBJ)/sys && for f in $(STUBS); do \
	    $(SAS) -o $$f.o $$f.s || exit 1; done
	touch $@

$(O)/libc.lib: $(OBJS) $(OBJ)/sys/made $(MD)/GNUmakefile
	@echo wlib libc.lib
	@rm -f $@ $(OBJ)/libc.rsp
	@for f in $(OBJS) $(STUBOBJS); do echo "+$$f"; done > $(OBJ)/libc.rsp
	@wlib -q -n -b $@ @$(OBJ)/libc.rsp

# The library's order is the system's (../Makefile).  lorder lists the
# objects' dependencies and tsort puts them in order.  Then exit.o goes
# after findfp.o and vfprintf.o after pfcom.o, where "ar ma" moves them
# on the system.  The objects get the same names as there, in a
# directory of their own, tmp.  lorder is tools/lorder.py, and tsort is
# the tree's, compiled for this machine.
TSORT=	$(TOP)/obj/host/tsort

$(TSORT): $(TOP)/usr/src/usr.bin/tsort.c
	@mkdir -p $(@D)
	$(HOSTCC) $(HOSTCFLAGS) -o $@ $<

$(O)/libc.a: $(OBJS) $(OBJ)/sys/made $(MD)/GNUmakefile $(TOP)/tools/ar.py \
		$(TOP)/tools/lorder.py $(TSORT)
	@echo ar libc.a
	@rm -f $@ $(O)/libc.lib
	@rm -rf $(OBJ)/tmp && mkdir $(OBJ)/tmp && \
	    ln -s $(OBJS) $(STUBOBJS) $(OBJ)/tmp
	@cd $(OBJ)/tmp && python3 -I $(TOP)/tools/lorder.py *.o | \
	    $(TSORT) 2>/dev/null | awk '$$0 == "exit.o" || \
	    $$0 == "vfprintf.o" { next } { print } \
	    $$0 == "findfp.o" { print "exit.o" } \
	    $$0 == "pfcom.o" { print "vfprintf.o" }' > $(O)/libc.order
	@cd $(OBJ)/tmp && python3 -I $(TOP)/tools/ar.py $@ $$(cat $(O)/libc.order)
	@rm -rf $(OBJ)/tmp

# What tools/srcmk.py writes the system's own Makefile for this model's
# library from: its objects, in their order in the library, and the
# stubs that follow them.
table:
	@echo OBJS $(COBJS) $(SOBJS)
	@echo STUBS $(STUBS)

clean:
	rm -rf $(O)

endif

# Builds this directory's kernel on the machine where the system is
# built.  config copied this file here as GNUmakefile (from
# ../conf/Make.host).  GNU make reads it in preference to the system's
# Makefile, which config wrote beside it.  From the top of the
# repository, after `. tools/env.sh`:
#
#	make -C usr/src/sys/PC
#
# builds obj/nPC/unix, the kernel, and obj/nPC/unix.img, a diskette
# that boots it.  It uses the system's own compiler, assembler and
# linker, built to run on this machine (tools/ncc, docs/toolchain.md),
# and none of the cross compiler's tools.  All output goes in obj/nPC,
# which is named after this directory.
#
#	make -C usr/src/sys/PC TOOLS=cross
#
# builds the same in obj/PC with the cross compiler, Open Watcom, and
# NASM.
#
# The options, the objects and their link order come from the Makefile.
# First, config is run again in obj on the current files in ../conf.
# Its output must match what this directory holds.  So when the
# machine's file in ../conf has changed, run config.

TOP:=	$(abspath ../../../..)
MACHINE:= $(notdir $(CURDIR))
# Which tools build the kernel: the system's own compiler, assembler and
# linker, built for this machine (TOOLS=native), or the cross compiler's
# (TOOLS=cross).  CCOM is set for native.  It follows TOOLS and is not
# to be set by hand.
TOOLS?=	native
ifeq ($(filter native cross,$(TOOLS)),)
$(error TOOLS is native or cross)
endif
override CCOM:=	$(if $(filter native,$(TOOLS)),1)
SYS:=	$(TOP)/usr/src/sys
ifdef CCOM
O=	$(TOP)/obj/n$(MACHINE)
else
O=	$(TOP)/obj/$(MACHINE)
endif
H=	$(SYS)/h
M=	$(SYS)/i286
A=	$(SYS)/i286at
S=	$(SYS)/sys
N=	$(SYS)/net
I=	$(SYS)/netinet
E=	$(SYS)/i286if
C=	$(CURDIR)
CRT=	$(TOP)/usr/src/lib/libc/i286/crt

all:	$(O)/unix.img

# Read macros from the Makefile that config wrote: OPTS, and KERNOBJ,
# the objects in link order.  NETOBJ are the network's objects.  The
# awk script joins a macro's continued lines, and eval expands the
# macros it refers to.
macro=	$(shell awk '/^$(1)=/ { p = 1; sub(/^$(1)=/, "") } \
	    p { l = $$0; sub(/\\$$/, "", l); printf "%s ", l } \
	    p && !/\\$$/ { exit }' Makefile)
$(foreach m,OPTS CONF BASE NETOBJ KERNOBJ,$(eval $(m):= $(strip $(call macro,$(m)))))

CONFFILES:= $(wildcard $(SYS)/conf/config $(SYS)/conf/$(MACHINE) \
	$(SYS)/conf/Make.* $(SYS)/conf/param.c)
$(O)/config/made: $(CONFFILES) $(wildcard *) $(H)/localopts.h
	@rm -rf $(O)/config
	@mkdir -p $(O)/config/conf $(O)/config/h
	@cp $(CONFFILES) $(O)/config/conf
	@cd $(O)/config/conf && sh config $(MACHINE) > /dev/null
	@cd $(O)/config/$(MACHINE) && for f in *; do \
	    cmp -s $$f $(C)/$$f || { echo "$(MACHINE)/$$f is not what" \
	    "config writes from ../conf/$(MACHINE): run config"; exit 1; }; \
	done
	@cmp -s $(O)/config/h/localopts.h $(H)/localopts.h || { \
	    echo "h/localopts.h is not what config writes: run config"; \
	    exit 1; }
	@touch $@

DEFS=	-DKERNEL $(OPTS) -I$(C) -I$(H) -I$(SYS) -I$(TOP)/usr/include
# Warnings turned off: 131 and 107 are calls to functions with no
# prototype, and functions that return no value.  The tree's C is full
# of both.  121 is a name after #endif.
CFLAGS=	-mm $(DEFS) -wcd=131 -wcd=107 -wcd=121
CC=	$(TOP)/tools/cc286
AS=	nasm -f obj -DFAR -I$(M)/ -I$(CRT)/

# The network code has its own data segment, NET_GROUP, and runs on the
# kernel's stacks (docs/network.md).  -nd names its data segment, and
# -zu tells the compiler that SS is not that segment.
NETFLAGS= -DSUPERVISOR -zu -nd=NET

VPATH=	$(M):$(A):$(S):$(N):$(I):$(E):$(C):$(CRT)

# With the cross compiler (below), a truncated pointer or a mismatched
# argument is an error here, though the compiler only warns.  With far
# pointers in the kernel, either one makes a wild store.  The system's
# own compiler's warnings are only printed.
# Every object is rebuilt when any header changes.  That is crude, but
# never wrong.
HDRS:=	$(wildcard $(H)/*.h $(M)/*.h $(A)/*.h $(C)/*.h $(N)/*.h $(I)/*.h $(E)/*.h)

ifdef CCOM
# The system's own tools.  The network's data goes in NET_GROUP, as with
# the cross compiler's -nd and -zu.  Here -nd=NET does both jobs.
HOST=	$(TOP)/obj/host/ccom
NCFLAGS= -k -O -mm $(DEFS)
$(addprefix $(O)/,$(NETOBJ)): NCFLAGS += -DSUPERVISOR -nd=NET

# The compiler's messages for each file go in NAME.log, as with the
# cross compiler.  netcheck reads the network files' logs and counts the
# "pointer into SS made near" warnings.  Those warnings are not shown.
$(O)/%.o: %.c $(HDRS) $(HOST)/cpp $(HOST)/c0 $(HOST)/c1 $(HOST)/c2 \
		$(HOST)/as | $(O)/config/made
	@echo cc $*.c
	@$(TOP)/tools/ncc $(NCFLAGS) -o $@ $< > $(O)/$*.log 2>&1 || \
	    { cat $(O)/$*.log; rm -f $@; exit 1; }
	@grep -v 'pointer into SS made near' $(O)/$*.log || true

$(O)/%.o: %.s $(M)/mch_defs.inc $(HOST)/as | $(O)/config/made
	@echo as $*.s
	@$(HOST)/as -mm -DFAR -I$(M)/ -I$(CRT)/ -o $@ $<

$(O)/vers.o: $(O)/vers.c
	@cd $(O) && $(TOP)/tools/ncc $(NCFLAGS) -o vers.o vers.c

# The kernel's segments use GDT selectors from slot 16 on
# (docs/boot.md).  Its stacks are in its data segment (uslot, param.c).
# netcheck runs as in the cross build (below), and the kernel is removed
# if it fails.
$(O)/unix: $(addprefix $(O)/,$(KERNOBJ)) $(HOST)/ld $(TOP)/tools/netcheck.py
	@echo ld unix
	@cd $(O) && $(HOST)/ld -mm -gdt 16 -stack 0 -M -o unix $(KERNOBJ) \
	    > unix.map || { rm -f unix; exit 1; }
	@echo netcheck
	@cd $(O) && python3 -I $(TOP)/tools/netcheck.py --net $(NETOBJ) \
	    --kernel $(filter-out $(NETOBJ),$(KERNOBJ)) || { rm -f unix; exit 1; }

$(HOST)/cpp $(HOST)/c0 $(HOST)/c1 $(HOST)/c2 $(HOST)/as $(HOST)/ld:
	$(MAKE) -C $(TOP)/usr/src/lib/ccom/i286 host
else
$(addprefix $(O)/,$(NETOBJ)): CFLAGS += $(NETFLAGS)

$(O)/%.o: %.c $(HDRS) | $(O)/config/made
	@echo cc $*.c
	@cd $(O) && { $(CC) $(CFLAGS) -o $*.o $(abspath $<) > $*.log 2>&1; r=$$?; \
	    cat $*.log; \
	    if [ $$r != 0 ] || grep -q 'Error!\|W112\|W102' $*.log; \
	    then rm -f $*.o; exit 1; fi; }

$(O)/%.o: %.s $(M)/mch_defs.inc | $(O)/config/made
	@echo as $*.s
	@$(AS) -o $@ $<

$(O)/vers.o: $(O)/vers.c
	@cd $(O) && $(CC) $(CFLAGS) -o vers.o vers.c
endif

# Pass newvers.sh the day in DATE.  Otherwise it parses what date
# prints, and this machine's date does not always print what the
# system's does.  The day is the one the kernel's sources last changed
# in git, or today if git cannot say: so a kernel built again from the
# same sources is the same, and the system's packages have no new
# kernel when it has not changed (docs/pkg.md).  i286stand is left out:
# it has the boot programs and the install diskette's scripts, and a
# change to one of those is no new kernel.  newvers.sh writes
# vers.c in a directory of its own, and that file replaces the one in
# $(O) only if it differs.  So the kernel is linked again only when
# something has changed, and builds running at the same time do not
# write the same file.
$(O)/vers.c: FRC | $(O)/config/made
	@cd $(O) && d=vers.$$$$ && mkdir $$d && \
	    (cd $$d && \
	    DATE=$${DATE:-$$(git -C $(TOP) log -1 --format=%cs -- usr/src/sys \
		':!usr/src/sys/i286stand' 2>/dev/null)} && \
	    DATE=$${DATE:-$$(date +%Y-%m-%d)} sh $(SYS)/conf/newvers.sh) && \
	    { cmp -s $$d/vers.c vers.c || mv $$d/vers.c vers.c; } && \
	    rm -rf $$d

comma:=	,
empty:=
space:=	$(empty) $(empty)

# netcheck finds calls and references between the kernel and the network
# code that do not go through KScall and SKcall (docs/network.md).
#
# Linker message 1014 says there is no stack segment.  That is expected:
# the stacks are in the kernel's data (uslot, param.c).  The linker
# would still count 4K of stack against the data segment's 64K, so it is
# given a stack of 2 bytes.  Message 1172 says that is under 512.  Both
# messages are turned off.  Message 1027 is a variable defined in two
# files.  A header that declares a variable without "extern" causes it
# in every file that includes the header.  The linker keeps the first
# definition and goes on, but here it is treated as an error.
ifndef CCOM
$(O)/unix: $(addprefix $(O)/,$(KERNOBJ))
	@cd $(O) && { wlink op q format os2 name unix.ne disable 1014,1172 \
	    op nodefaultlibs,stack=2,map=unix.map \
	    file $(subst $(space),$(comma),$(KERNOBJ)) > unix.log 2>&1; r=$$?; \
	    cat unix.log; \
	    if [ $$r != 0 ] || grep -q 'W1027' unix.log; \
	    then rm -f unix.ne; exit 1; fi; }
	@echo netcheck
	@cd $(O) && python3 -I $(TOP)/tools/netcheck.py --net $(NETOBJ) \
	    --kernel $(filter-out $(NETOBJ),$(KERNOBJ))
	cd $(O) && python3 -I $(TOP)/tools/ne2aout.py --model m --gdt 16 \
	    --map unix.map unix.ne unix
endif

ifdef CCOM
$(O)/fdboot.bin: $(SYS)/i286stand/fdboot.s $(HOST)/as | $(O)/config/made
	$(HOST)/as -b -o $@ $<
else
$(O)/fdboot.bin: $(SYS)/i286stand/fdboot.s | $(O)/config/made
	nasm -f bin -o $@ $<
endif

# The kernel's near data is one segment of 64K at most, and ld fails if
# it grows past that.  Say how much is left, so that it is seen coming.
# The kernel as shipped (PC, without QUOTA) must leave ROOM bytes: the
# 670 that QUOTA takes, and some over.  With less the build fails here,
# which is sooner than a kernel with QUOTA failing to link.
ROOM:=	$(if $(filter PC,$(MACHINE)),$(if $(findstring -DQUOTA,$(OPTS)),,1024))
$(O)/unix.img: $(O)/unix $(O)/fdboot.bin
	@cd $(O) && python3 -I $(TOP)/tools/dsfree.py unix $(ROOM)
	python3 -I $(TOP)/tools/mkfd.py $(O)/fdboot.bin $(O)/unix $@

# List the objects, so tests/self can compare them with the system's
# own make.
table:
	@echo OBJS $(KERNOBJ)

clean:
	rm -rf $(O)

FRC:

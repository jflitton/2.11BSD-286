# The programs that load the kernel.
#
# From the top of the repository, after `. tools/env.sh`:
#
#	make -C usr/src/sys/i286stand
#
# makes these in obj/nstand:
#
#	fdboot.bin	the boot sector of a diskette with no file system.
#			It holds a table of where on the diskette the
#			kernel is (tools/mkfd.py).
#	mbr.bin		the first sector of a hard disk shared between
#			systems
#	hdboot.bin	the first sector of the system's part of a hard
#			disk.  It loads /boot.
#	flboot.bin	the first sector of a diskette with a file
#			system.  It loads /boot.
#	boot		the file /boot, which loads the kernel
#	memtest		the file /memtest, which /boot loads to test the
#			memory
#
#	make -C usr/src/sys/i286stand TOOLS=cross
#
# makes them in obj/stand with the cross compiler and NASM.  Without
# TOOLS=cross they are made in obj/nstand with the system's own
# compiler, assembler and linker, built to run on this host (tools/ncc,
# docs/toolchain.md).  That build uses nothing from the cross compiler
# or NASM.
#
# tools/mkdisk.py puts mbr.bin and hdboot.bin on a disk image.
# docs/boot.md explains how they work.  GNU make reads this file before
# the Makefile.  The Makefile is the system's own, and makes the same
# programs on the system itself.

TOP:=	$(abspath ../../../..)
# Which tools to build with: the system's own compiler, assembler and
# linker, built to run on this host (TOOLS=native), or the cross
# compiler's tools (TOOLS=cross).  CCOM is set for native.  A CCOM given
# on the command line is ignored.
TOOLS?=	native
ifeq ($(filter native cross,$(TOOLS)),)
$(error TOOLS is native or cross)
endif
override CCOM:=	$(if $(filter native,$(TOOLS)),1)
SYS:=	$(TOP)/usr/src/sys
ifdef CCOM
O=	$(TOP)/obj/nstand
else
O=	$(TOP)/obj/stand
endif
CRT=	$(TOP)/usr/src/lib/libc/i286/crt
CC=	$(TOP)/tools/cc286
# Warnings turned off: 131 and 107, calls to functions with no
# prototype and functions that return no value; 121, a name after
# #endif.
CFLAGS=	-ms -I$(TOP)/usr/include -wcd=131 -wcd=107 -wcd=121
HDRS:=	$(wildcard $(SYS)/h/*.h $(SYS)/i286/*.h $(SYS)/i286at/*.h)

# The most memory /boot may take, counting the memory its file does not
# hold.  /boot is loaded at 4K, and its stack is at the top of the first
# 64K (srt0.s).
BOOTMAX=0xE000

VPATH=	$(CRT)

all:	$(O) $(O)/fdboot.bin $(O)/mbr.bin $(O)/hdboot.bin $(O)/flboot.bin \
	$(O)/boot $(O)/memtest

$(O):
	mkdir -p $(O)

ifdef CCOM
# as -b writes only the bytes, with no header, as nasm -f bin does.
# ld -b writes /boot's code and data as one segment and nothing else,
# as wlink's "DOS .COM" format does.
HOST=	$(TOP)/obj/host/ccom

$(O)/%.bin: %.s $(HOST)/as
	@echo as $*.s
	@$(HOST)/as -b -o $@ $<

$(O)/%.o: %.s $(HOST)/as
	@echo as $*.s
	@$(HOST)/as -ms -I$(CRT)/ -o $@ $<

$(O)/boot.o: boot.c $(HDRS) $(HOST)/cpp $(HOST)/c0 $(HOST)/c1 $(HOST)/c2 \
		$(HOST)/as
	@echo cc boot.c
	@$(TOP)/tools/ncc -O -ms -o $@ $<

# srt0.o first: the program starts at its first byte.
$(O)/boot: $(addprefix $(O)/,srt0.o boot.o i4m.o i4d.o) $(HOST)/ld
	@echo ld boot
	@cd $(O) && $(HOST)/ld -b -M -o boot srt0.o boot.o i4m.o i4d.o \
	    > boot.map || { rm -f boot; exit 1; }
	@python3 -c 'import re, sys; \
	    n = int(re.search(r"image: (\d+) bytes", open(sys.argv[1]).read()).group(1)); \
	    sys.exit("boot: %d bytes in memory; the limit is %d" % (n, $(BOOTMAX)) if n > $(BOOTMAX) else 0)' \
	    $(O)/boot.map || { rm -f $@; exit 1; }

# memtest's segments are GDT slots 1 and 2 (memtest.s).
$(O)/memtest: $(O)/memtest.o $(HOST)/ld
	@echo ld memtest
	@cd $(O) && $(HOST)/ld -ms -gdt 1 -stack 0 -o memtest memtest.o

$(HOST)/cpp $(HOST)/c0 $(HOST)/c1 $(HOST)/c2 $(HOST)/as $(HOST)/ld:
	$(MAKE) -C $(TOP)/usr/src/lib/ccom/i286 host
else
$(O)/%.bin: %.s
	nasm -f bin -o $@ $<

$(O)/%.o: %.s
	nasm -f obj -I$(CRT)/ -o $@ $<

$(O)/boot.o: boot.c $(HDRS)
	@cd $(O) && { $(CC) $(CFLAGS) -o boot.o $(abspath $<) > boot.log 2>&1; \
	    r=$$?; cat boot.log; \
	    if [ $$r != 0 ] || grep -q 'Error!\|W112\|W102' boot.log; \
	    then rm -f boot.o; exit 1; fi; }

# srt0.o first: the program starts at its first byte.  The linker's
# "DOS .COM" format gives the layout wanted: code and data in one
# segment, and nothing else in the file.  Nothing here makes the program
# start at 100h as DOS would.  Message 1014 warns that there is no stack
# segment.
$(O)/boot: $(addprefix $(O)/,srt0.o boot.o i4m.o i4d.o)
	cd $(O) && wlink op q format dos com name boot.com disable 1014 \
	    op nodefaultlibs,map=boot.map file srt0.o,boot.o,i4m.o,i4d.o
	@python3 -c 'import re, sys; \
	    n = int(re.search(r"Memory size:\s+(\w+)", open(sys.argv[1]).read()).group(1), 16); \
	    sys.exit("boot: %d bytes in memory; the limit is %d" % (n, $(BOOTMAX)) if n > $(BOOTMAX) else 0)' \
	    $(O)/boot.map
	mv $(O)/boot.com $@

# As the kernel is linked (../PC/GNUmakefile), with memtest's segments
# in GDT slots 1 and 2 (memtest.s).
$(O)/memtest: $(O)/memtest.o
	cd $(O) && wlink op q format os2 name memtest.ne disable 1014,1172 \
	    op nodefaultlibs,stack=2 file memtest.o
	cd $(O) && python3 -I $(TOP)/tools/ne2aout.py --model s --gdt 1 \
	    memtest.ne memtest
endif

clean:
	rm -rf $(O)

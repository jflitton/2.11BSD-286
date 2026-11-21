# The programs that load the kernel.
#
# From the top of the repository, after `. tools/env.sh`:
#
#	make -C usr/src/sys/i286stand
#
# makes, in obj/stand:
#
#	fdboot.bin	the boot sector of a diskette with no file system.
#			It holds a table of where on the diskette the
#			kernel is (tools/mkfd.py).
#	mbr.bin		the first sector of a hard disk shared between
#			systems
#	hdboot.bin	the first sector of the system's part of a hard
#			disk, which loads
#	boot		the file /boot, which loads the kernel
#
#	make -C usr/src/sys/i286stand CCOM=1
#
# makes the same in obj/nstand with the system's own compiler, assembler
# and linker, as they are built for this machine (tools/ncc,
# docs/toolchain.md), and none of the cross compiler's or NASM's.
#
# tools/mkdisk.py puts the two sectors on a disk image.  docs/boot.md
# has how they work.  GNU make.

TOP:=	$(abspath ../../../..)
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

all:	$(O) $(O)/fdboot.bin $(O)/mbr.bin $(O)/hdboot.bin $(O)/boot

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
endif

clean:
	rm -rf $(O)

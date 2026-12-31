#	Makefile	the 286's /boot and boot blocks, based on pdpstand's
#
# boot		/boot, which loads the kernel.  The boot block loads it
#		at 4K.  Its stack is at the top of the first 64K (srt0.s),
#		so BOOTMAX limits the memory it takes, counting the
#		memory its file does not hold.
# hdboot.bin	the boot block of a hard disk: the first sector of the
#		system's part of the disk.  It loads /boot.  Installed as
#		/mdec/wduboot, and as /mdec/sduboot, a link to the same.
# flboot.bin	the boot block of a diskette with a file system.
#		Installed as /mdec/fluboot.
# mbr.bin	the first sector of a hard disk shared between systems.
#		It starts the boot block of the active partition.
#		Installed as /mdec/mbr, which fdisk puts on a disk.
# fdboot.bin	the first sector of a diskette with no file system and
#		a kernel on it.  It holds a table of where the kernel is.
# memtest	a program /boot loads to test the memory.  Installed as
#		/memtest.  Its segments are GDT slots 1 and 2 (memtest.s).
#
# as -b writes only the bytes, with no header.  ld -b writes /boot's code
# and data as one segment and nothing else.  docs/boot.md explains how
# these programs work, and lists the kernel's selectors.  GNUmakefile
# makes the same programs on the machine where the system is built.

ROOT=
CRT=	../../lib/libc/i286/crt
VPATH=	${CRT}

CFLAGS=	-O -ms
BOOTMAX=57344

ALL=	fdboot.bin mbr.bin hdboot.bin flboot.bin boot memtest

all: ${ALL}

.SUFFIXES: .bin

.s.bin:
	as -b -o $@ $<

.s.o:
	as -ms -I${CRT}/ -o $@ $<

.c.o:
	cc ${CFLAGS} -c $<

# srt0.o first: the program starts at its first byte.  The result
# becomes boot only if it is not too big.
boot: srt0.o boot.o i4m.o i4d.o
	ld -b -M -o boot.new srt0.o boot.o i4m.o i4d.o > boot.map
	@awk '/^image: / && $$2 > ${BOOTMAX} { print "boot: " $$2 " bytes in memory; the limit is ${BOOTMAX}"; exit 1 }' boot.map
	mv boot.new boot

memtest: memtest.o
	ld -ms -gdt 1 -stack 0 -o memtest memtest.o

install: boot hdboot.bin flboot.bin mbr.bin memtest
	install -c -m 744 boot ${ROOT}/boot
	install -c -m 744 memtest ${ROOT}/memtest
	cp hdboot.bin ${ROOT}/mdec/wduboot
	rm -f ${ROOT}/mdec/sduboot
	ln ${ROOT}/mdec/wduboot ${ROOT}/mdec/sduboot
	cp flboot.bin ${ROOT}/mdec/fluboot
	cp mbr.bin ${ROOT}/mdec/mbr

clean:
	rm -f ${ALL} boot.new *.o boot.map

boot.o:		boot.c
srt0.o:		srt0.s
memtest.o:	memtest.s
i4m.o:		i4m.s
i4d.o:		i4d.s
fdboot.bin:	fdboot.s
mbr.bin:	mbr.s
hdboot.bin:	hdboot.s
flboot.bin:	flboot.s

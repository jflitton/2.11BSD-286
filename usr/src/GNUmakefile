# Builds the system on this machine.  GNU make reads this file before
# the Makefile, which is upstream's.  From the top of the repository,
# after `. tools/env.sh` and after building the kernel and the boot
# programs (sys/PC, sys/i286stand):
#
#	make -C usr/src
#
# builds the system with upstream's Makefiles, the way make build and
# make installsrc build it on the system itself, and runs etc's
# distribution target.  Everything is installed into a separate root,
# obj/nbuild/dest.  The programs are built with the system's own
# compiler, assembler and linker, compiled to run on this machine
# (tools/build/build.sh, docs/building-and-testing.md).
#
#	make -C usr/src root
#
# then makes the root file system, obj/root/root.fs, from that root,
# the kernel and the boot programs.  With TOOLS=cross, the cross
# compiler, Open Watcom, builds the programs instead, in obj/build.
# KERNEL, STAND, ROOTDISK, ROOTSIZE, STRIP, JOBS, WHOLE and SERVER are
# passed on to build.sh (see there).

TOOLS?=	native
export TOOLS KERNEL STAND ROOTDISK ROOTSIZE STRIP JOBS WHOLE SERVER

all root:
	@sh ../../tools/build/build.sh $(filter root,$@)

.PHONY:	all root

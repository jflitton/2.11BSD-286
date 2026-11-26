#
# Public domain - 1996/10/21 - sms
#
#	@(#)Makefile	1.2 (2.11BSD) 2025/11/25
#
CFLAGS=	-O

# 80286: font and fontinfo are left out.  They are for the typesetter and
# the Versatec, and this system has no troff or vtroff to drive them.
SUBDIR=	adb learn me misc ms tmac termcap zoneinfo

all:	${SUBDIR}

${SUBDIR}: FRC
	cd $@; make ${MFLAGS}

FRC:

install: FRC
	-for i in ${SUBDIR}; do \
		(cd $$i; make ${MFLAGS} install); done

clean:
	for i in ${SUBDIR}; do (cd $$i; make ${MFLAGS} clean); done

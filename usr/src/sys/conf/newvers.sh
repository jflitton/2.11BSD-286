#!/bin/sh -
#
# Copyright (c) 1980 Regents of the University of California.
# All rights reserved.  The Berkeley software License Agreement
# specifies the terms and conditions for redistribution.
#
#	@(#)newvers.sh	1.7 (2.11BSD) 2025/12/26
#
# 80286: the version string gives the system's name and the day the
# kernel was built, or DATE from the environment if that is set.  So the
# same sources built on the same day, or with the same DATE, give the
# same kernel on any machine.
#
if [ ! "$DATE" ]; then
	DATE=`date | awk '{ m = index("JanFebMarAprMayJunJulAugSepOctNovDec", $2)
	    printf "%s-%02d-%02d", $6, (m + 2) / 3, $3 }'`
fi
echo "char version[] = \"2.11 BSD UNIX for the 286 ($DATE)\";" > vers.c

# The script tests/pascal has the system run (tests/pascal/run.sh).  It
# translates the programs in this directory with pi and runs each
# result: by px, as an object that runs itself, and by pix.  It shows
# the errors px finds, one at a time, and pxp reprinting a program,
# also with its profile.  pi's messages about a program are shown only
# if pi fails.  Some output is hidden: the seconds px says a program
# ran, the dates in pxp's heading, and how deep a program that recurses
# for ever went before px's stack ran out.  The program errors reads its
# input from a file, not a pipe, for two reasons: sh prints a newline
# for a process that a signal ended, and an echo writing to a pipe that
# px has not read can be ended by SIGPIPE.
cd /root
secs='s/ in [0-9]*\.[0-9][0-9] seconds/ in N seconds/'
echo "== control"
pi t1.p > t1.log 2>&1 || cat t1.log
mv obj t1
./t1 2>&1 | sed "$secs"
echo "== arithmetic"
pi t2.p > t2.log 2>&1 || cat t2.log
mv obj t2
px t2 2>&1 | sed "$secs"
echo "== structures"
pix t3.p 2>&1 | sed "$secs"
echo "== files"
pi t4.p > t4.log 2>&1 || cat t4.log
mv obj t4
./t4 2>&1 <<EOF | sed "$secs"
21 1.25
-7 and the rest
echo this line
EOF
for f in numbers items data tmp.1 tmp.2
do
	test -f $f && echo "left $f"
done
echo "== builtins"
pi t5.p > t5.log 2>&1 || cat t5.log
mv obj t5
px t5 one two 2>&1 | sed "$secs"
echo "== errors"
pi errors.p > errors.log 2>&1 || cat errors.log
mv obj errors
echo abc > abc
for e in range div mod real overflow nil case subrange chr sqrt ln read \
    eof halt stlimit argv none
do
	echo "-- $e"
	px errors $e < abc 2>&1 | sed "$secs"
done
echo "-- stack"
px errors stack 2>&1 | uniq | sed -e "$secs" -e 's/^[0-9]* statements/N statements/'
echo "== pxp"
pxp prof.p
pi -z prof.p > prof.log 2>&1 || cat prof.log
px obj > /dev/null 2>&1
pxp -z prof.p | sed '1,/^Profiled /d'
echo "== end"

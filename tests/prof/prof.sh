# The commands tests/prof (tests/prof/run.sh) runs on the system.  They
# compile t.c with cc -p, run the program t, which writes mon.out, and
# run prof on the result.  They link the same objects without -p, and
# that program must write no mon.out.  They try cc -p with the medium
# model, which cc refuses.  Last they try f77 -p.
#
# From prof's table, the script prints only the call counts of some
# functions, because those are the same on every run, and whether fib,
# which takes most of the program's time, had any time.  The times
# themselves are not printed.  In prof's table, each function whose
# calls prof counted is a line of five fields.  prof's other output is
# skipped, such as "No time accumulated" for f, a program that ends at
# once, when no clock tick fell in it.  The awk lines that pick the
# counts are written out each time, because the system's sh has no
# functions.  After "== end", prof's table for t is printed to be read,
# not compared.
cd /root
echo "== cc -p"
cc -p -O -o t t.c > t.log 2>&1 || cat t.log
rm -f mon.out
./t
test -f mon.out && echo "mon.out"
cp mon.out t.mon
prof t > table 2>&1
for n in _main _fib _sq _abs _getpid _half
do
	awk 'NF == 5 && $5 == "'$n'" { print $5, $3; found = 1 }
	    END { if (!found) print "'$n' none" }' < table
done
awk '$5 == "_fib" && $1 > 0 { print "_fib had time" }' < table
prof -a t > table 2>&1
awk 'NF == 5 && $5 == "_half" { print $5, $3; found = 1 }
    END { if (!found) print "_half none" }' < table
echo "== not linked with -p"
cc -p -O -c t.c
cc -o t2 t.o
rm -f mon.out
./t2
test -f mon.out || echo "no mon.out"
echo "== medium"
cc -p -mm -o t3 t.c
echo "exit $?"
echo "== f77 -p"
f77 -p -o f f.f > f.log 2>&1 || cat f.log
rm -f mon.out
./f
prof f > table 2>&1
for n in _MAIN_ _bump_
do
	awk 'NF == 5 && $5 == "'$n'" { print $5, $3; found = 1 }
	    END { if (!found) print "'$n' none" }' < table
done
echo "== end"
prof t t.mon

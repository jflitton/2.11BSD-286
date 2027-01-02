# commands.sh TOP OUT MODE LIBROOT: fill OUT/bin with the system's
# commands, in forms that run on the host, for the Makefiles that
# tools/build/build.sh runs.  MODE is native, cross or xlib, and says
# which compiler to use (cc.py).  LIBROOT is the root whose libraries
# cc links with.
#
# Most of the commands are Python scripts.  Each of those is client.c
# under the command's name.  client.c has the build's server run the
# script, which saves starting Python (server.py).  OUT/commands/NAME
# holds the script and its first arguments.  The other commands are shell
# scripts.  Both kinds also work outside a build, when there is no
# server.  The commands:
#
#	sh		sh.py, the shell make runs commands with.  When a
#			Makefile builds a program and runs it, sh.py runs
#			a version for the host instead, compiled from
#			the same C.  Some of these are made here, in
#			OUT/hostbin/DIR: zic, a link to obj/host's, and
#			three scripts, strfile, initdeck and setfiles.
#			The scripts write files in the 286's layout with
#			tools/strfile.py, initdeck.py and setfiles.py.
#	cc		cc.py
#	as		the system's, compiled for the host.  With
#			the cross compiler, NASM (as.py).
#	cpp		the system's, compiled for the host.  It adds a
#			line to OUT/headers (cc.py) that says that its
#			directory depends on every header.
#	ld		the same, set to find the root's libraries
#			(ld.py).  With the cross compiler, cc.py links.
#	yacc, lex	the same
#	xstr, mkstr, tsort, what, unifdef  the tree's (ucb/xstr.c,
#			ucb/mkstr, usr.bin/tsort.c, ucb/what.c,
#			ucb/unifdef.c), compiled for the host.  tcsh's
#			Makefile runs unifdef.
#	ar, ranlib	ar.py.  ar.py writes the whole library each time
#			with tools/ar.py, including ranlib's symbol table.
#			A library of the cross compiler's objects gets no
#			table.  ranlib does nothing.
#	lorder		tools/lorder.py.  lorder.py prints what the
#			system's lorder prints.  For an object of the
#			cross compiler's, lorder.py prints only the
#			object's name.
#	nroff, manroff	the system's nroff, compiled for the host
#			(nroff.py, which replaces each .so request with
#			the file it names, and dates the page by when its
#			source last changed in git)
#	eqn		the same (host.mk builds both)
#	ex, ed		ex.py.  share/termcap's Makefile has ex run
#			reorder on termcap.src, and bin/awk's has it run
#			tokenscript.  pascal's Makefiles run gram.ex on
#			eyacc's output, and px's Emake.ed.  ex.py runs
#			these scripts as ex and ed would.
#	spellin, tbl	the tree's, compiled for the host.
#			spell's Makefile runs the installed spellin to
#			make its lists, and phantasia's runs tbl.
#	mkerrlst	tools/mkerrlst.py, in place of the mkerrlst that
#			mkerrlst's Makefile installs and runs.
#			mkerrlst.py writes /etc/syserrlst.
#	f77		only for usr.lib/libU77's ioinit.f, the one
#			Fortran file a Makefile compiles.  This f77
#			assembles tools/build/ioinit.s, which is what the
#			system's f77 -O makes of ioinit.f, the way that
#			f77 runs the assembler.  No f77 runs on the host.
#			f77's first pass is written in an old C that the
#			host's compiler rejects, where any structure
#			member can be used through any pointer.
#			(tests/fortran checks ioinit.s against the system's
#			f77 output.)
#	makewhatis	the system's script, run by sh.py
#	mkpasswd	tools/mkpasswd.py, for the -p form that etc's
#			distribution runs.  mkpasswd.py writes FILE.orig,
#			the password file, and FILE.dir and FILE.pag, its
#			database.
#	newaliases	tools/mkaliases.py, for distribution's
#			newaliases -oAFILE.  mkaliases.py writes FILE.dir
#			and FILE.pag.
#	uuname		only -l, which prints uucp's name for the system.
#			uucp's Makefile names two of its spool
#			directories after that name.  The name printed is
#			uucp.h's MYNAME, which the system uses until
#			rc.conf gives it one, not the host's name.
#	mknod		mknod.py, for MAKEDEV.  mknod.py records in
#			OUT/devices which files are devices.
#	tar		the host's (tar.py).  For tar xp it records in
#			OUT/meta that the files written belong to root and
#			group wheel.  tar xp keeps each file's owner, and
#			the files of the system's /usr/src belong to root
#			and wheel.
#	strip		strip.py, which writes over each file with what
#			tools/strip.py makes of it
#	install		install.py
#	expr		the host's, plus the system's substr
#	size		does nothing
#	ln, rm, mv, cp, mkdir	the host's.  A path in the
#			system's root is changed to the same path under
#			OUT/dest.  For ln -s NAME LINK, NAME is kept as the
#			system will read it, even if sh.py rewrote it into
#			OUT/dest (rn's rrn links to /usr/new/rn).
#	dd		the same, for if= and of=.  pi's Makefile uses dd
#			to write npx_header.
#	chmod		chmod.py, the same.  chmod.py records in OUT/meta
#			the mode the file should have, since the host may
#			not set setuid.
#	chown, chgrp	chown.py.  chown.py records in OUT/meta the
#			owner and group a file should have, since only the
#			system can give a file to another user.
#	make		the host's, told with -o that each of the
#			root's directories exists and is old, as on the
#			system.  So a rule that creates one does not run.
#			make does not pass -o on to the makes it runs, so
#			each of them gets -o here.
#
# HOSTCC in the environment names the host's C compiler, cc by default.
# The flags it gets here are right for GCC 11 and later and for clang.  A
# char is signed, as on the 286, which GCC and clang need to be told on
# some machines.
set -e
top=$1 out=$2 mode=${3:-native} libroot=${4:-$2/dest}
hostmake=$(command -v make)
b=$out/bin
c=$out/commands
h=$out/hostbin
here=$top/tools/build
rm -rf "$b" "$c"
mkdir -p "$b" "$c" "$h"
hostcc="${HOSTCC:-cc} -std=gnu89 -w -fno-strict-aliasing -fsigned-char
    -Wno-return-mismatch -Wno-error=int-conversion
    -Wno-error=implicit-function-declaration -Wno-error=implicit-int"
s=$top/usr/src
fresh() {	# fresh FILE SOURCE...: whether FILE is newer than each SOURCE
    f=$1
    shift
    for x; do [ "$f" -nt "$x" ] || return 1; done
}
[ "$h/xstr" -nt "$s/ucb/xstr.c" ] || $hostcc -o "$h/xstr" "$s/ucb/xstr.c"
fresh "$h/mkstr" "$s/ucb/mkstr/mkstr.c" "$top/tools/hostmkstr.h" ||
    $hostcc -include "$top/tools/hostmkstr.h" -o "$h/mkstr" \
        "$s/ucb/mkstr/mkstr.c"
[ "$h/tsort" -nt "$s/usr.bin/tsort.c" ] ||
    $hostcc -o "$h/tsort" "$s/usr.bin/tsort.c"
[ "$h/what" -nt "$s/ucb/what.c" ] || $hostcc -o "$h/what" "$s/ucb/what.c"
[ "$h/unifdef" -nt "$s/ucb/unifdef.c" ] ||
    $hostcc -o "$h/unifdef" "$s/ucb/unifdef.c"
mkdir -p "$h/share/zoneinfo" "$h/games/fortune" "$h/games/monop" \
    "$h/games/phantasia" "$h/include/sys"
ln -sf "$top/obj/host/zic" "$h/share/zoneinfo/zic"
cp "$s/sys/h/localopts.h" "$h/include/sys"
[ "$h/spellin" -nt "$s/usr.bin/spell/spellin.c" ] ||
    $hostcc -Dunix -I"$h/include" -o "$h/spellin" "$s/usr.bin/spell/spellin.c"
fresh "$h/tbl" "$s"/usr.bin/tbl/t* ||
    $hostcc -Dunix -Dgettext=tblgettext -o "$h/tbl" \
        "$s"/usr.bin/tbl/t[0-9a-z].c
# strfile -r FILE writes FILE.dat.  initdeck writes cards.pck from
# cards.inp.  setfiles fills phantasia's directory with umask(077), as
# the real setfiles does.
cat > "$h/games/fortune/strfile" <<END
#!/bin/sh
r=
[ "\$1" = -r ] && { r=-r; shift; }
exec python3 -I "$top/tools/strfile.py" \$r "\$1" "\$1.dat"
END
cat > "$h/games/monop/initdeck" <<END
#!/bin/sh
exec python3 -I "$top/tools/initdeck.py" cards.inp cards.pck
END
cat > "$h/games/phantasia/setfiles" <<END
#!/bin/sh
umask 077
exec python3 -I "$top/tools/setfiles.py" "$out/dest/usr/games/lib/phantasia"
END
chmod +x "$h/games/fortune/strfile" "$h/games/monop/initdeck" \
    "$h/games/phantasia/setfiles"

run() {		# run NAME COMMAND...: write OUT/bin/NAME to run COMMAND
    n=$1
    shift
    { echo '#!/bin/sh'; echo "exec $* \"\$@\""; } > "$b/$n"
}
python() {	# python NAME SCRIPT ARG...: make OUT/bin/NAME run SCRIPT
    n=$1
    shift
    printf '%s\n' "$@" > "$c/$n"
    ln "$h/client" "$b/$n"
}
rm -f "$h/client"
${HOSTCC:-cc} -O -DCOMMANDS="\"$c\"" -o "$h/client" "$here/client.c"
python sh "$here/sh.py" "$h" "$out"
python cc "$here/cc.py" "$top" "$out" "$mode" "$libroot"
python install "$here/install.py" "$out"
# expr substr, which the system's expr has and the host's may not
cat > "$b/expr" <<'END'
#!/bin/sh
if [ "$1" = substr ]; then
    printf '%s\n' "$2" | cut -c"$3"-"$(($3 + $4 - 1))"
else
    PATH=/usr/bin:/bin
    exec expr "$@"
fi
END
cat > "$b/cpp" <<END
#!/bin/sh
printf '%s\t*\n' "\$(pwd -P)" >> "$out/headers"
exec "$top/obj/host/ccom/cpp" "\$@"
END
python ld "$here/ld.py" "$top" "$out" "$mode" "$libroot"
if [ "$mode" = native ]; then
    run as "$top/obj/host/ccom/as"
else
    python as "$here/as.py" "$top" "$out" "$mode"
fi
for t in yacc lex eqn; do run $t "$top/obj/host/$t"; done
python ex "$here/ex.py" "$top"
python ed "$here/ex.py" "$top" -ed
python tar "$here/tar.py" "$out"
run makewhatis "$b/sh" "$s/usr.sbin/makewhatis/makewhatis.sh"
for t in xstr mkstr tsort what unifdef spellin tbl; do
    run $t "$h/$t"
done
python mkerrlst "$top/tools/mkerrlst.py" \
    "$s/usr.lib/liberrlst/errlst.c" "$out/dest/etc/syserrlst"
run manroff nroff -man -h
python mknod "$here/mknod.py" "$out"
cat > "$b/f77" <<END
#!/bin/sh
if [ "\$*" != "-O -c ioinit.f" ]; then
    echo "f77: only libU77's f77 -O -c ioinit.f here" >&2
    exit 1
fi
exec "$b/as" -ms -o ioinit.o "$here/ioinit.s"
END
cat > "$b/mkpasswd" <<END
#!/bin/sh
[ \$# = 2 ] && [ "\$1" = -p ] || { echo "mkpasswd: only -p file here" >&2; exit 1; }
d=\$(mktemp -d "$out/mkpasswd.XXXXXX") &&
python3 -I "$top/tools/mkpasswd.py" "\$2" "\$d" &&
mv "\$d/passwd" "\$2.orig" && mv "\$d/passwd.dir" "\$2.dir" &&
mv "\$d/passwd.pag" "\$2.pag" && rmdir "\$d"
END
cat > "$b/newaliases" <<END
#!/bin/sh
case \$* in
-oA*) f=\${1#-oA} ;;
*) echo "newaliases: only -oAfile here" >&2; exit 1 ;;
esac
exec python3 -I "$top/tools/mkaliases.py" "\$f" "\$(dirname "\$f")"
END
cat > "$b/uuname" <<END
#!/bin/sh
[ "\$*" = -l ] || { echo "uuname: only -l here" >&2; exit 1; }
sed -n 's/^#define[[:space:]]*MYNAME[[:space:]]*"\(.*\)".*/\1/p' \
    "$s/usr.bin/uucp/uucp.h"
END
for t in size ranlib; do
    printf '#!/bin/sh\nexit 0\n' > "$b/$t"
done
for t in chown chgrp; do python $t "$here/chown.py" "$out" $t; done
python chmod "$here/chmod.py" "$out"
cat > "$b/make" <<END
#!/bin/sh
exec $hostmake \$(sed 's/^/-o /' "$out/dirs") "\$@"
END
python ar "$here/ar.py" "$top"
python lorder "$top/tools/lorder.py"
python nroff "$here/nroff.py" "$top" "$out"
python strip "$here/strip.py"
for t in ln rm mv cp mkdir; do
    cat > "$b/$t" <<END
#!/bin/sh
n=\$# i=0 keep=0
case $t:\$1:\$# in ln:-s:3|ln:-sf:3|ln:-fs:3) keep=2 ;; esac
for a; do
    i=\$((i + 1))
    case \$a in //*) a=\${a#/} ;; esac
    if [ \$i = \$keep ]; then
        a=\${a#$out/dest}
    else
        case \$a in
        /bin|/bin/*|/sbin|/sbin/*|/etc|/etc/*|/lib|/lib/*|/usr|/usr/*|/var|/var/*|\\
        /mdec|/mdec/*|/unix|/unix.old|/boot)
            a=$out/dest\$a ;;
        esac
    fi
    set -- "\$@" "\$a"
done
shift \$n
exec /bin/$t "\$@"
END
done
cat > "$b/dd" <<END
#!/bin/sh
n=\$#
for a; do
    case \$a in
    [io]f=//*) a=\${a%%=*}=\${a#??=/} ;;
    esac
    case \$a in
    [io]f=/bin/*|[io]f=/sbin/*|[io]f=/etc/*|[io]f=/lib/*|[io]f=/usr/*|\\
    [io]f=/var/*|[io]f=/mdec/*)
        a=\${a%%=*}=$out/dest\${a#??=} ;;
    esac
    set -- "\$@" "\$a"
done
shift \$n
exec /bin/dd "\$@"
END
chmod +x "$b"/*

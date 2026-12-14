# tests/self with HOST set.  run.sh reads this file once it has written
# the sources to build (fs/src) and what each built file must match
# (want.proto).  The Makefiles run on the build host, in
# $out/root/usr/src, under the host's make, with these in place of the
# system's commands:
#
#	cc	tools/cc -ccom, which links as the system's cc does; with
#		-c, the compiler alone, one file at a time (tools/ncc)
#	as, ld	the system's, compiled for the host
#	yacc, lex   the system's, compiled for the host
root=$out/root
rm -rf "$root"
python3 -I "$top/tests/self/hostroot.py" "$top" "$out/fs/src" "$root"
mkdir "$root/bin"
cat > "$root/bin/cc" <<END
#!/bin/sh
# Pass each source file by its path in the tree, so that the name the
# compiler records for it (__FILE__) is the same as when the system
# builds it.
n=\$#
c=
for a; do
    [ "\$a" = -c ] && c=1
    case \$a in
    "$root"/usr/src/*)
        b="$top/usr/src/\${a#$root/usr/src/}"
        if [ -L "\$a" ] && [ -f "\$b" ]; then a=\$b; fi ;;
    esac
    set -- "\$@" "\$a"
done
shift \$n
[ -n "\$c" ] || exec "$top/tools/cc" -ccom "\$@"
flags= files=
for a; do
    case \$a in
    -c) ;;
    *.c) files="\$files \$a" ;;
    *) flags="\$flags \$a" ;;
    esac
done
for f in \$files; do
    "$top/tools/ncc" \$flags "\$f" || exit 1
done
END
for t in as ld; do
    printf '#!/bin/sh\nexec "%s" "$@"\n' "$top/obj/host/ccom/$t" > "$root/bin/$t"
done
for t in yacc lex; do
    printf '#!/bin/sh\nexec "%s" "$@"\n' "$top/obj/host/$t" > "$root/bin/$t"
done
chmod +x "$root/bin"/*

hmake() {
    d=$1
    shift
    (cd "$root/usr/src/$d" && PATH="$root/bin:$PATH" DATE="$date" \
        make -k "$@") >> "$out/make.log" 2>&1 || true
}
: > "$out/make.log"
start=$(date +%s)
if has stand; then
    hmake sys/i286stand
fi
if has kernel; then
    hmake sys/PC
fi

# Compare, on the host, each file that run.sh has the emulated machine
# compare.
: > "$out/same"
: > "$out/differs"
: > "$out/unmade"
# config writes a GNUmakefile, for building the system on a host.
# hostroot.py leaves it out of the tree here, because the host's make
# would read the GNUmakefile instead of the Makefile.
sed -n 's/^f //p' want.proto | while read path mode from; do
    case $path in
    /check.sh|/self.sh|/install.sh) continue ;;
    */GNUmakefile) continue ;;
    esac
    case $from in /*) ;; *) from=$out/$from ;; esac
    if [ ! -f "$root/usr/src$path" ]; then
        echo "$path" >> "$out/unmade"
    elif cmp -s "$from" "$root/usr/src$path"; then
        echo "$path" >> "$out/same"
    else
        echo "$path" >> "$out/differs"
    fi
done
n=$(wc -l < "$out/same" | tr -d ' ')
took=$(($(date +%s) - start))
if [ -s "$out/unmade" ]; then
    sed 's/^/NOT MADE /' "$out/unmade" >&2
    echo "$name: the host run did not make the files listed above" \
        "($out/make.log)" >&2
    exit 1
fi
if [ -s "$out/differs" ]; then
    sed 's/^/DIFFERS /' "$out/differs" >&2
    echo "$name: the files listed above differ from what usr/src's" \
        "Makefiles make" >&2
    exit 1
fi
echo "$name: the host's make built $n of the system's files ($PARTS)" \
    "from the system's Makefiles in $took s, each identical to what" \
    "usr/src's Makefiles make"

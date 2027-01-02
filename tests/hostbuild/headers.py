#!/usr/bin/env python3
"""Check that the host build builds a directory again when a header that it
uses has changed (tools/build/stage.py, headers.py).

usage: headers.py DIR [TOOLS]

DIR gets a small tree with a usr/src and a usr/include, and a build of it
that has been staged once.  Each case then changes a file and stages the
tree again, and OUT/remade must list the directories that need cleaning,
and no more.  TOOLS is the tools directory to test, instead of this
tree's.  After that, the compilers must record the headers that they read,
and the makefile of the C library in obj/nlib must compile everything again
after a change to any header of the system's.
"""
import os
import shutil
import subprocess
import sys

TOP = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
work = os.path.abspath(sys.argv[1])
tools = os.path.abspath(sys.argv[2]) if len(sys.argv) > 2 else TOP + "/tools"
top, out = work + "/tree", work + "/out"
shutil.rmtree(work, ignore_errors=True)
bad = 0


def result(what, got, want):
    global bad
    print("%s %s%s" % ("ok " if got == want else "BAD", what,
                       "" if got == want else ": %r, not %r" % (got, want)))
    bad += got != want


def write(name, text, base=None):
    p = os.path.join(base or top, name)
    os.makedirs(os.path.dirname(p), exist_ok=True)
    with open(p, "w") as f:
        f.write(text)


def read(name):
    try:
        with open(os.path.join(out, name)) as f:
            return f.read().splitlines()
    except FileNotFoundError:
        return []


def stage():
    """Stage the tree, and return the directories to clean"""
    subprocess.check_call([sys.executable, "-I", top + "/tools/build/stage.py",
                           top, out])
    return sorted(read("remade"))


# What each directory compiles, and the headers that each file includes
USES = {
    "bin/cat": ["/usr/include/stdio.h"],
    "bin/ls": ["/usr/include/stdio.h", "/usr/include/sys/param.h", "ls.h"],
    "bin/login": ["/usr/include/stdio.h", "../../libexec/getty/tab.h"],
    "libexec/getty": ["/usr/include/sys/param.h", "tab.h"],
    "new/big/part": ["../common/part.h"],
    "ucb/efl": ["*"],
}


def record():
    """What the compilers write in OUT/headers and OUT/sources"""
    lines, sources = [], []
    for d, names in USES.items():
        here = out + "/root/usr/src/" + d
        lines.append("\t".join([here] + [
            n if n == "*" else top + n if n.startswith("/usr/include")
            else os.path.join(here, n) for n in names]))
        sources.append("%s x.c -O" % d)
    write("headers", "".join(x + "\n" for x in lines), out)
    write("sources", "".join(x + "\n" for x in sources), out)


def done():
    """What build.sh and the compilers do after stage.py"""
    write("remade", "", out)
    record()


os.makedirs(top)
os.symlink(tools, top + "/tools")
write("usr/src/Makefile", "SUBDIR= bin libexec new ucb\nall:\n")
for d in ("sys/h", "sys/machine"):
    os.makedirs(top + "/usr/src/" + d)
write("usr/include/stdio.h", "int stdio;\n")
write("usr/src/sys/h/param.h", "int param;\n")
write("usr/src/sys/h/unused.h", "int unused;\n")
os.symlink("../src/sys/h", top + "/usr/include/sys")
for d in USES:
    write("usr/src/%s/x.c" % d, "int x;\n")
for d in list(USES) + ["new/big"]:
    if d != "new/big/part":
        write("usr/src/%s/Makefile" % d, "all: x.o\n")
write("usr/src/bin/ls/ls.h", "int ls;\n")
write("usr/src/libexec/getty/tab.h", "int tab;\n")
write("usr/src/new/big/common/part.h", "int part;\n")

result("the first time, nothing to clean", stage(), [])
done()
result("nothing has changed", stage(), [])
write("usr/src/bin/cat/x.c", "int y;\n")
result("a source: its own directory", stage(), ["bin/cat"])
done()
write("usr/src/bin/ls/ls.h", "int ls2;\n")
result("a directory's own header", stage(), ["bin/ls"])
done()
write("usr/src/libexec/getty/tab.h", "int tab2;\n")
result("a header that another directory uses too", stage(),
       ["bin/login", "libexec/getty"])
done()
write("usr/src/new/big/common/part.h", "int part2;\n")
result("a header in a directory with no Makefile", stage(), ["new/big"])
done()
write("usr/src/sys/h/param.h", "int param2;\n")
result("a system header: the directories that use it, and one that "
       "does not say", stage(), ["bin/ls", "libexec/getty", "ucb/efl"])
result("the system header is noted for WHOLE=yes", read("partial"),
       ["usr/src/sys/h/param.h"])
result("the directories to clean lose their record of headers",
       sorted(x.split("\t")[0].split("/usr/src/")[1] for x in read("headers")),
       ["bin/cat", "bin/login", "new/big/part"])
result("and of what was compiled",
       sorted(x.split()[0] for x in read("sources")),
       ["bin/cat", "bin/login", "new/big/part"])
result("a build that was stopped before it cleaned them", stage(),
       ["bin/ls", "libexec/getty", "ucb/efl"])
done()
result("after that, nothing has changed", stage(), [])
write("usr/src/sys/h/unused.h", "int unused2;\n")
result("a system header that nothing is known to use", stage(), ["ucb/efl"])
done()
write("usr/src/bin/cat/stdio.h", "int mine;\n")
result("a new header with the name of one in use", stage(),
       ["bin/cat", "bin/login", "bin/ls"])
done()
os.unlink(top + "/usr/src/libexec/getty/tab.h")
result("a header that is gone", stage(), ["bin/login", "libexec/getty"])
done()

if len(sys.argv) == 2:
    # The compilers.  other/b.h is included by a header, and twice.
    code = work + "/code"
    write("prog/a.c", '#include <sys/types.h>\n#include "a.h"\n'
          '#include "../other/b.h"\nint a;\n', code)
    write("prog/a.h", '#include "../other/b.h"\nint h;\n', code)
    write("other/b.h", "#ifndef B\n#define B\nint b;\n#endif\n", code)
    mine = ["a.h", "../other/b.h"]
    for what, cmd in (
            ("tools/ncc", ["ncc", "-S", "-o", "a.s"]),
            ("tools/ncc -E", ["ncc", "-E", "-o", "a.i"]),
            ("tools/cc -ccom", ["cc", "-ccom", "-c", "-o", "a.o"]),
            ("tools/cc", ["cc", "-c", "-o", "a.o"]),
            ("tools/cc -E", ["cc", "-E"])):
        if cmd[0] == "cc" and "-ccom" not in cmd and not shutil.which("wcc"):
            print("    %s was not checked: Open Watcom is not here" % what)
            continue
        r = subprocess.run([sys.executable, "%s/%s" % (tools, cmd[0])] +
                           cmd[1:] + ["-headers", "list", "a.c"],
                           cwd=code + "/prog", stdout=subprocess.DEVNULL)
        lines = []
        if os.path.exists(code + "/prog/list"):
            with open(code + "/prog/list") as f:
                lines = f.read().splitlines()
            os.unlink(code + "/prog/list")
        names = lines[0].split("\t") if lines else []
        real = [os.path.realpath(n) for n in names]
        want = [os.path.realpath(os.path.join(code, "prog", n)) for n in mine]
        types = os.path.realpath(TOP + "/usr/include/sys/types.h")
        result("the headers that %s records" % what,
               (r.returncode, len(lines), real[:1], types in real,
                [n for n in real[1:] if n.startswith(os.path.realpath(code))]),
               (0, 1, [os.path.realpath(code + "/prog")], True, want))

    # make -W has make take a file as changed, and -n only print commands.
    def compiled(*flags):
        r = subprocess.run(["make", "-n", "-C", "usr/src/lib/libc/i286",
                            "TOOLS=native", "MODEL=s", "all"] + list(flags),
                           cwd=TOP, stdout=subprocess.PIPE, text=True)
        return sum("echo cc " in x for x in r.stdout.splitlines())

    every = compiled("-B")
    for h in ("stdio.h", "netinet/in.h", "arpa/nameser.h"):
        result("the C library after a change to " + h,
               compiled("-W", "%s/usr/include/%s" % (TOP, h)), every)
sys.exit(1 if bad else 0)

#!/usr/bin/env python3
"""Check that the host build gives the same result whichever compiler and
make the host has.

usage: hosts.py DIR

The cases use tools/build/commands.sh and sh.py, in DIR.  Each is
something that was different on a Mac, with clang and GNU make 3.81, and
on Linux, with GCC and GNU make 4.
"""
import os
import re
import shutil
import subprocess
import sys

TOP = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
BUILD = os.path.join(TOP, "tools", "build")
work = os.path.abspath(sys.argv[1])
shutil.rmtree(work, ignore_errors=True)
os.makedirs(work)
out = os.path.join(work, "out")
env = {k: v for k, v in os.environ.items()
       if k not in ("HOSTCC", "BUILD_SERVER", "MAKEFLAGS", "MFLAGS",
                    "MAKELEVEL", "MAKEFILES")}
bad = 0


def result(what, ok, why=""):
    global bad
    print("%s %s%s" % ("ok " if ok else "BAD", what, "" if ok else ": " + why))
    bad += not ok


def write(path, text, mode=0o644):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        f.write(text)
    os.chmod(path, mode)


def run(argv, cwd=work, **more):
    try:
        return subprocess.run(argv, cwd=cwd, env=dict(env, **more),
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              text=True)
    except OSError as e:
        return subprocess.CompletedProcess(argv, 127, str(e))


def commands(**more):
    """Run commands.sh, which makes OUT/bin and OUT/hostbin"""
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(out)
    return run(["sh", os.path.join(BUILD, "commands.sh"), TOP, out], **more)


# HOSTCC names the compiler for the host.  This one notes that it was
# run, and with FAIL it refuses the programs whose output has that name.
log = os.path.join(work, "hostcc.log")
hostcc = os.path.join(work, "my-cc")
write(hostcc, '''#!/bin/sh
echo "$@" >> "%s"
case " $* " in *"/$FAIL "*) echo "my-cc: refused" >&2; exit 1 ;; esac
exec cc "$@"
''' % log, 0o755)
r = commands(HOSTCC=hostcc, FAIL="tbl")
result("commands.sh fails when a tool does not compile", r.returncode != 0,
       "status 0, after: " + r.stdout[-200:])
open(log, "w").close()
r = commands(HOSTCC=hostcc + " -DONE")
result("commands.sh builds its tools", r.returncode == 0, r.stdout[-800:])
with open(log) as f:
    used = f.read()
tools = ("xstr", "mkstr", "tsort", "what", "spellin", "tbl", "unifdef",
         "client")
lacks = [t for t in tools if "-DONE" not in used or "/%s " % t not in used]
result("commands.sh compiles them with HOSTCC", not lacks,
       "not " + " ".join(lacks))
lacks = [t for t in tools if not os.path.exists(os.path.join(
    out, "bin" if t != "client" else "hostbin", t))]
result("the build has each of them as a command", not lacks,
       "no " + " ".join(lacks))

# mkstr reads its input with fgetln, which Linux does not have, and tbl
# has a function of its own with the name of one in Linux's C library.
write(os.path.join(work, "mkstr", "a.c"),
      'f() { error("one"); error("two %d", 2); }\nlast() {}')
r = run([os.path.join(out, "hostbin", "mkstr"), "strings", "x", "a.c"],
        cwd=os.path.join(work, "mkstr"))
got = {n: open(os.path.join(work, "mkstr", n)).read() for n in
       ("strings", "xa.c") if os.path.exists(os.path.join(work, "mkstr", n))}
result("mkstr takes the messages out of a program",
       got == {"strings": "one\0\ntwo %d\0\n",
               "xa.c": "f() { error(0); error(5, 2); }\nlast() {}\n"},
       "%r %s" % (got, r.stdout))
write(os.path.join(work, "a.tbl"), ".TS\nl l.\na\tT{\nsome text\nT}\n.TE\n")
r = run([os.path.join(out, "hostbin", "tbl"), "a.tbl"])
result("tbl reads a block of text in a table",
       r.returncode == 0 and "some text" in r.stdout, r.stdout[-300:])
write(os.path.join(work, "a.in"), "#ifdef A\none\n#else\ntwo\n#endif\n")
r = run([os.path.join(out, "bin", "unifdef"), "-UA", "a.in"])
result("unifdef is the tree's own", r.stdout == "two\n", r.stdout[-300:])

# A program that a Makefile builds and runs is compiled for the host
# when the Makefile runs it, with the build's own commands in the PATH.
# GCC runs the as it finds there, and it must be the host's.  A char is
# signed, as on the 286.
here = os.path.join(out, "root", "usr", "src", "bin", "tcsh")
write(os.path.join(here, "mkprstr.c"),
      '#include <stdio.h>\nmain() { char c = -1; printf("%d\\n", c); return 0; }\n')
theirs = os.path.join(work, "theirs")
for c in ("as", "ld", "cc"):
    write(os.path.join(theirs, c),
          "#!/bin/sh\necho the 286 $(basename $0) >&2\nexit 1\n", 0o755)
for c in ("as", "ld", "cc"):
    os.unlink(os.path.join(out, "bin", c))
    shutil.copy(os.path.join(theirs, c), os.path.join(out, "bin", c))
PATH = os.path.join(out, "bin") + os.pathsep + env["PATH"]


def sh(command, cwd=here, **more):
    """Have sh.py run COMMAND, as make does"""
    return run([sys.executable, "-I", os.path.join(BUILD, "sh.py"),
                os.path.join(out, "hostbin"), out, "-c", command], cwd=cwd,
               PATH=PATH, **more)


open(log, "w").close()
r = sh("./mkprstr", HOSTCC=hostcc)
result("a Makefile's own program is compiled with the host's tools",
       r.stdout == "-1\n", r.stdout[-400:])
with open(log) as f:
    result("and with HOSTCC", "mkprstr" in f.read(), "not used")

# GNU make 4 leaves the end of a line that goes on for the shell.  The
# system's make puts a space there.
r = sh("printf '<%s>' one \\\n\t/bin/disklabel \\\n/etc/x")
result("a path on a line of its own is still a path in the system's root",
       r.stdout == "<one><%s/dest/bin/disklabel><%s/dest/etc/x>" % (out, out),
       r.stdout)
r = sh("printf '<%s>' 'a \\\nb' \"c \\\nd\" 'e\\\\'")
result("a line that goes on is one line, in quotes too",
       r.stdout == "<a  b><c  d><e\\\\>", repr(r.stdout))

# make runs the commands of a Makefile that another make runs one at a
# time, even when it is told to run more.
shutil.copy(os.path.join(BUILD, "rules.mk"), work)
open(os.path.join(out, "dirs"), "w").close()
write(os.path.join(work, "make", "Makefile"),
      "all: one two\none two:\n\t@$(MAKE) $(MFLAGS) -f sub DIR=$@\n"
      "\t@make $(MFLAGS) -f sub DIR=$@\n")
write(os.path.join(work, "make", "sub"),
      "all: a b c d\na b c d:\n\t@mkdir now.$(DIR)\n\t@sleep 0.1\n"
      "\t@rmdir now.$(DIR)\n")
r = run([os.path.join(out, "bin", "make"), "-r", "-k", "-j4"],
        cwd=os.path.join(work, "make"), PATH=PATH,
        MAKEFILES=os.path.join(BUILD, "rules.mk"))
result("a make that a Makefile runs does one thing at a time",
       r.returncode == 0, r.stdout[-600:])

# Some hosts have tar and expr in /bin, and others in /usr/bin.  sh,
# chmod and dd are in /bin on all of them.
names = {}
for f in sorted(os.listdir(BUILD)):
    if not f.endswith((".py", ".sh")):
        continue
    with open(os.path.join(BUILD, f)) as source:
        for n in re.findall(r'(?:exec |[\[(]")(/(?:usr/)?bin/\w+)',
                            source.read()):
            if n not in ("/bin/sh", "/bin/chmod", "/bin/dd"):
                names.setdefault(f, set()).add(n)
result("the build looks for the host's tar and expr", not names, str(names))

# git gives the files of a checkout the time it wrote them, so a
# scanner that comes ready-made can be older than what it was made from.
made = [f for f in subprocess.check_output(
    ["git", "-C", TOP, "ls-files", "usr/src/*.y", "usr/src/*.l"],
    text=True).split() if os.path.exists(os.path.join(TOP, f[:-1] + "c"))]
for f in made:
    d, name = os.path.split(os.path.join(TOP, f))
    w = os.path.join(work, "made", os.path.basename(d))
    if not os.path.isdir(w):
        shutil.copytree(d, w)
    c = name[:-1] + "c"
    os.utime(os.path.join(w, c), (1e9, 1e9))
    os.utime(os.path.join(w, name), (1e9 + 5, 1e9 + 5))
    r = run(["make", "-r", "-n", c], cwd=w,
            MAKEFILES=os.path.join(BUILD, "rules.mk"))
    result("%s comes with the program, and is not made again" %
           os.path.join(os.path.dirname(f), c),
           r.returncode == 0 and name not in r.stdout, r.stdout[-300:])
sys.exit(1 if bad else 0)

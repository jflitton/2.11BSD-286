#!/usr/bin/env python3
"""The shell that make runs a Makefile's commands with, when the system
is built on the host (tools/build/build.sh).

usage: sh.py HOSTBIN OUT -c COMMAND
       sh.py HOSTBIN OUT FILE [ARG...]

A Makefile may name a command by its path on the system, such as
/usr/ucb/xstr or /lib/cpp.  That runs the command of the same name on
the host (commands.sh): sh.py removes the directory from the name at the
start of COMMAND, or after ; | & ( or ` outside single quotes.  Any
other path into the system's root that follows a space, <, > or ( in
COMMAND is changed to the same path under OUT/dest, the root being
built.  Such paths include where `make install` puts a file, a
directory a command changes into, a file a redirection writes, and a
pattern of names.  A path assigned to a shell variable is changed too.
commands.sh's own commands change paths the same way.  /usr/include
and /usr/src are not changed: they are OUT/root's (stage.py).  When a
command sets PATH, OUT/bin is put at its front, as it is in make's own
PATH.  So a script finds commands.sh's commands in place of the
system's, as MAKEDEV finds mknod.  Then the host's shell runs
COMMAND, in the C locale, since the system has no other.  A FILE is a
script: sh.py reads it, changes its commands in the same way, and runs
it with its ARGs.

A COMMAND may take up several lines of a Makefile, each but the last
ending in \\.  The system's make passes it as one line, with a space in
place of the \\, the end of the line and the blanks after it.  GNU make
since version 4 leaves all of that for the shell, so sh.py puts the
space there.

A Makefile may build a program and then run it: ./proc in bin/awk, or
../eyacc/eyacc in ucb/pascal/pi, which is built in another directory.
Such a program is built for the 286, so sh.py runs a version for the
host instead, wherever the command names it.  Either sh.py compiles
that version into HOSTBIN/DIR/NAME, from the sources in the directory
the program was built in, as they are when it runs (HOST, below).  Or
commands.sh has already put it in HOSTBIN/DIR/NAME.  Those are scripts
for programs that write files in the 286's layout (strfile, initdeck,
setfiles), and zic, which host.mk builds with what it needs.  A
COMMAND that is only a 286 program with no such version is not run on
the host.  Nor is a COMMAND that is only a program the Makefile installed,
if commands.sh has no command of that name.  (/usr/bin/mkerrlst, which
its Makefile installs and runs, does have one.)  sh.py says that the
command was not run, and make goes on as if the program had done its
work on the system.  The files that program writes are left for the
286 to write.
"""
import fnmatch
import glob
import os
import re
import shlex
import subprocess
import sys

CMD = re.compile(r"(^\s*|[;|&(`]\s*)/(?:bin|sbin|usr/bin|usr/ucb|usr/sbin|"
                 r"lib|usr/lib|usr/man|usr/libexec|etc)/"
                 r"([A-Za-z0-9_.+-]+)(?=[\s;|&)`]|$)", re.M)
ALONE = re.compile(r"\s*(\.?/[A-Za-z0-9_./+-]+)\s*$")
# A program a Makefile makes and runs, here or in another directory.
MADE = re.compile(r"(^\s*|[;|&(`]\s*)(\.\.?/(?:[A-Za-z0-9_.+-]+/)*)"
                  r"([A-Za-z0-9_.+-]+)(?=[\s;|&)<>`]|$)", re.M)
# How to compile each such program for the host, keyed by the
# directory of usr/src it is built in.  The value lists the C files the
# Makefile compiles it from, as they are when the program runs (awk's
# token.c, which the Makefile writes first).  Some also need flags:
# where the host's int and pointer sizes differ from the 286's, or
# to keep the host's headers from declaring a function the program
# defines itself (jove's getline).  {stem} is what * matched.  {when} is
# when.c, for a program that writes the time into what it makes: it
# runs with SOURCE_DATE_EPOCH set to when its directory last changed in
# git, and TZ to UTC, so the same sources make the same files, and the
# system's packages do not change when nothing in them has.
HOST = {
    "bin/awk/proc": "proc.c token.c",
    "bin/tcsh/mkprstr": "mkprstr.c",
    "games/battlestar/mkstr": "mkstr.c",
    "games/boggle/comp": "comp.c",
    "games/hack/crypt": "-Di286 crypt.c",
    "games/hack/makedefs": "makedefs.c",
    "games/warp/sm": "sm.c",
    "lib/libc/i286/sys/mkstubs": "mkstubs.c",
    "ucb/pascal/eyacc/eyacc": "-DHUGE ey0.c ey1.c ey2.c ey3.c ey4.c ey5.c",
    "ucb/pascal/pi/version": "version.c {when}",
    "new/jove/setmaps": "-D_POSIX_C_SOURCE=200112L setmaps.c",
    "new/kermit5.188/wart": "ckwart.c",
    "usr.lib/libF77/mkvers": "mkvers.c {when}",
    "usr.lib/libI77/mkvers": "mkvers.c {when}",
    "usr.lib/libU77/mkvers": "mkvers.c {when}",
    "usr.bin/roff/nroff_term/*.tab.tmp": "-I../common_source mktab.c "
                                         "{stem}.c",
}
# The host's compiler, which the environment's HOSTCC names, and the same
# flags as in commands.sh.
HOSTCC = shlex.split(os.environ.get("HOSTCC") or "cc") + [
    "-std=gnu89", "-w", "-fno-strict-aliasing", "-fsigned-char",
    "-Wno-return-mismatch", "-Wno-error=int-conversion",
    "-Wno-error=implicit-function-declaration", "-Wno-error=implicit-int"]
# NAME finds a path, and ROOT says whether it is in the system's root.
# ASSIGN finds a path assigned to a shell variable, as in
# dict=/usr/dict/words, but not one inside a flag, as in -DLOG=/var/log.
NAME = re.compile(r"(?<=[\s<>(])/[^\s;|&()`'\"<>]*")
ASSIGN = re.compile(r"(?<![^\s;(])([A-Za-z_]\w*=)(/[^\s;|&()`'\"<>]*)")
PATH = re.compile(r"(?<![^\s;(])PATH=")
ROOT = re.compile(r"/(?:(?:bin|sbin|etc|lib|var|mdec|usr)(?:/|$)|"
                  r"(?:unix|unix\.old|boot)$)")
OWN = re.compile(r"/usr/(?:include|src)(?:/|$)")
A_MAGIC = b"\x86\x02"   # a 286 executable's magic number (tools/strip.py)


def theirs(path):
    """Whether PATH is a 286 program."""
    try:
        with open(path, "rb") as f:
            return f.read(2) == A_MAGIC
    except OSError:
        return False


hostbin = sys.argv[1]
out = sys.argv[2]
dest = out + "/dest"
args = sys.argv[3:]


def rooted(p):
    """P under OUT/dest, if P is a path in the system's root."""
    return dest + p if ROOT.match(p) and not OWN.match(p) else p


def root(m):
    return rooted(m.group(0))


SRC = os.path.join(out, "root", "usr", "src")
TOP = os.path.dirname(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__))))
DIR = os.path.relpath(os.getcwd(), SRC)


def host(name, where="."):
    """The version for the host of the program NAME in the directory
    WHERE (the current one, or one relative to it), or None.  A program
    listed in HOST is compiled even if the 286 program does not exist
    yet: nroff_term's does not exist until the command that runs it has
    built it."""
    d0 = os.path.normpath(os.path.join(DIR, where))
    p = os.path.join(hostbin, d0, name)
    for pattern, how in HOST.items():
        d, n = os.path.split(pattern)
        if d != d0 or not fnmatch.fnmatchcase(name, n):
            continue
        words = how.format(stem=name.split(".")[0], when=os.path.join(
            TOP, "tools", "build", "when.c")).split()
        srcs = [os.path.join(where, w) for w in words
                if not w.startswith("-")]
        # and the headers beside them, any of which they may include
        for d in {os.path.dirname(s) or "." for s in srcs} | {
                os.path.join(where, w[2:]) for w in words if w[:2] == "-I"}:
            srcs += glob.glob(os.path.join(glob.escape(d), "*.h"))
        if "{when}" in how and "SOURCE_DATE_EPOCH" not in os.environ:
            git = subprocess.run(["git", "-C", TOP, "log", "-1", "--format=%ct",
                                  "--", os.path.join("usr", "src", d0)],
                                 capture_output=True, text=True)
            if git.returncode == 0 and git.stdout.strip():
                os.environ["SOURCE_DATE_EPOCH"] = git.stdout.strip()
                os.environ["TZ"] = "UTC"
        if not os.path.isfile(p) or any(
                os.path.getmtime(s) > os.path.getmtime(p) for s in srcs):
            os.makedirs(os.path.dirname(p), exist_ok=True)
            # Without OUT/bin in PATH, where cc, as and ld are the 286's.
            # GCC looks for as and ld there.
            path = os.pathsep.join(
                d for d in os.environ.get("PATH", os.defpath).split(os.pathsep)
                if os.path.realpath(d) != os.path.realpath(out + "/bin"))
            subprocess.check_call(HOSTCC + ["-o", p] + [
                w if w.startswith("-") else os.path.join(where, w)
                for w in words], env=dict(os.environ, PATH=path))
        return p
    return p if os.path.isfile(p) else None


def quoted(text, at):
    """Whether position AT in TEXT is inside single quotes.  Inside
    quotes, ; and the other separators are not the shell's, as in jove's
    sed -e 's;SHELL;/bin/csh;'.  A command inside quotes is left alone:
    it runs only when a shell is given that text, and that shell is
    sh.py again."""
    q = False
    for c in text[:at]:
        if c == "'":
            q = not q
        elif c == "\n":
            q = False
    return q


def command(text):
    """TEXT with the directory removed from each system command."""
    return CMD.sub(lambda m: m.group(0) if quoted(text, m.start())
                   else m.group(1) + m.group(2), text)


def here(m):
    """./NAME or ../DIR/NAME, replaced by the version for the host
    if there is one."""
    path = m.group(2) + m.group(3)
    if theirs(path) or not os.path.exists(path):
        p = host(m.group(3), m.group(2))
        if p:
            return m.group(1) + p
    return m.group(0)


# refer's install runs runinv in /usr/dict/papers.  runinv runs mkey and
# inv, which are 286 programs, so tools/runinv.py does runinv's work on
# the host.
if args and os.path.basename(args[0]) == "runinv" and \
        os.path.realpath(os.getcwd()) == os.path.realpath(
            dest + "/usr/dict/papers"):
    papers = sorted(f for f in os.listdir(".") if f.startswith("R"))
    os.execvp("python3", ["python3", "-I", TOP + "/tools/runinv.py",
                          dest + "/usr/share/misc/eign", "."] + papers)
if args and not args[0].startswith("-") and os.path.isfile(args[0]):
    with open(args[0], errors="surrogateescape") as f:
        text = f.read()
    text = command(text)
    text = PATH.sub("PATH=" + out + "/bin:", NAME.sub(root, text))
    args = ["-c", text, args[0]] + args[1:]
elif len(args) >= 2 and args[0] == "-c":
    args[1] = re.sub(r"\\\n[ \t]*", " ", args[1])
    args[1] = MADE.sub(here, args[1])
    alone = ALONE.match(args[1])
    if alone and (theirs(alone.group(1)) if alone.group(1).startswith(".")
                  else theirs(dest + alone.group(1)) and not os.path.exists(
                      os.path.join(out, "bin",
                                   os.path.basename(alone.group(1))))):
        print("sh: %s is the 286's, and is not run here" % alone.group(1),
              file=sys.stderr)
        sys.exit(0)
    args[1] = command(args[1])
    args[1] = NAME.sub(root, args[1])
    args[1] = PATH.sub("PATH=" + out + "/bin:", ASSIGN.sub(
        lambda m: m.group(1) + rooted(m.group(2)), args[1]))
os.execve("/bin/sh", ["sh"] + args, dict(os.environ, LC_ALL="C"))

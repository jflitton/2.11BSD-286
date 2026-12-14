#!/usr/bin/env python3
"""Set up the tree that the system's Makefiles run in when the system is
built on the host, for tools/build/build.sh.

usage: stage.py TOP OUT

OUT/root/usr/src is a copy of the tree's usr/src.  It is a copy, not
links, because a Makefile writes files that are in the tree (a version
number, or a header that one of its own programs generates).  The copy
is kept from one build to the next along with what was built in it, as
the system's /usr/src is.  A file is copied again only if it has
changed.  The copy keeps the file's time from the tree, so make
rebuilds what depends on it.  A file that the tree no longer has is
removed.  OUT/staged lists the files copied.  The directories m and l,
where a library's Makefile puts the objects of each model, are
created, as tools/srcmk.py lists them for the system.  A GNUmakefile is
not copied: it is how a directory is built on the host, and the
host's make would read it first.  OUT/root/usr/include is the
tree's.

Each Makefile is changed as it is copied, where make itself has to find
a file of the system's:
  - /usr/include, where a file depends on a header there, becomes
    OUT/root/usr/include.
  - A directory of /usr/src in VPATH becomes the one in OUT/root.
  - An object named ./NAME.o is named by its full path instead.  The
    system's make does not look for it in VPATH.  The host's make
    drops the ./ and then does look (usr.bin/ranlib's misc.o is its own,
    not the one in ar's directory).
  - Anything else in the system's root that a target depends on (a
    library, or a file or directory that was installed) becomes the one
    in OUT/dest.  Library paths are left alone in the libraries' own
    Makefiles: those install the libraries, and do not name any library
    they are built with.
A command named by its path on the system is handled when it runs
(sh.py).  Where `make install` puts a file is left as it is: the
commands that are given such a path put the file in OUT/dest
(commands.sh).

OUT/remade lists, one per line, the directories that build.sh cleans
first.  A directory is listed if its Makefile has changed, or if it
holds a file that has changed.  For a changed file, the nearest
directory at or above it with a Makefile is listed (or that one's
parent, when the parent's own rules run make in it).  This is needed
because a Makefile need not say what a program is built from: bin's
has `${STD}:' and no more, and upstream ran make clean before make
all.  usr/src itself is never listed for a changed file.  Such a file
is one of the kernel's sources, which the kernel's own Makefile
builds.

adventure's game is made by running a.out, which reads the game's text
and writes itself out with that text loaded.  Only the 286 can run
a.out.  So on the host, adventure's Makefile builds a.out and nothing
more.  adventure's install puts what the 286 needs to make the game in
/usr/games/lib/adventure: a.out, glorkz, and a Makefile that does the
rest (adventure.mk).  The root has them there (tests/programs).
"""
import os
import re
import shutil
import sys

top, out = [os.path.abspath(a) for a in sys.argv[1:3]]
sys.path.insert(0, os.path.join(top, "tools"))
import srcmk  # noqa: E402
root = os.path.join(out, "root")
src = os.path.join(top, "usr", "src")
usrsrc = os.path.join(root, "usr", "src")
dest = os.path.join(out, "dest")

INC = re.compile(r"(?<![\w\"'=-])/usr/include(?=[/\s]|$)", re.M)
VPATH = re.compile(r"^(VPATH\s*=.*)$", re.M)
DOT = re.compile(r"(?<=[\s=])\./(?=[\w.+-]+\.o(?![\w.]))")
RULE = re.compile(r"^([^\t#=\n]*[^\t#=\n:]:)([^=\n]*)$", re.M)
SYS = re.compile(r"(?<=\s)/(?=(?:usr/(?!include|src|lib/lib)|etc/|var/|"
                 r"bin/|sbin/)\S)")
LIB = re.compile(r"(?<=[\s=])/(?=(?:usr/lib|lib)/(?:[ml]/)?(?:lib\S+\.a|"
                 r"crt0\.o)(?:\s|$))")
ADVENT = """advent:	a.out
	rm -f advent
	echo y | ./a.out
"""
ADVENTURE = """install: advent
	install -c -s -m 755 advent /usr/games/adventure
"""
KIT = """install: a.out
	install -c -s -m 755 a.out /usr/games/lib/adventure/a.out
	install -c -m 644 glorkz /usr/games/lib/adventure/glorkz
	install -c -m 644 %s /usr/games/lib/adventure/Makefile
""" % os.path.join(top, "tools", "build", "adventure.mk")


def makefile(text, rel, here):
    text = INC.sub(root + "/usr/include", text)
    text = DOT.sub(here + "/", text)
    text = VPATH.sub(lambda m: m.group(1).replace("/usr/src",
                                                  root + "/usr/src"), text)
    if rel.split("/")[0] not in ("lib", "usr.lib"):
        text = LIB.sub(dest + "/", text)
    if rel == "games/adventure":
        assert ADVENT in text and ADVENTURE in text, \
            "adventure's Makefile is not as it was"
        text = text.replace(ADVENT, "advent:\ta.out\n")
        text = text.replace(ADVENTURE, KIT)
    return RULE.sub(lambda m: m.group(1) +
                    SYS.sub(dest + "/", m.group(2)), text)


def maker(rel):
    """The directory that builds REL: REL or the nearest directory above
    it that has a Makefile, or None if that is usr/src itself.  If the
    parent's Makefile runs make in that directory from a rule of its
    own, the parent is returned instead, because the parent's rules
    build what the directory is for.  Examples are tip's aculib, and
    identd's src.  src moves the daemon up to identd, and identd's
    `identd:' rule does not build it again once it is there."""
    while rel:
        if srcmk.makefile(rel):
            up = os.path.dirname(rel)
            while up and srcmk.makefile(up) and \
                    os.path.basename(rel) in srcmk.entered(srcmk.text(up)):
                rel, up = up, os.path.dirname(up)
            return rel
        rel = os.path.dirname(rel)
    return None


def same(a, b):
    """Whether files A and B have the same contents."""
    if os.path.getsize(a) != os.path.getsize(b):
        return False
    with open(a, "rb") as f, open(b, "rb") as g:
        return f.read() == g.read()


before = set()
if os.path.exists(out + "/staged"):
    before = set(open(out + "/staged").read().split("\n")) - {""}
staged, remade = [], []
for dp, dn, fn in os.walk(src):
    dn.sort()
    rel = os.path.relpath(dp, src)
    rel = "" if rel == "." else rel
    to = os.path.join(usrsrc, rel)
    os.makedirs(to, exist_ok=True)
    for d in srcmk.models(rel):
        os.makedirs(os.path.join(usrsrc, d), exist_ok=True)
    # A link to a directory (sendmail's cf, cf.hosttable) is copied as a
    # link.  Without it, `cd cf' would fail, and `cd cf; make clean'
    # would clean the current directory.
    for f in [d for d in dn if os.path.islink(os.path.join(dp, d))]:
        s, t = os.path.join(dp, f), os.path.join(to, f)
        staged.append(os.path.join(rel, f))
        if not os.path.islink(t) or os.readlink(t) != os.readlink(s):
            if os.path.lexists(t):
                os.unlink(t)
            os.symlink(os.readlink(s), t)
    for f in sorted(fn):
        s, t = os.path.join(dp, f), os.path.join(to, f)
        name = os.path.join(rel, f)
        if f == "GNUmakefile":
            continue
        staged.append(name)
        if os.path.islink(s):
            if not os.path.islink(t) or os.readlink(t) != os.readlink(s):
                if os.path.lexists(t):
                    os.unlink(t)
                os.symlink(os.readlink(s), t)
        elif f in ("Makefile", "makefile"):
            text = open(s, errors="surrogateescape").read()
            text = makefile(text, rel, to)
            if not os.path.isfile(t) or os.path.islink(t) or \
                    open(t, errors="surrogateescape").read() != text:
                if os.path.lexists(t):
                    if name in before:
                        remade.append(rel or ".")
                    os.unlink(t)
                open(t, "w", errors="surrogateescape").write(text)
        elif not os.path.isfile(t) or os.path.islink(t) or not same(s, t):
            if os.path.lexists(t):
                if name in before and maker(rel):
                    remade.append(maker(rel))
                os.unlink(t)
            shutil.copy2(s, t)
for name in sorted(before - set(staged)):
    t = os.path.join(usrsrc, name)
    if os.path.islink(t) or os.path.lexists(t) and not os.path.isdir(t):
        os.unlink(t)
with open(out + "/staged", "w") as f:
    f.write("".join(n + "\n" for n in staged))
with open(out + "/remade", "w") as f:
    f.write("".join(d + "\n" for d in dict.fromkeys(remade)))

inc = os.path.join(root, "usr", "include")
if not os.path.lexists(inc):
    os.symlink(os.path.join(top, "usr", "include"), inc)

#!/usr/bin/env python3
"""Build a new system image for a SCSI card and write it to the card.

usage: card.py [--no-write] [--from IMAGE] CARD-IMAGE

CARD-IMAGE is the system's disk image on a card that a SCSI disk
emulator (ZuluSCSI, BlueSCSI) gives the machine, such as
/Volumes/CARD/HD0_2.11BSD.hda for SCSI ID 0.  The steps:

1. Copy CARD-IMAGE to obj/card/NAME-YYYY-MM-DD-HHMM.hda as a backup.
2. Build the system with its own tools (TOOLS=native), as the tests do
   (tests/harness/system.sh).
3. Make a new 128 MB image, obj/card/new.hda: the new root on partition
   a, 16 MB of swap on b, and the sources on d (tools/srcmk.py), which
   /etc/fstab mounts on /usr/src.  The machine's own files are carried
   over from the card's image:
   - /etc/rc.conf: each variable the card sets replaces the new file's.
   - /etc/master.passwd and /etc/group: the card's line for an account
     or group replaces the new one's, and the card's other accounts and
     groups are added.  /etc/passwd and its database are made from the
     result (tools/mkpasswd.py).
   - Other files the machine changed or added are copied (see below).
   /etc/fstab is the new one, with sd0 for wd0 and /usr/src added.
   /var/db/pkg/installed has a record of each of the system's packages,
   made from this build (tools/pkg-base.py), so that pkg upgrade
   installs the packages' fixes and new releases.  The records' version
   is the release that the build is, or that the build follows, as git
   describe names it, without the v: 0.5, or 0.5-12-gabc1234 for twelve
   commits after v0.5.  pkg sorts 0.5-12-gabc1234 after v0.5's fix
   releases, such as 0.5p1, whose fixes the build may already have, and
   before the next release.
4. Check the new image (tools/fsck.py).
5. Write the new image over CARD-IMAGE, from its start, and compare the
   two.  CARD-IMAGE keeps its place on the card and its size, so it must
   be at least 128 MB.  An image in one piece stays in one piece, and no
   other file on the card is made or deleted.  (An image that is copied
   to the card anew goes into whatever holes are free, in pieces, and a
   disk emulator has to follow the pieces.)
   Keep the new build's own root, before anything was carried into it,
   as obj/card/base.fs, and eject the card.

Which files the machine changed: obj/card/base.fs is the root of the
build this script last wrote to the card, as the build made it.  A file
the card has that differs from base.fs, or that base.fs lacks, was
changed on the machine, and is copied.  If the new build changed the
same file too, the card's copy is kept and the new build's is put beside
it as FILE.new.  For the three merged files, only what the machine
changed is carried.  (base.fs must not hold what was carried: a file
carried last time would then look unchanged, and be lost.)

Without base.fs, the first time, a file counts as the machine's if the new
root lacks the file, or the file is under /home, /root or /usr/spool/mail
and differs, or the new build's copy is empty (a log).  Another file in
/etc that differs and is not a program is the card's too, with the new
build's beside it as FILE.new.  For the three merged files, all the card's
settings and lines are carried.

With --from, the machine's files are taken from IMAGE, such as an
earlier backup, in place of the card's image.  The card is still backed
up and written.

Never carried: /dev, /tmp, /usr/tmp, /var/run, lost+found, /unix and
/unix.old, /etc/fstab, the passwd database, the spool queues and locks,
core files, and the records of the system's packages, which are the new
build's.  The sources on d are made new, not carried.

What was carried goes to obj/card/report.txt.  With --no-write the
card is only read: no backup is made and the script stops after making
obj/card/new.hda.

card.py will not run while tests/run.sh or a build is running in the same
checkout: both build obj/root/root.fs.  Another checkout, such as a git
worktree, has its own obj, so what runs there does not matter.
"""
import hashlib
import os
import re
import shutil
import subprocess
import sys
import time

TOP = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OBJ = os.path.join(TOP, "obj", "card")
WORK = os.path.join(OBJ, "work")
BASE = os.path.join(OBJ, "base.fs")
NEW = os.path.join(OBJ, "new.hda")
PROTO = os.path.join(TOP, "obj", "nbuild", "root.proto")
STAND = os.path.join(TOP, "obj", "nstand")
LOCK = os.path.join(TOP, "obj", "tests", "run.lock")
# tools/build/build.sh writes its process number here while it runs.
BUILD = os.path.join(TOP, "obj", "build.pid")
PY = [sys.executable, "-I"]
# The records of the system's packages: the new build's, never carried.
RECORDS = re.compile(r"/var/db/pkg/installed/(base|src)-")

GEOMETRY = "128,64,32"
ROOT_BLOCKS, ROOT_INODES = "48000", "4096"
SWAP_SECTORS = "32768"
SRC_BLOCKS = "64000"

SKIP_TREES = ["/dev", "/tmp", "/usr/tmp", "/var/tmp", "/var/run", "/lost+found",
              "/usr/spool/mqueue", "/usr/spool/lpd", "/usr/spool/at",
              "/usr/spool/rwho", "/usr/spool/uucp"]
SKIP_FILES = {"/unix", "/unix.old", "/etc/fstab", "/etc/passwd", "/etc/passwd.dir",
              "/etc/passwd.pag", "/etc/utmp", "/etc/nologin", "/fastboot"}
MERGED = ["/etc/rc.conf", "/etc/master.passwd", "/etc/group"]
OWN_TREES = ["/home", "/root", "/usr/spool/mail"]

report = []


def say(text):
    print("card: " + text, flush=True)


def note(text):
    report.append(text)


def fail(text):
    say(text)
    sys.exit(1)


def run(args, **kw):
    return subprocess.run(args, check=True, **kw)


def tool(name):
    return os.path.join(TOP, "tools", name)


def under(path, trees):
    return any(path == t or path.startswith(t + "/") for t in trees)


def skipped(path):
    return (path in SKIP_FILES or path in MERGED or under(path, SKIP_TREES)
            or os.path.basename(path) == "core" or RECORDS.match(path))


def sha256(path, size=None):
    """The checksum of the file PATH, or of its first SIZE bytes."""
    h = hashlib.sha256()
    left = os.path.getsize(path) if size is None else size
    with open(path, "rb") as f:
        while left > 0:
            block = f.read(min(left, 1 << 20))
            if not block:
                break
            h.update(block)
            left -= len(block)
    return h.hexdigest()


def copy_checked(src, dst):
    shutil.copyfile(src, dst)
    os.sync()
    if sha256(src) != sha256(dst):
        fail("the copy %s differs from %s" % (dst, src))


# --- Images ---------------------------------------------------------

LINE = [
    (re.compile(r"^(.*) (d) (\d+) (\d+\.\d+)$"), 4),
    (re.compile(r"^(.*) (f) (\d+) (\d+\.\d+) (\d+) ([0-9a-f]+)(?: = .*)?$"), 6),
    (re.compile(r"^(.*?) (l) (.*)$"), 3),
    (re.compile(r"^(.*) ([cb]) (\d+) (\d+\.\d+) (\d+) (\d+)$"), 6),
    (re.compile(r"^(.*) (s) (\d+) (\d+\.\d+)$"), 4),
]


def listing(image):
    """PATH -> (TYPE, ...) for partition a of IMAGE, from fsck.py -l."""
    out = run(PY + [tool("fsck.py"), "-l", image],
              capture_output=True, text=True).stdout
    entries = {}
    for line in out.splitlines():
        for pattern, n in LINE:
            m = pattern.match(line)
            if m:
                entries[m.group(1)] = m.groups()[1:n]
                break
        else:
            fail("cannot read this line of fsck.py -l: " + line)
    return entries


def extract(image, path, dst):
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    with open(dst, "wb") as f:
        run(PY + [tool("fsck.py"), "-x", path, image], stdout=f)
    return dst


def text_of(image, path):
    return run(PY + [tool("fsck.py"), "-x", path, image],
               capture_output=True).stdout.decode("latin-1")


def mode_owner(entry):
    mode, owner = entry[1], entry[2]
    return mode if owner == "0.0" else mode + ":" + owner


# --- Merging the three /etc files -----------------------------------

VAR = re.compile(r"^(#\s*)?([A-Za-z_][A-Za-z0-9_]*)=")


def rc_vars(text):
    out = {}
    for line in text.splitlines():
        m = VAR.match(line)
        if m and not m.group(1) and m.group(2) not in out:
            out[m.group(2)] = line
    return out


def merge_rc_conf(new, card, base):
    """The new rc.conf with the card's settings in place of its own."""
    want = rc_vars(card)
    if base is not None:
        was = rc_vars(base)
        want = {k: v for k, v in want.items() if was.get(k) != v}
    have = rc_vars(new)
    want = {k: v for k, v in want.items() if have.get(k) != v}
    out, done = [], set()
    for line in new.splitlines():
        m = VAR.match(line)
        if m and m.group(2) in want:
            name = m.group(2)
            if name not in done:
                out.append(want[name])
                done.add(name)
            elif not m.group(1):
                continue            # a second setting would override
            else:
                out.append(line)
        else:
            out.append(line)
    added = [k for k in want if k not in done]
    out += [want[k] for k in added]
    note("/etc/rc.conf: the card's settings: %s"
         % (" ".join(want) or "none differ"))
    return "\n".join(out) + "\n"


def by_name(text):
    out = {}
    for line in text.splitlines():
        if line and not line.startswith("#"):
            out.setdefault(line.split(":")[0], line)
    return out


def merge_lines(path, new, card, base):
    """NEW with the card's line in place of each line for the same name,
    plus the card's other lines."""
    want = by_name(card)
    if base is not None:
        was = by_name(base)
        want = {k: v for k, v in want.items() if was.get(k) != v}
    have = by_name(new)
    want = {k: v for k, v in want.items() if have.get(k) != v}
    out, done = [], set()
    for line in new.splitlines():
        name = line.split(":")[0]
        if line and not line.startswith("#") and name in want:
            out.append(want[name])
            done.add(name)
        else:
            out.append(line)
    added = [k for k in want if k not in done]
    out += [want[k] for k in added]
    changed = [k for k in want if k in done]
    note("%s: the card's lines: changed %s; added %s"
         % (path, " ".join(changed) or "none", " ".join(added) or "none"))
    return "\n".join(out) + "\n"


# --- The steps ------------------------------------------------------

def take_lock():
    os.makedirs(os.path.dirname(LOCK), exist_ok=True)
    try:
        os.mkdir(LOCK)
    except FileExistsError:
        try:
            pid = int(open(os.path.join(LOCK, "pid")).read())
            os.kill(pid, 0)
            fail("tests/run.sh is running (pid %d); wait for it" % pid)
        except (OSError, ValueError):
            shutil.rmtree(LOCK)
            os.mkdir(LOCK)
    with open(os.path.join(LOCK, "pid"), "w") as f:
        f.write("%d\n" % os.getpid())
    try:
        pid = int(open(BUILD).read())
        os.kill(pid, 0)
    except (OSError, ValueError):
        return          # no build here, or one that was killed
    shutil.rmtree(LOCK)
    fail("a build is running (pid %d); wait for it to finish" % pid)


def build(whole=False):
    """Build the system.  WHOLE is for what is published: everything is
    compiled again if a header has changed since everything last was
    (tools/build/build.sh)."""
    say("building the system with its own tools (TOOLS=native)")
    env = dict(os.environ, TOOLS="native")
    if whole:
        env["WHOLE"] = "yes"
    watcom = os.path.join(TOP, "toolchain", "openwatcom")
    if os.path.isdir(watcom):
        env["WATCOM"] = watcom
        env["PATH"] = os.path.join(watcom, "bin") + ":" + env["PATH"]
    run(["sh", "-c", 'top="$1"; . "$top/tests/harness/system.sh"; buildsys',
         "sh", TOP], env=env, cwd=TOP)
    for f in (PROTO, os.path.join(STAND, "hdboot.bin"),
              os.path.join(STAND, "mbr.bin")):
        if not os.path.exists(f):
            fail("the build did not make " + f)


def pkg_version():
    """The version of the system's packages: see step 3 above."""
    r = subprocess.run(["git", "-C", TOP, "describe", "--tags", "--match",
                        "v[0-9]*"], capture_output=True, text=True)
    v = r.stdout.strip()
    return v[1:] if r.returncode == 0 and v else "0"


def records(src):
    """Make the system's packages from the build and the sources' proto
    SRC, and their records, in WORK.  Returns {path on the system:
    record}."""
    import importlib.util
    spec = importlib.util.spec_from_file_location("pkg_base",
                                                  tool("pkg-base.py"))
    pkg_base = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(pkg_base)
    v = pkg_version()
    say("making the system's packages %s, for their records" % v)
    pkgs = os.path.join(WORK, "packages")
    pkg_base.packages(PROTO, v, pkgs)
    pkg_base.packages(src, v, pkgs, src=True)
    out = os.path.join(WORK, "records")
    pkg_base.records(pkgs, out)
    return {"/var/db/pkg/installed/" + n: os.path.join(out, n)
            for n in sorted(os.listdir(out))}


def make_image(card):
    shutil.rmtree(WORK, ignore_errors=True)
    os.makedirs(WORK)
    src = os.path.join(WORK, "src")
    run(PY + [tool("srcmk.py"), src], stdout=subprocess.DEVNULL)
    lines = open(PROTO).read().splitlines()
    lines += ["f %s 644 %s" % (p, f) for p, f in records(
        os.path.join(src, "proto")).items()]
    source = {}                         # path -> its file, for f lines
    for line in lines:
        w = line.split()
        if len(w) >= 4 and w[0] == "f":
            source[w[1]] = w[3]

    plain = os.path.join(WORK, "plain.fs")
    run(PY + [tool("mkfs.py"), "-s", ROOT_BLOCKS, "-i", ROOT_INODES,
              PROTO, plain], stdout=subprocess.DEVNULL)
    new = listing(plain)
    old = listing(card)
    base = listing(BASE) if os.path.exists(BASE) else None
    say("comparing the card's files with the new root's, %s"
        % ("and with base.fs" if base else "without base.fs (first time)"))

    carry, beside = [], []          # beside: (path, suffix, file, entry)
    for p in sorted(old):
        e = old[p]
        if skipped(p) or e[0] in "cbs" or old[p] == new.get(p):
            continue
        if re.search(r"\s", p):
            note("not carried, a space in its name: " + p)
            continue
        if p in new and new[p][0] != e[0]:
            note("not carried, a different kind of file in the new root: "
                 + p)
            continue
        if base is not None:
            if base.get(p) == e:
                continue
            carry.append(p)
            if (e[0] == "f" and p in new and p in base
                    and new[p] != base[p] and p in source):
                beside.append((p, ".new", source[p], new[p]))
        elif p not in new or under(p, OWN_TREES):
            carry.append(p)
        elif e[0] == "f" and new[p][3] == "0":
            carry.append(p)             # the machine fills it: a log
        elif (p.startswith("/etc/") and e[0] == "f"
              and int(e[1], 8) & 0o111 == 0):
            carry.append(p)
            if p in source:
                beside.append((p, ".new", source[p], new[p]))

    # The lines for what is carried, and for each directory above it
    # that the new root lacks.
    add, replace = {}, {}
    for p in carry:
        e = old[p]
        if e[0] == "d":
            line = "d %s %s" % (p, mode_owner(e))
        elif e[0] == "f":
            f = extract(card, p, os.path.join(WORK, "card" + p))
            line = "f %s %s %s" % (p, mode_owner(e), f)
        else:
            line = "l %s %s" % (p, e[1])
        (replace if p in new else add)[p] = line
        note("carried: %s %s" % (e[0], p))
        d = os.path.dirname(p)
        while d != "/" and d not in new and d not in add:
            add[d] = "d %s %s" % (d, mode_owner(old[d]))
            d = os.path.dirname(d)
    for p, suffix, f, e in beside:
        add[p + suffix] = "f %s%s %s %s" % (p, suffix, mode_owner(e), f)
        note("beside %s: %s%s, %s" % (p, p, suffix,
             "the new build's" if suffix == ".new" else "the card's"))

    # The merged files, and the files made from them.
    etc = os.path.join(WORK, "etc")
    os.makedirs(etc)
    base_text = (lambda p: text_of(BASE, p)) if base else (lambda p: None)
    merged = {
        "/etc/rc.conf": merge_rc_conf(open(source["/etc/rc.conf"]).read(),
                                      text_of(card, "/etc/rc.conf"),
                                      base_text("/etc/rc.conf")),
        "/etc/master.passwd": merge_lines(
            "/etc/master.passwd", open(source["/etc/master.passwd"]).read(),
            text_of(card, "/etc/master.passwd"),
            base_text("/etc/master.passwd")),
        "/etc/group": merge_lines(
            "/etc/group", open(source["/etc/group"]).read(),
            text_of(card, "/etc/group"), base_text("/etc/group")),
    }
    fstab = re.sub(r"/dev/wd0", "/dev/sd0", open(source["/etc/fstab"]).read())
    if "/usr/src" not in fstab:
        fstab += "/dev/sd0d\t/usr/src\tufs\trw\t\t1\t2\n"
    merged["/etc/fstab"] = fstab
    for p, text in merged.items():
        with open(os.path.join(WORK, p.lstrip("/")), "w",
                  encoding="latin-1") as f:
            f.write(text)
    run(PY + [tool("mkpasswd.py"), os.path.join(etc, "master.passwd"), etc])
    made = {p: os.path.join(WORK, p.lstrip("/")) for p in
            list(merged) + ["/etc/passwd", "/etc/passwd.dir",
                            "/etc/passwd.pag"]}

    # Replaced lines stay where they were, so that a directory still
    # comes before what is in it; added ones go at the end, each
    # directory before what is in it.
    out = []
    for line in lines:
        w = line.split()
        if len(w) >= 2 and w[1] in replace:
            line = replace[w[1]]
        elif len(w) >= 4 and w[0] == "f" and w[1] in made:
            w[3] = made[w[1]]
            line = " ".join(w)
        out.append(line)
    extra = sorted(add.values(),
                   key=lambda l: (l.split()[1].count("/"), l.split()[1]))
    proto = os.path.join(WORK, "root.proto")
    with open(proto, "w") as f:
        f.write("\n".join(out + extra) + "\n")

    say("making the file systems and the disk image")
    root = os.path.join(WORK, "root.fs")
    run(PY + [tool("mkfs.py"), "-s", ROOT_BLOCKS, "-i", ROOT_INODES,
              proto, root], stdout=subprocess.DEVNULL)
    run(PY + [tool("mkfs.py"), "-s", SRC_BLOCKS,
              "-t", str(int(time.time()) - 2 * 86400),
              os.path.join(src, "proto"), os.path.join(WORK, "src.fs")],
        stdout=subprocess.DEVNULL)
    if os.path.exists(NEW):
        os.remove(NEW)
    run(PY + [tool("mkdisk.py"), "-t", "scsi", "-g", GEOMETRY, "-p",
              "-b", os.path.join(STAND, "hdboot.bin"),
              "-m", os.path.join(STAND, "mbr.bin"), NEW,
              "a=" + root, "b=swap:" + SWAP_SECTORS,
              "d=" + os.path.join(WORK, "src.fs")],
        stdout=subprocess.DEVNULL)
    run(PY + [tool("fsck.py"), NEW])
    run(PY + [tool("fsck.py"), "-p", "d", NEW])


def mount_point(path):
    path = os.path.abspath(path)
    while not os.path.ismount(path):
        path = os.path.dirname(path)
    return path


def check_room(card, size):
    """Stop unless SIZE bytes fit in the image that is on the card."""
    if os.path.getsize(card) < size:
        fail("%s has %d bytes, and the new image has %d: put a longer image "
             "on the card first" % (card, os.path.getsize(card), size))


def overwrite(src, dst):
    """Copy SRC over the start of the file DST, which stays where it is."""
    # macOS may note who wrote a file in a second file, ._NAME, on a card
    # that has no place for the note.  It makes ._NAME as the file is
    # opened, so ._NAME can go at once, unless it was there before.
    d, name = os.path.split(dst)
    beside = os.path.join(d, "._" + name)
    had = os.path.exists(beside)
    with open(src, "rb") as f, open(dst, "r+b") as g:
        if not had and os.path.exists(beside):
            os.remove(beside)
        shutil.copyfileobj(f, g, 1 << 20)
        g.flush()
        os.fsync(g.fileno())


def write(card):
    say("writing the image to the card")
    size = os.path.getsize(NEW)
    check_room(card, size)
    overwrite(NEW, card)
    os.sync()
    if sha256(card, size) != sha256(NEW):
        fail("the image on the card differs from obj/card/new.hda")
    shutil.copyfile(os.path.join(WORK, "plain.fs"), BASE)
    vol = mount_point(card)
    if subprocess.run(["diskutil", "eject", vol],
                      stdout=subprocess.DEVNULL).returncode != 0:
        say("written and checked, but %s would not eject: eject it in "
            "the Finder" % vol)
        return
    say("written, checked, and %s ejected" % vol)


def main():
    args = sys.argv[1:]
    write_it, source = True, None
    while args and args[0].startswith("--"):
        if args[0] == "--no-write":
            write_it = False
            args = args[1:]
        elif args[0] == "--from" and len(args) > 1:
            source = os.path.abspath(args[1])
            args = args[2:]
        else:
            break
    if source is not None and not os.path.isfile(source):
        fail("no image " + source)
    if len(args) != 1:
        sys.exit(__doc__.split("\n\n")[1])
    card = os.path.abspath(args[0])
    if not os.path.isfile(card):
        fail("no image " + card)
    if write_it:
        c, h, s = map(int, GEOMETRY.split(","))
        check_room(card, c * h * s * 512)
    os.makedirs(OBJ, exist_ok=True)
    take_lock()
    try:
        image = card
        if write_it:
            stem, ext = os.path.splitext(os.path.basename(card))
            backup = os.path.join(OBJ, "%s-%s%s" % (
                stem, time.strftime("%Y-%m-%d-%H%M"), ext))
            say("backing up the card's image to " + backup)
            copy_checked(card, backup)
            image = backup
        build()
        make_image(source or image)
        with open(os.path.join(OBJ, "report.txt"), "w") as f:
            f.write("\n".join(report) + "\n")
        n = sum(1 for r in report if r.startswith("carried: "))
        say("carried %d files and directories from the card; the list is "
            "in obj/card/report.txt" % n)
        for r in report:
            if not r.startswith("carried: "):
                say(r)
        if write_it:
            write(card)
        else:
            say("made obj/card/new.hda; the card was not written")
    finally:
        shutil.rmtree(LOCK, ignore_errors=True)


if __name__ == "__main__":
    main()

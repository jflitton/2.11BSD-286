#!/usr/bin/env python3
"""Make a release: a disk image of the system, and an 86Box machine that
runs it.

usage: release.py [--snapshot] [--packages] [--all] VERSION

VERSION is the release's git tag, such as v0.1.  HEAD must be that tag,
with nothing changed or added, unless --snapshot is given, which is for
trying the script out.  With --packages, only steps 1 and 2's packages
are made: for a fix between releases, such as v0.1p1 (docs/release.md).
With --all, every one of the system's packages gets the release's version,
and not only those that changed.
The steps:

1. Build the system with its own tools (TOOLS=native), as tools/card.py
   and the tests do.
2. Make a 128 MB SCSI disk image laid out as tools/card.py lays out a
   card's: the root on sd0a, 16 MB of swap on sd0b, and the sources on
   sd0d, which /etc/fstab mounts on /usr/src (tools/srcmk.py).  The
   root differs from the build's in these files:
   - /etc/fstab names sd0 and mounts /usr/src;
   - /etc/rc.conf gives the machine the name pc286 and the address that
     86Box's own network (SLiRP) expects, 10.0.2.15, with 10.0.2.2 as
     the gateway;
   - /etc/hosts names pc286;
   - /etc/resolv.conf is added: it names SLiRP's name server, 10.0.2.3.
     The C library asks that server, and reads /etc/hosts for a name
     the server does not find, such as pc286;
   - /var/db/find.codes, which find NAME searches, lists the names on
     the disk, as updatedb would when /usr/adm/weekly runs it
     (tools/findcodes.py).  The build's is empty, as upstream's is.
   - /var/db/pkg/installed has a record of each of the system's
     packages, as if pkg had installed them from its server.
   The system's packages, for the VERSION without its v, are made from the
   build's root and the sources, into obj/release/packages
   (tools/pkg-base.py).  A release candidate's packages, for v1.0-rc1,
   have the version 1.0~rc1.  A package whose files are the same as in its
   newest version on pkg's server is that newest version, unchanged,
   unless --all was given.  pkg's own package is there too: the server's,
   unless this pkg has another version (PKG_VERSION).  Each
   of the files the release's root changes must be one the packages leave
   to the system to change (a config file), or pkg check would find it
   changed.
3. Boot a copy of the image on the machine the release describes, log in
   as root on the serial port and over telnet, look up names, check that
   pkg finds nothing to upgrade on a server that has this release's
   packages, which this script is for the occasion, check the files of every package installed (pkg check), look up a
   file in find's database, check /etc/sudoers with visudo, and halt.
   The machine is the test harness's with CPU=at (tests/harness/
   86box-at.cfg, written by runtest.py's machine_config): a GW-286CT
   GEAR, an AT clone at 25 MHz with a 287 and 16 MB, with an Adaptec
   AHA-1542CF with the disk at SCSI id 0 and an 8-bit NE2000 on SLiRP.
4. Make the diskettes that install the system on a machine with nothing
   on its disk (docs/install.md): boot a copy of the image on the
   test harness's PS/2 with CPU=fast, once with a never-formatted
   1.2 MB diskette in its second drive and once with a 1.44 MB one, and
   have the system format each diskette and make it an install diskette
   with buildmini.  Both diskettes must check clean and begin with the
   boot block, and so must the miniroot on each.
5. Make the base diskettes, from which the install diskette installs the
   system on a machine with no network card: the base- packages of step 2,
   pkg's own, mtools, nroff and the compiler, divided among 1.2 MB and
   1.44 MB diskettes (tools/pkg-diskettes.py).  Their list of packages is signed with the
   key in .env, which must therefore be there.  Then have a machine with
   no network card install the system from each size's diskettes, start
   from its hard disk, and check every file (tests/flinstall).
6. Write obj/release/2.11BSD-286-VERSION.zip.  It holds one directory,
   2.11BSD-286-VERSION, which 86Box opens as a machine: 86box.cfg, the
   machine's CMOS memory in nvr/, the disk image as it was before step 3,
   and README.txt.  The diskettes are
   obj/release/2.11BSD-286-VERSION-install-1.2.img and -1.44.img, and
   -base1-1.2.img, -base1-1.44.img and the rest.  The SHA-256 of the zip
   and of each diskette go in
   obj/release/2.11BSD-286-VERSION.sha256, which shasum -a 256 -c
   checks.  The release's notes,
   obj/release/2.11BSD-286-VERSION.notes.md, are README.txt with each
   paragraph and list item on one line, as GitHub shows them.
   README.txt links to docs/install.md and docs/reporting.md at the tag,
   on the web, at the address of git's origin.

Publishing the release is a separate step (docs/release.md).
"""
import contextlib
import functools
import hashlib
import http.server
import importlib.util
import os
import re
import shutil
import subprocess
import sys
import threading
import time
import zipfile

TOP = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


card = load("card", os.path.join(TOP, "tools", "card.py"))
card.say = lambda text: print("release: " + text, flush=True)
runtest = load("runtest", os.path.join(TOP, "tests", "harness", "runtest.py"))
pkg_base = load("pkg_base", os.path.join(TOP, "tools", "pkg-base.py"))
pkg_diskettes = load("pkg_diskettes",
                     os.path.join(TOP, "tools", "pkg-diskettes.py"))

OUT = os.path.join(TOP, "obj", "release")
WORK = os.path.join(OUT, "work")
DISK = "HD0_2.11BSD-286.hda"
GEOMETRY = (128, 64, 32)                # as card.GEOMETRY
SCSI = "scsi:330:11:5:0:DC000"          # port, irq, dma, id, BIOS
NET = ("ne2k8", 0x300, 3)               # the card, its port and irq
TELNET = 2323                           # the host's port for telnet
ADDRESS, GATEWAY, NAME = "10.0.2.15", "10.0.2.2", "pc286"
DOMAIN, DNS = "home.arpa", "10.0.2.3"   # SLiRP's name server
CPU = "at"                              # runtest.py's machine
DISKETTES = (("1.2", 1228800), ("1.44", 1474560))   # the install diskettes
NVR = "gw286ct.nvr"                     # that machine's CMOS memory
KEY = os.path.join(TOP, ".env")         # signs the base diskettes' list


def check_tree(version):
    """HEAD must be the tag VERSION, and the tree must be as committed."""
    def git(*args):
        return subprocess.run(["git"] + list(args), cwd=TOP, text=True,
                              capture_output=True)
    if git("status", "--porcelain").stdout.strip():
        card.fail("the tree has changes or new files; commit them first, "
                  "or give --snapshot")
    tag = git("rev-parse", "-q", "--verify", version + "^{commit}")
    head = git("rev-parse", "HEAD")
    if tag.returncode != 0:
        card.fail("there is no tag %s; tag the commit to release" % version)
    if tag.stdout != head.stdout:
        card.fail("HEAD is not %s; check the tag out first" % version)


def release_files(made):
    """Write the files the release's root differs in into MADE.  Returns
    {path on the system: file} for the files the build's root has, and
    the same for the files the build's root lacks."""
    dest = os.path.join(TOP, "obj", "nbuild", "dest")
    files = {}
    new = {}

    fstab = re.sub(r"/dev/wd0", "/dev/sd0",
                   open(os.path.join(dest, "etc", "fstab")).read())
    if "/usr/src" not in fstab:
        fstab += "/dev/sd0d\t/usr/src\tufs\trw\t\t1\t2\n"
    files["/etc/fstab"] = fstab

    rc = open(os.path.join(dest, "etc", "rc.conf")).read()
    for var, value in (("hostname", NAME), ("address", ADDRESS),
                       ("gateway", GATEWAY)):
        rc, n = re.subn(r"(?m)^# %s=.*$" % var, "%s=%s" % (var, value), rc)
        if n != 1:
            card.fail("rc.conf has no commented-out %s line to set" % var)
    rc = rc.replace("hostname=" + NAME,
                    "# Set for 86Box's network, SLiRP.  On another network,\n"
                    "# run netsetup.\n"
                    "hostname=" + NAME, 1)
    files["/etc/rc.conf"] = rc

    hosts = open(os.path.join(dest, "etc", "hosts")).read()
    files["/etc/hosts"] = hosts + "%s\t%s.%s %s\n" % (ADDRESS, NAME, DOMAIN, NAME)

    new["/etc/resolv.conf"] = (
        "# The name server, which netsetup sets.  A name it does not find\n"
        "# is looked up in /etc/hosts.\n"
        "nameserver %s\n" % DNS)

    def write(texts):
        out = {}
        for path, text in texts.items():
            f = os.path.join(made, path.lstrip("/").replace("/", "_"))
            with open(f, "w") as fh:
                fh.write(text)
            out[path] = f
        return out
    return write(files), write(new)


def pkg_version(version):
    """The system's packages' version for the release VERSION: v0.6 is
    0.6.  A release candidate's, v1.0-rc1, is 1.0~rc1, because pkg puts
    1.0~rc1 before 1.0, and both 1.0-rc1 and 1.0rc1 after it."""
    if not re.match(r"v[0-9]", version):
        return version
    return re.sub(r"-rc(?=[0-9])", "~rc", version[1:])


def made_version(name):
    """The version of the package NAME in OUT/packages.  A package keeps
    the server's version when its files are the same as the server's,
    so it has the release's version only if it changed since then."""
    for f in os.listdir(os.path.join(OUT, "packages")):
        m = re.match(r"%s-([0-9][^-]*)\.pkg$" % re.escape(name), f)
        if m:
            return m.group(1)
    card.fail("there is no %s package in obj/release/packages" % name)


def packages(version, src, all):
    """Make the system's packages for VERSION into OUT/packages, from
    the build's root and the sources' proto SRC, and their records into
    WORK/records.  With ALL, those that did not change get VERSION too.
    Returns {path on the system: record}."""
    card.say("fetching the system's packages from pkg's server")
    previous = os.path.join(WORK, "previous")
    pkg_base.previous(previous, pkg_version(version))
    card.say("making the system's packages")
    out = os.path.join(OUT, "packages")
    shutil.rmtree(out, ignore_errors=True)
    pkg_base.packages(card.PROTO, pkg_version(version), out, previous, all=all)
    pkg_base.packages(src, pkg_version(version), out, previous, src=True, all=all)
    records = os.path.join(WORK, "records")
    pkg_base.records(out, records)
    own_package(previous)
    return {"/var/db/pkg/installed/" + n: os.path.join(records, n)
            for n in sorted(os.listdir(records))}


def own_package(previous):
    """Put pkg's own package in OUT/packages: the one in PREVIOUS, if that
    is this pkg's version, or else a new one."""
    made = os.path.join(WORK, "pkg")
    os.makedirs(made)
    card.run(card.PY + [card.tool("pkg-self.py"), "package",
                        os.path.join(TOP, "obj", "nbuild", "dest"), made],
             stdout=subprocess.DEVNULL)
    (name,) = os.listdir(made)
    path = os.path.join(made, name)
    there = os.path.join(previous, name)
    if os.path.exists(there):
        if pkg_base.contents(there) != pkg_base.contents(path):
            card.say("the server's %s is not the same as this pkg, and the "
                     "release keeps the server's; for a change to pkg to go "
                     "out, give it a new PKG_VERSION" % name)
        path = there
    shutil.copyfile(path, os.path.join(OUT, "packages", name))


def repository(top):
    """Make the directory TOP a repository of the packages in
    OUT/packages, signed with the key that signs the server's."""
    shutil.rmtree(top, ignore_errors=True)
    shutil.copytree(os.path.join(OUT, "packages"), os.path.join(top, "All"))
    card.run(card.PY + [card.tool("pkg-repo.py"), "index", top, KEY],
             stdout=subprocess.DEVNULL)


class Files(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *args):
        pass


@contextlib.contextmanager
def served(top):
    """Serve the files in TOP over HTTP while the with statement runs.
    Gives the address, as a machine on SLiRP's network has it."""
    server = http.server.ThreadingHTTPServer(
        ("127.0.0.1", 0), functools.partial(Files, directory=top))
    threading.Thread(target=server.serve_forever, daemon=True).start()
    try:
        yield "http://%s:%d/" % (GATEWAY, server.server_address[1])
    finally:
        server.shutdown()


def make_image(image, version, all):
    shutil.rmtree(WORK, ignore_errors=True)
    os.makedirs(WORK)
    src = os.path.join(WORK, "src")
    card.run(card.PY + [card.tool("srcmk.py"), src], stdout=subprocess.DEVNULL)
    made, new = release_files(WORK)
    codes = os.path.join(WORK, "find.codes")
    open(codes, "wb").close()
    made["/var/db/find.codes"] = codes
    records = packages(version, os.path.join(src, "proto"), all)
    lines = []
    for line in open(card.PROTO).read().splitlines():
        w = line.split()
        if len(w) >= 2 and (w[1] in new or w[1] in records):
            card.fail("the root already has " + w[1])
        if len(w) >= 4 and w[0] == "f" and w[1] in made:
            if not pkg_base.is_config(pkg_base.pkg_build.Member(
                    w[1].lstrip("/"), "f", src=w[3])):
                card.fail("%s is not a config file of the system's "
                          "packages (tools/pkg-base.py): pkg check would "
                          "find it changed" % w[1])
            w[3] = made.pop(w[1])
            line = " ".join(w)
        lines.append(line)
    if made:
        card.fail("the root has no " + ", ".join(sorted(made)))
    lines += ["f %s 644 %s" % (path, f) for path, f in sorted(new.items())]
    lines += ["f %s 644 %s" % (path, f) for path, f in records.items()]
    proto = os.path.join(WORK, "root.proto")
    with open(proto, "w") as f:
        f.write("\n".join(lines) + "\n")

    card.say("making the file systems and the disk image")
    root = os.path.join(WORK, "root.fs")

    def make_root():
        card.run(card.PY + [card.tool("mkfs.py"), "-s", card.ROOT_BLOCKS,
                            "-i", card.ROOT_INODES, proto, root],
                 stdout=subprocess.DEVNULL)
    make_root()
    card.run(card.PY + [card.tool("mkfs.py"), "-s", card.SRC_BLOCKS,
                        "-t", str(int(time.time()) - 2 * 86400),
                        os.path.join(src, "proto"),
                        os.path.join(WORK, "src.fs")],
             stdout=subprocess.DEVNULL)
    # find's database lists the names in both file systems, so it can
    # only be made from them.  The root is then made again with it; its
    # names stay the same.
    card.run(card.PY + [card.tool("findcodes.py"), codes, root,
                        "/usr/src=" + os.path.join(WORK, "src.fs")])
    make_root()
    card.run(card.PY + [card.tool("mkdisk.py"), "-t", "scsi",
                        "-g", "%d,%d,%d" % GEOMETRY, "-p",
                        "-b", os.path.join(card.STAND, "hdboot.bin"),
                        "-m", os.path.join(card.STAND, "mbr.bin"), image,
                        "a=" + root, "b=swap:" + card.SWAP_SECTORS,
                        "d=" + os.path.join(WORK, "src.fs")],
             stdout=subprocess.DEVNULL)
    card.run(card.PY + [card.tool("fsck.py"), image])
    card.run(card.PY + [card.tool("fsck.py"), "-p", "d", image])


def boot(image):
    """Boot a copy of IMAGE, log in on the serial port and over telnet,
    look at the network and the disks, have pkg compare the system with a
    repository of the release's packages, look up a file in find's
    database, check /etc/sudoers with visudo, and halt."""
    card.say("booting the image on the release's machine")
    copy = os.path.join(WORK, "boot.hda")
    shutil.copyfile(image, copy)
    hd = "%s,%d,%d,%d,%s" % ((copy,) + GEOMETRY + (SCSI,))
    net = "%s:%x:%d" % NET
    env = dict(os.environ, CPU=CPU, TIMEOUT=os.environ.get("TIMEOUT", "3600"))
    packages = os.path.join(WORK, "repository")
    repository(packages)
    # The resolver waits a few seconds for the name server's answer.  The
    # harness runs the machine several times faster than real time, so a
    # slow answer from the host's name server can take longer than that
    # here; the second try finds the answer in the host's cache.
    with served(packages) as url:
        card.run(card.PY + [
            os.path.join(TOP, "tests", "harness", "runtest.py"),
            "--hd", hd, "--until", "halting", "--net", net,
            "--term", "vt100:80x24",
            "--type", "login: ", "root",
            "--telnet", "login: ", "root",
            "--telnet", "# ", 'echo "over""-telnet" `hostname`; exit',
            "--type", "# ", 'ping -c 1 %s; ping -c 1 localhost; ping -c 1 '
                            'example.com || ping -c 1 example.com' % NAME,
            # The repository has the image's own packages: pkg version marks
            # each one =, and there is nothing to upgrade.
            "--type", "# ", 'echo "server %s" > /etc/pkg.conf; pkg update; '
                            'pkg info; pkg version; pkg upgrade -y' % url,
            "--type", "# ", 'pkg check -a; echo "pkg-""check $?"',
            "--type", "# ", 'hostname; ifconfig ne0; netstat -rn; df; '
                            'find resolv.conf; visudo -c; '
                            'echo "@ex""it 00"; sync; halt',
            "--boot", "release"], env=env, cwd=TOP)
    out = os.path.join(TOP, "obj", "tests", "release")
    for name, wants in (
            ("serial.txt", ("^%s\\r?$" % NAME,
                            "inet %s netmask 0xffffff00" % re.escape(ADDRESS),
                            r"default +%s" % re.escape(GATEWAY),
                            r"/dev/sd0d .* /usr/src",
                            r"PING %s\.%s \(%s\)" % (NAME, re.escape(DOMAIN),
                                                    re.escape(ADDRESS)),
                            r"PING localhost\S* \(127\.0\.0\.1\)",
                            r"PING example\.com \(",
                            r"main repository update completed\. \d+ "
                            r"packages? processed\.",
                            r"^pkg-\S+ +Installs software from packages\r?$",
                            r"^base-runtime-%s +" % re.escape(
                                made_version("base-runtime")),
                            r"^pkg-check 0\r?$",
                            r"^pkg-\S+ +=\r?$",
                            r"^Your packages are up to date\.\r?$",
                            r"^/etc/resolv\.conf\r?$",
                            r"^/etc/sudoers: parsed OK\r?$", "halting")),
            ("telnet.txt", ("^over-telnet %s" % NAME,))):
        text = open(os.path.join(out, name), errors="replace").read()
        for want in wants:
            if not re.search(want, text, re.M):
                card.fail("no %r in what the system wrote (obj/tests/"
                          "release/%s)" % (want, name))


def diskettes(image):
    """Have the system on a copy of IMAGE make the diskettes that install
    the system, in WORK.  Returns their names there."""
    copy = os.path.join(WORK, "mini.hda")
    hd = "%s,%d,%d,%d,%s" % ((copy,) + GEOMETRY + (SCSI,))
    env = dict(os.environ, CPU="fast",
               TIMEOUT=os.environ.get("TIMEOUT", "1800"))
    made = []
    for name, size in DISKETTES:
        card.say("making the %s MB diskette that installs the system" % name)
        shutil.copyfile(image, copy)
        disk = os.path.join(WORK, "install-%s.img" % name)
        with open(disk, "wb") as f:
            f.write(b"\xa5" * size)
        boot = "release-mini" + name
        card.run(card.PY + [
            os.path.join(TOP, "tests", "harness", "runtest.py"),
            "--hd", hd, "--fdb", disk, "--until", "halting",
            "--type", "login: ", "root",
            "--type", "# ", '{ /usr/sbin/flformat /dev/rfl1 && sh '
                            '/usr/src/sys/i286stand/buildmini fl1; } '
                            '< /dev/null > /tmp/out 2>&1; '
                            'echo "mini: ma""de $?"',
            "--type", "mini: made", 'sed "s/^#/:/" /tmp/out; '
                                    'echo "@ex""it 00"; sync; halt',
            "--boot", boot], env=env, cwd=TOP)
        serial = os.path.join(TOP, "obj", "tests", boot, "serial.txt")
        if not re.search(r"(?m)^mini: made 0",
                         open(serial, errors="replace").read()):
            card.fail("the system did not make the %s MB diskette (%s)"
                      % (name, os.path.relpath(serial, TOP)))
        card.run(card.PY + [card.tool("fsck.py"), disk])
        with open(disk, "rb") as f, open(os.path.join(
                card.STAND, "flboot.bin"), "rb") as b:
            if f.read(512) != b.read():
                card.fail("the %s MB diskette does not begin with the boot "
                          "block" % name)
        mini = os.path.join(WORK, "miniroot.fs")
        with open(mini, "wb") as f:
            card.run(card.PY + [card.tool("fsck.py"), "-x", "/miniroot",
                                disk], stdout=f)
        card.run(card.PY + [card.tool("fsck.py"), mini])
        memtest = os.path.join(WORK, "memtest")
        with open(memtest, "wb") as f:
            card.run(card.PY + [card.tool("fsck.py"), "-x", "/memtest",
                                disk], stdout=f)
        with open(memtest, "rb") as f, open(os.path.join(
                card.STAND, "memtest"), "rb") as m:
            if f.read() != m.read():
                card.fail("the %s MB diskette's /memtest is not the one "
                          "built" % name)
        made.append(disk)
    return made


def base_diskettes(version):
    """Make the base diskettes in WORK, from the packages in OUT/packages.
    Returns their names there."""
    card.say("making the base diskettes")
    d = os.path.join(OUT, "packages")
    paths = [os.path.join(d, f) for f in sorted(os.listdir(d))]
    names = pkg_diskettes.make(pkg_version(version),
                               os.path.join(card.STAND, "flboot.bin"), KEY,
                               WORK, paths)
    return [os.path.join(WORK, n) for n in names]


def install():
    """Have a machine with no network card install the system from the
    diskettes in WORK, of each size (tests/flinstall)."""
    for size, _ in DISKETTES:
        card.say("installing the system from the %s MB diskettes" % size)
        card.run(["sh", os.path.join(TOP, "tests", "flinstall", "run.sh")],
                 env=dict(os.environ, TOOLS="native", BUILT="native",
                          SIZE=size, DISKETTES=WORK + os.sep),
                 cwd=TOP)


def machine(version):
    """The 86Box configuration the release ships, as text."""
    runtest.HD = (DISK,) + GEOMETRY + (SCSI,)
    runtest.HD2 = None
    runtest.NET = NET + (TELNET,)
    runtest.FD = [None, None]
    runtest.TAPES = []
    runtest.LPT = False
    os.environ["CPU"] = CPU
    cfg = runtest.machine_config(None, "", path=os.path.basename)
    head = (
        "; 2.11BSD for the 286, %s.  A GW-286CT GEAR, an AT clone with the\n"
        "; C&T SCAT chipset: a 25 MHz 286 with a 287 and 16 MB, VGA, an\n"
        "; Adaptec AHA-1542CF with the system's disk at SCSI id 0, and an\n"
        "; 8-bit NE2000 on 86Box's own network, SLiRP.  The host's port %d\n"
        "; is the machine's telnet port.  nvr/ is the machine's CMOS memory:\n"
        "; without it the BIOS stops and asks for its setup.\n"
        % (version, TELNET))
    return head + cfg[cfg.index("\n[") + 1:]


NUMBERS = {2: "two", 3: "three", 4: "four", 5: "five", 6: "six"}
README = """\
2.11BSD for the 286, {version}
{rule}

2.11BSD UNIX, at upstream's patch level 500, ported to the Intel 80286
in protected mode, on a disk that is ready to run.

What is here
------------

- `{disk}`: a 128 MB SCSI disk. Partition `a` is the root
  (48 MB), `b` is swap (16 MB), and `d` holds the system's sources
  (64 MB), mounted on `/usr/src`.
- `86box.cfg` and `nvr/`: the machine for 86Box.

Beside the zip:

- `{mini144}` and `{mini12}`: the install
  diskette, of 1.44 MB and of 1.2 MB. It starts a machine with nothing on
  its disk, and installs the system over the network or from the base
  diskettes. Typed at its `:` prompt, `memtest` tests the machine's memory
  instead, and `unix -h` installs from a terminal on the first serial
  port, with no monitor needed.
- `{base144}` to `{last144}`, and the same with `1.2`: the {bases} base
  diskettes, of 1.44 MB and of 1.2 MB. They hold the system, for a machine
  with no network card. The last one holds the C compiler alone, so you
  can do without it if you don't want the compiler.
- `{sums}`: the SHA-256 of the zip and of each diskette, for
  `shasum -a 256 -c`.

Installing
----------

How to run it in 86Box, install it in QEMU, put it on a SCSI disk or a
ZuluSCSI or BlueSCSI card, or install it over the network or from
diskettes, and what to do after:

{install}

The rest of the documentation is in the repository's `docs` directory.

Reporting a problem
-------------------

If something doesn't work, or if the system runs on your real machine,
please report it. This page explains how:

{report}
"""


def web():
    """The repository's address on the web, from git's origin: an
    https URL as it is, and a host:path one as https://host/path."""
    url = subprocess.run(["git", "remote", "get-url", "origin"], cwd=TOP,
                         text=True, capture_output=True,
                         check=True).stdout.strip()
    url = re.sub(r"^(?:ssh://)?git@([^:/]+)[:/]", r"https://\1/", url)
    return re.sub(r"\.git$", "", url)


def unwrap(text):
    """text with each paragraph and list item on one line.  GitHub breaks
    the lines of a release's notes where the text breaks them."""
    out = []
    for line in text.split("\n"):
        if (not out or not line.strip() or not out[-1].strip()
                or re.match(r"(-|\d+\.) ", line)
                or re.fullmatch(r"[-=]+", line)
                or re.fullmatch(r"[-=]+", out[-1])):
            out.append(line)
        else:
            out[-1] += " " + line.strip()
    return "\n".join(out)


def package(version, image, disks):
    name = "2.11BSD-286-" + version
    minis = {}
    for disk in disks:
        mini = "%s-%s" % (name, os.path.basename(disk))
        os.replace(disk, os.path.join(OUT, mini))
        minis[os.path.basename(disk)] = mini
    d = os.path.join(OUT, name)
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(os.path.join(d, "nvr"))
    with open(os.path.join(d, "86box.cfg"), "w") as f:
        f.write(machine(version))
    shutil.copyfile(os.path.join(TOP, "tests", "harness", NVR),
                    os.path.join(d, "nvr", NVR))
    os.replace(image, os.path.join(d, DISK))
    title = "2.11BSD for the 286, " + version
    install = "%s/blob/%s/docs/install.md" % (web(), version)
    bases = sorted(m for m in minis if re.match(r"base\d+-1\.44", m))
    report = "%s/blob/%s/docs/reporting.md" % (web(), version)
    readme = README.format(version=version, rule="=" * len(title),
                           disk=DISK, install=install, report=report,
                           sums=name + ".sha256",
                           mini144=minis["install-1.44.img"],
                           mini12=minis["install-1.2.img"],
                           base144=minis[bases[0]], last144=bases[-1],
                           bases=NUMBERS.get(len(bases), len(bases)))
    with open(os.path.join(d, "README.txt"), "w") as f:
        f.write(readme)
    with open(os.path.join(OUT, name + ".notes.md"), "w") as f:
        f.write(unwrap(readme))
    card.say("writing %s.zip" % name)
    z = os.path.join(OUT, name + ".zip")
    if os.path.exists(z):
        os.remove(z)
    with zipfile.ZipFile(z, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as zf:
        for sub in ("README.txt", "86box.cfg", "nvr/" + NVR, DISK):
            zf.write(os.path.join(d, sub), name + "/" + sub)
    old = z + ".sha256"         # the zip's own, as releases to v0.5 had
    if os.path.exists(old):
        os.remove(old)
    files = [z] + [os.path.join(OUT, m) for m in sorted(minis.values())]
    with open(os.path.join(OUT, name + ".sha256"), "w") as f:
        for path in files:
            f.write("%s  %s\n" % (sha256(path), os.path.basename(path)))
    return z


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def fix(version, all):
    """Make the system's packages alone, for a fix between releases."""
    shutil.rmtree(WORK, ignore_errors=True)
    os.makedirs(WORK)
    src = os.path.join(WORK, "src")
    card.run(card.PY + [card.tool("srcmk.py"), src], stdout=subprocess.DEVNULL)
    packages(version, os.path.join(src, "proto"), all)
    out = os.path.join(OUT, "packages")
    new = sorted(f for f in os.listdir(out)
                 if f.endswith("-%s.pkg" % pkg_version(version)))
    print("%d of the system's packages are new, in %s:" % (
        len(new), os.path.relpath(out, TOP)))
    for f in new + [f for f in os.listdir(out) if f.startswith("pkg-")]:
        print("    " + f)


def main():
    args = sys.argv[1:]
    flags = []
    while args and args[0] in ("--snapshot", "--packages", "--all"):
        flags.append(args.pop(0))
    if len(args) != 1 or not re.match(r"^[A-Za-z0-9][A-Za-z0-9._-]*$", args[0]):
        sys.exit(__doc__)
    version = args[0]
    if "--packages" not in flags and not os.path.exists(KEY):
        card.fail("there is no .env with the key that signs the base "
                  "diskettes' list (docs/release.md)")
    if "--snapshot" not in flags:
        check_tree(version)
    card.take_lock()
    try:
        card.build(whole=True)
        os.makedirs(OUT, exist_ok=True)
        if "--packages" in flags:
            fix(version, "--all" in flags)
            return
        image = os.path.join(OUT, DISK)
        make_image(image, version, "--all" in flags)
        boot(image)
        disks = diskettes(image) + base_diskettes(version)
        install()
        z = package(version, image, disks)
    finally:
        shutil.rmtree(card.LOCK, ignore_errors=True)
    shutil.rmtree(WORK, ignore_errors=True)
    print("%s (%d MB)" % (os.path.relpath(z, TOP),
                          os.path.getsize(z) // (1024 * 1024)))


if __name__ == "__main__":
    main()

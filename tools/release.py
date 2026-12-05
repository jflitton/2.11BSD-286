#!/usr/bin/env python3
"""Make a release: a disk image of the system, and an 86Box machine that
runs it.

usage: release.py [--snapshot] VERSION

VERSION is the release's git tag, such as v0.1.  HEAD must be that tag,
with nothing changed or added, unless --snapshot is given, which is for
trying the script out.  The steps:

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
   - /etc/motd gives the release;
   - /etc/resolv.conf is added: it names SLiRP's name server, 10.0.2.3.
     The C library asks that server, and reads /etc/hosts for a name
     the server does not find, such as pc286;
   - /var/db/find.codes, which find NAME searches, lists the names on
     the disk, as updatedb would when /usr/adm/weekly runs it
     (tools/findcodes.py).  The build's is empty, as upstream's is.
3. Boot a copy of the image on the machine the release describes, log in
   as root on the serial port and over telnet, look up names, fetch the
   package list from pkg's server and check that it has the image's pkg,
   look up a file in find's database, and halt.
   The machine is the test harness's with CPU=at (tests/harness/
   86box-at.cfg, written by runtest.py's machine_config): a GW-286CT
   GEAR, an AT clone at 25 MHz with a 287 and 16 MB, with an Adaptec
   AHA-1542CF with the disk at SCSI id 0 and an 8-bit NE2000 on SLiRP.
4. Write obj/release/2.11BSD-286-VERSION.zip.  It holds one directory,
   2.11BSD-286-VERSION, which 86Box opens as a machine: 86box.cfg, the
   machine's CMOS memory in nvr/, the disk image as it was before step 3,
   and README.txt.  The zip's SHA-256 goes in
   obj/release/2.11BSD-286-VERSION.zip.sha256.  The release's notes,
   obj/release/2.11BSD-286-VERSION.notes.md, are README.txt with each
   paragraph and list item on one line, as GitHub shows them.

Publishing the release is a separate step (docs/release.md).
"""
import hashlib
import importlib.util
import os
import re
import shutil
import subprocess
import sys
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
NVR = "gw286ct.nvr"                     # that machine's CMOS memory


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


def release_files(version, made):
    """Write the files the release's root differs in into MADE.  Returns
    {path on the system: file} for the files the build's root has, and
    the same for the files it lacks."""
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
                    "# change these, the name in /etc/hosts, and the name\n"
                    "# server in /etc/resolv.conf.\n"
                    "hostname=" + NAME, 1)
    files["/etc/rc.conf"] = rc

    hosts = open(os.path.join(dest, "etc", "hosts")).read()
    files["/etc/hosts"] = hosts + "%s\t%s.%s %s\n" % (ADDRESS, NAME, DOMAIN, NAME)

    new["/etc/resolv.conf"] = (
        "# The name server of 86Box's network, SLiRP; on another network,\n"
        "# that network's.  A name it does not find is looked up in\n"
        "# /etc/hosts.\n"
        "nameserver %s\n" % DNS)

    motd = open(os.path.join(dest, "etc", "motd")).read().rstrip("\n")
    files["/etc/motd"] = "%s, release %s\n\n" % (motd, version)

    def write(texts):
        out = {}
        for path, text in texts.items():
            f = os.path.join(made, path.lstrip("/").replace("/", "_"))
            with open(f, "w") as fh:
                fh.write(text)
            out[path] = f
        return out
    return write(files), write(new)


def make_image(version, image):
    shutil.rmtree(WORK, ignore_errors=True)
    os.makedirs(WORK)
    made, new = release_files(version, WORK)
    codes = os.path.join(WORK, "find.codes")
    open(codes, "wb").close()
    made["/var/db/find.codes"] = codes
    lines = []
    for line in open(card.PROTO).read().splitlines():
        w = line.split()
        if len(w) >= 2 and w[1] in new:
            card.fail("the root already has " + w[1])
        if len(w) >= 4 and w[0] == "f" and w[1] in made:
            w[3] = made.pop(w[1])
            line = " ".join(w)
        lines.append(line)
    if made:
        card.fail("the root has no " + ", ".join(sorted(made)))
    lines += ["f %s 644 %s" % (path, f) for path, f in sorted(new.items())]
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
    src = os.path.join(WORK, "src")
    card.run(card.PY + [card.tool("srcmk.py"), src], stdout=subprocess.DEVNULL)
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


def boot(version, image):
    """Boot a copy of IMAGE, log in on the serial port and over telnet,
    look at the network and the disks, fetch pkg's list from its server,
    look up a file in find's database, and halt."""
    card.say("booting the image on the release's machine")
    copy = os.path.join(WORK, "boot.hda")
    shutil.copyfile(image, copy)
    hd = "%s,%d,%d,%d,%s" % ((copy,) + GEOMETRY + (SCSI,))
    net = "%s:%x:%d" % NET
    env = dict(os.environ, CPU=CPU, TIMEOUT=os.environ.get("TIMEOUT", "900"))
    # The resolver waits a few seconds for the name server's answer.  The
    # harness runs the machine several times faster than real time, so a
    # slow answer from the host's name server can take longer than that
    # here; the second try finds it in the host's cache.
    card.run(card.PY + [
        os.path.join(TOP, "tests", "harness", "runtest.py"),
        "--hd", hd, "--until", "halting", "--net", net,
        "--term", "vt100:80x24",
        "--type", "login: ", "root",
        "--telnet", "login: ", "root",
        "--telnet", "# ", 'echo "over""-telnet" `hostname`; exit',
        "--type", "# ", 'ping -c 1 %s; ping -c 1 localhost; ping -c 1 '
                        'example.com || ping -c 1 example.com' % NAME,
        # pkg's own package on the server is the image's pkg: version
        # marks it =.
        "--type", "# ", 'pkg update || pkg update; pkg info; pkg version',
        "--type", "# ", 'hostname; ifconfig ne0; netstat -rn; df; '
                        'find resolv.conf; echo "@ex""it 00"; sync; halt',
        "--boot", "release"], env=env, cwd=TOP)
    out = os.path.join(TOP, "obj", "tests", "release")
    for name, wants in (
            ("serial.txt", ("release " + re.escape(version),
                            "^%s\\r?$" % NAME,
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
                            r"^pkg-\S+ +=\r?$",
                            r"^/etc/resolv\.conf\r?$", "halting")),
            ("telnet.txt", ("^over-telnet %s" % NAME,))):
        text = open(os.path.join(out, name), errors="replace").read()
        for want in wants:
            if not re.search(want, text, re.M):
                card.fail("no %r in what the system wrote (obj/tests/"
                          "release/%s)" % (want, name))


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

Running it in 86Box
-------------------

1. Install 86Box 6.0 or later, with its ROM set.
2. Unzip this directory, `{dir}`, where 86Box keeps its machines, and
   add it as a machine (or run `86Box -P {dir}`).
3. Start it. The system comes up multi-user with `login:` on the
   screen. Log in as `root`.
4. Set root's password: `passwd root`. Until then root has no
   password and can log in over telnet, and 86Box accepts connections
   to port {telnet} from other machines too.
5. From the host, `telnet localhost {telnet}` gives another login.
6. Before switching the machine off, type `halt` and wait for
   `halting`.

The machine is a GW-286CT GEAR, an AT clone: a 25 MHz 286 with a 287
and 16 MB of memory, VGA, an Adaptec AHA-1542CF with the disk at SCSI
id 0, and an 8-bit NE2000 on 86Box's own network, SLiRP. There the
system's address is {address} and the host's is {gateway}. The system
asks 86Box's name server, {dns}, for names, and looks in `/etc/hosts`
for a name it does not find, such as `{name}`.

Installing software
-------------------

`pkg` installs software from packages, which it fetches from the
project's package server over the network. `pkg update` fetches the
list of packages, `pkg search NAME` finds one, `pkg install NAME`
installs it, and `pkg upgrade` brings what is installed up to date,
`pkg` itself first. Its commands follow FreeBSD's; `man pkg` describes
them.

On a real machine
-----------------

It needs an AT-compatible 286 with a 287, at least 1 MB of memory (2 MB
or more for several users), and an Adaptec AHA-1540 or 1542 (model B, C,
CF or CP).

1. Write `{disk}` to a SCSI disk at id 0, or copy it as it is
   to the card of a ZuluSCSI or BlueSCSI.
2. Start the machine and log in as `root`.
3. Set root's password: `passwd root`.
4. Set the machine's name and address in `/etc/rc.conf`, its name in
   `/etc/hosts`, and your network's name server in `/etc/resolv.conf`.
5. Start the system again with the new settings: `reboot`.

More
----

The documentation is in the repository's `docs` directory.
`docs/self-hosting.md` says how the system rebuilds itself from
`/usr/src`.
"""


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


def package(version, image):
    name = "2.11BSD-286-" + version
    d = os.path.join(OUT, name)
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(os.path.join(d, "nvr"))
    with open(os.path.join(d, "86box.cfg"), "w") as f:
        f.write(machine(version))
    shutil.copyfile(os.path.join(TOP, "tests", "harness", NVR),
                    os.path.join(d, "nvr", NVR))
    os.replace(image, os.path.join(d, DISK))
    title = "2.11BSD for the 286, " + version
    readme = README.format(version=version, rule="=" * len(title),
                           disk=DISK, dir=name, telnet=TELNET,
                           address=ADDRESS, gateway=GATEWAY,
                           name=NAME, dns=DNS)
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
    h = hashlib.sha256()
    with open(z, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    with open(z + ".sha256", "w") as f:
        f.write("%s  %s\n" % (h.hexdigest(), name + ".zip"))
    return z


def main():
    args = sys.argv[1:]
    snapshot = bool(args) and args[0] == "--snapshot"
    if snapshot:
        del args[0]
    if len(args) != 1 or not re.match(r"^[A-Za-z0-9][A-Za-z0-9._-]*$", args[0]):
        sys.exit(__doc__)
    version = args[0]
    if not snapshot:
        check_tree(version)
    card.take_lock()
    try:
        card.build()
        os.makedirs(OUT, exist_ok=True)
        image = os.path.join(OUT, DISK)
        make_image(version, image)
        boot(version, image)
        z = package(version, image)
    finally:
        shutil.rmtree(card.LOCK, ignore_errors=True)
    shutil.rmtree(WORK, ignore_errors=True)
    print("%s (%d MB)" % (os.path.relpath(z, TOP),
                          os.path.getsize(z) // (1024 * 1024)))


if __name__ == "__main__":
    main()

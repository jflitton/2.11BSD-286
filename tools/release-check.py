#!/usr/bin/env python3
"""Check a release, or a fix between releases, in 86Box, the way people
will get it, before it is published.

usage: release-check.py [--local | --server URL] VERSION RELEASE...

VERSION is the release or the fix to check, such as v1.0p1.  release.py
has put its packages in obj/release/packages.  Each RELEASE is one that is
published, such as v1.0, whose systems will be upgraded.

The packages come from the testing directory of pkg's server, where
pkg-publish.py -t has put them.  With --local, they come from this
computer instead, so that a fault can be found before the packages go
anywhere.  With --server, they come from the repository at URL, which must
be signed with the key that pkg has built in.

First, the server's list must have every package in obj/release/packages,
and the same files.  Then these machines run, up to three at once:

- For each RELEASE, a copy of its disk image, on the machine the release
  describes.  It has every package.  pkg upgrade must bring it up to date,
  and it must start again.
- A machine with an empty disk and a network card.  The system is
  installed over the network from the install diskette, with the answers
  that install offers, from a terminal on the first serial port.  The
  diskette is VERSION's own, if obj/release has it.  A fix has none, so the
  newest RELEASE's is used, which is the one people have.  The system must
  start from its hard disk.

Then on each machine every package must be the server's version, pkg check
must find nothing wrong with any file, a second pkg upgrade must find
nothing to do, the network must work, and the C compiler must make a
program that runs.

The disk images and diskettes of each RELEASE are fetched from GitHub, at
the address of git's origin, checked against the release's SHA-256 sums,
and kept in obj/release/published.  What each machine wrote is in
obj/tests/check-NAME/serial.txt.
"""
import concurrent.futures
import contextlib
import functools
import hashlib
import importlib.util
import os
import re
import shutil
import subprocess
import sys
import urllib.error
import urllib.request
import zipfile

TOP = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

spec = importlib.util.spec_from_file_location(
    "release", os.path.join(TOP, "tools", "release.py"))
release = importlib.util.module_from_spec(spec)
spec.loader.exec_module(release)
pkg_base = release.pkg_base
pkg_publish = pkg_base.pkg_publish

PUBLISHED = os.path.join(release.OUT, "published")
WORK = os.path.join(release.OUT, "check")
PASSWORD = "Check286"
# A disk of 40 MB, on the harness's PS/2: cylinders, heads, sectors
BLANK = (820, 6, 17)


def die(text):
    sys.exit("release-check: " + text)


def sha256(path):
    return release.sha256(path)


def published(tag, name):
    """The file NAME of the release TAG, fetched if it is not here."""
    d = os.path.join(PUBLISHED, tag)
    path = os.path.join(d, name)
    if os.path.exists(path):
        return path
    os.makedirs(d, exist_ok=True)
    base = "%s/releases/download/%s/" % (release.web(), tag)
    sums = "2.11BSD-286-%s.sha256" % tag
    try:
        with urllib.request.urlopen(base + sums, timeout=60) as r:
            want = dict(reversed(line.split(None, 1)) for line in
                        r.read().decode("ascii").splitlines())
        if name not in want:
            die("%s%s does not name %s" % (base, sums, name))
        print("fetching %s" % name, flush=True)
        with urllib.request.urlopen(base + name, timeout=60) as r, \
                open(path + ".part", "wb") as f:
            shutil.copyfileobj(r, f)
    except urllib.error.URLError as e:
        die("%s: %s" % (base, e))
    if sha256(path + ".part") != want[name]:
        die("%s is not the file %s has the sum of" % (name, sums))
    os.replace(path + ".part", path)
    return path


def same_packages(url):
    """The server's list must have the packages in obj/release/packages."""
    keys = [bytes.fromhex(k) for k in re.findall(
        r'"([0-9a-f]{64})"',
        open(os.path.join(pkg_base.pkg_self.SRC, "defaults.h")).read())]
    have = {e[4]: e[3] for e in pkg_publish.List(url, keys).newest().values()}
    d = os.path.join(release.OUT, "packages")
    names = sorted(f for f in os.listdir(d) if f.endswith(".pkg"))
    for f in names:
        data = open(os.path.join(d, f), "rb").read()
        if have.get("All/" + f) != hashlib.blake2s(data).hexdigest():
            die("%s does not have the %s in obj/release/packages; put it "
                "there first (pkg-publish.py -t, docs/release.md)" % (url, f))
    print("PASS  the list at %s has the %d packages made here"
          % (url, len(names)), flush=True)


class Wrong(Exception):
    pass


def run(name, boot, args, env):
    """Run the harness's machine with ARGS.  Returns what it wrote on the
    serial port."""
    boot = "check-%s%s" % (name, boot)
    log = os.path.join(WORK, boot + ".log")
    with open(log, "w") as f:
        r = subprocess.run(
            [sys.executable, "-I",
             os.path.join(TOP, "tests", "harness", "runtest.py")] + args +
            ["--boot", boot], cwd=TOP, stdout=f, stderr=subprocess.STDOUT,
            env=dict(os.environ, TIMEOUT="7200", **env))
    if r.returncode:
        raise Wrong("the machine stopped early; see %s"
                    % os.path.relpath(log, TOP))
    serial = os.path.join(TOP, "obj", "tests", boot, "serial.txt")
    return open(serial, errors="replace").read().replace("\r", "")


# What a system is told to do once it has started with the new packages.
# The marks are typed in two parts, so that the echo of what is typed is
# not taken for the answer.
AFTER = [
    "--type", "# ", 'pkg update; echo "check: ver""sions"; '
                    'pkg version | grep -v "=$"; echo "check: ver""sions end"',
    "--type", "check: versions end", 'pkg check -a; echo "check: fi""les $?"',
    "--type", "check: files", 'pkg upgrade -y; echo "check: ag""ain $?"',
    "--type", "check: again", "cd /tmp; echo 'main(){printf(\"%d\\n\",6*7);}'"
                              ' > c.c; cc c.c; echo "check: pro""gram `./a.out`"',
    "--type", "check: program", 'hostname; ping -c 1 %s; find /etc -name '
                                '"*.pkgnew" -print; echo "@ex""it 00"; sync; '
                                'halt' % release.GATEWAY]


def after(text):
    """Look at what AFTER wrote."""
    old = re.search(r"(?ms)^check: versions$(.*)^check: versions end$", text)
    if not old or old.group(1).strip():
        raise Wrong("these packages are not the server's version: %s" %
                    (" ".join(old.group(1).split()) if old else "none listed"))
    for want, wrong in (
            (r"^check: files 0$", "pkg check found something wrong"),
            (r"^Your packages are up to date\.$",
             "a second pkg upgrade found something to do"),
            (r"^check: again 0$", "a second pkg upgrade failed"),
            (r"^check: program 42$", "a compiled program did not run"),
            (r"^pc286$", "the machine is not named pc286"),
            (r"1 packets received", "the network does not work")):
        if not re.search(want, text, re.M):
            raise Wrong(wrong)
    kept = re.findall(r"(?m)^/etc/\S+\.pkgnew$", text)
    return "; kept beside a changed config file: " + " ".join(kept) \
        if kept else ""


def upgrade(tag, archive, url):
    """Upgrade a copy of the release TAG's disk, and start it again."""
    name = "upgrade-" + tag
    disk = os.path.join(WORK, name + ".hda")
    with zipfile.ZipFile(archive) as z, open(disk, "wb") as f, \
            z.open("2.11BSD-286-%s/%s" % (tag, release.DISK)) as image:
        shutil.copyfileobj(image, f, 1 << 20)
    machine = ["--hd", "%s,%d,%d,%d,%s" % ((disk,) + release.GEOMETRY +
                                           (release.SCSI,)),
               "--until", "halting", "--net", "%s:%x:%d" % release.NET]
    env = {"CPU": release.CPU}
    text = run(name, "", machine + [
        "--type", "login: ", "root",
        "--type", "# ", 'echo "server %s" > /etc/pkg.conf; pkg update || '
                        'pkg update; pkg upgrade -y; '
                        'echo "check: up""graded $?"' % url,
        "--type", "check: upgraded", 'echo "@ex""it 00"; sync; halt'], env)
    if not re.search(r"(?m)^check: upgraded 0$", text):
        raise Wrong("pkg upgrade failed")
    n = re.findall(r"(?m)^Number of packages to be \w+: (\d+)$", text)
    kept = after(run(name, "-2", machine + ["--type", "login: ", "root"] +
                     AFTER, env))
    os.unlink(disk)
    return "%s, upgraded%s%s" % (
        tag, " (%d packages)" % sum(map(int, n)) if n else "", kept)


def edits_table(diskette):
    """Whether DISKETTE's install asks which part of the disk to use.  It
    does if the diskette has fdisk, which the diskettes up to v1.2 have
    not."""
    fsck = [sys.executable, "-I", os.path.join(TOP, "tools", "fsck.py")]
    miniroot = os.path.join(WORK, "miniroot.fs")
    with open(miniroot, "wb") as f:
        subprocess.run(fsck + ["-x", "/miniroot", diskette], stdout=f,
                       check=True)
    names = subprocess.run(fsck + ["-l", miniroot], stdout=subprocess.PIPE,
                           check=True).stdout.decode()
    os.unlink(miniroot)
    return re.search(r"(?m)^/sbin/fdisk ", names) is not None


def install(diskette, url):
    """Install the system on an empty disk over the network, and start it."""
    disk = os.path.join(WORK, "install.hda")
    copy = os.path.join(WORK, "install.img")
    shutil.copyfile(diskette, copy)
    with open(disk, "wb") as f:
        f.truncate(BLANK[0] * BLANK[1] * BLANK[2] * 512)
    hd = ["--hd", "%s,%d,%d,%d,xtide" % ((disk,) + BLANK)]
    rest = ["--until", "halting", "--net", "ne2k8:300:3"]
    text = run("install", "", hd + ["--fda", copy] + rest + [
        "--type", ": ", "unix -h",
        "--type", "# ", 'echo "server %s" > /etc/pkg.conf; '
                        'echo "check: re""ady"' % url,
        "--type", "check: ready", 'install; echo "check: in""stalled $?"',
        "--type", "from diskettes (n or d)? [n] ", "",
        "--type", "this diskette (n or d)? [n] ", "",
        "--type", "Hostname [pc286]: ", "",
        "--type", "(y or n) [y]: ", "",
        "--type", "start-up (y or n) [y]: ", "n",
        "--type", "35 MB)? [n] ", "",
        "--type", "(3 MB)? [y] ", "", "--type", "(1 MB)? [y] ", "",
        "--type", "[none] ", "", "--type", "[wd0] ", ""] +
        (["--type", "MBR? [whole] ", ""] if edits_table(diskette) else []) + [
        "--type", "[16]: ", "",
        "--type", "none) [0]: ", "", "--type", "LOST. [n] ", "y",
        "--type", "New password:", PASSWORD,
        "--type", "Retype new password:", PASSWORD,
        "--type", "check: installed", 'echo "@ex""it 00"; sync; reboot -h'],
        {})
    if not re.search(r"(?m)^check: installed 0$", text):
        raise Wrong("install failed")
    kept = after(run("install", "-2", hd + rest + [
        "--type", ": ", "unix -h", "--type", "login: ", "root",
        "--type", "Password:", PASSWORD] + AFTER, {}))
    os.unlink(disk)
    return "a new install from %s%s" % (os.path.basename(diskette), kept)


@contextlib.contextmanager
def packages(local, url):
    """The packages' address, for this computer and for the machines."""
    if local:
        top = os.path.join(WORK, "repository")
        release.repository(top)
        with release.served(top) as there:
            yield there.replace(release.GATEWAY, "127.0.0.1"), there
    else:
        yield url, url


def main():
    args = sys.argv[1:]
    local, url = False, pkg_base.pkg_self.server() + pkg_publish.TESTING
    if args[:1] == ["--local"]:
        local = True
        args = args[1:]
    elif args[:1] == ["--server"] and len(args) > 1:
        url = args[1].rstrip("/") + "/"
        args = args[2:]
    if len(args) < 2 or any(not re.match(r"v[0-9][A-Za-z0-9.-]*$", a)
                            for a in args):
        sys.exit(__doc__)
    version, tags = args[0], args[1:]
    shutil.rmtree(WORK, ignore_errors=True)
    os.makedirs(WORK)
    failed = 0
    with packages(local, url) as (here, there):
        same_packages(here)
        name = "2.11BSD-286-%s-install-1.44.img"
        diskette = os.path.join(release.OUT, name % version)
        if not os.path.exists(diskette):
            newest = max(tags, key=functools.cmp_to_key(
                lambda a, b: pkg_base.debcmp(release.pkg_version(a),
                                             release.pkg_version(b))))
            diskette = published(newest, name % newest)
        zips = [(tag, published(tag, "2.11BSD-286-%s.zip" % tag))
                for tag in tags]
        with concurrent.futures.ThreadPoolExecutor(3) as pool:
            jobs = {pool.submit(install, diskette, there): "the new install"}
            for tag, archive in zips:
                jobs[pool.submit(upgrade, tag, archive, there)] = \
                    "the upgrade from " + tag
            for job in concurrent.futures.as_completed(jobs):
                try:
                    print("PASS  " + job.result(), flush=True)
                except Wrong as e:
                    failed += 1
                    print("FAIL  %s: %s" % (jobs[job], e), flush=True)
    print("release-check: %s %s with the packages from %s"
          % (version, "failed" if failed else "passes",
             "this computer" if local else url))
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()

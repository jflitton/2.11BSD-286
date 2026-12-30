#!/usr/bin/env python3
"""Publish packages on a pkg server whose files are in S3: to its testing directory first,
and from there to the server itself.

  pkg-publish.py -t [-n] [-d NAME]... KEYFILE s3://BUCKET[/DIR] http://SERVER[/DIR]/
      [PACKAGE...]
  pkg-publish.py -r [-n] [-d NAME]... KEYFILE s3://BUCKET[/DIR] http://SERVER[/DIR]/

The directory testing/ on the server is a second repository, signed with the same key. No
system uses it unless its /etc/pkg.conf says so, with the line

  server http://SERVER[/DIR]/testing/

-t makes testing's list again: the server's own list, with a line for each new PACKAGE.
Whatever was in testing before and isn't among the PACKAGEs is no longer in it. With no
PACKAGE, testing has the same list as the server. The server's own list is left alone.

-r releases what is in testing: testing's list and signatures become the server's, byte for
byte, and the packages the server doesn't have are fetched from testing and put up beside
the others. So what every system gets is what was tested. -r is refused if the server's
list has changed since -t, and would lose a package or go back to an older version: run -t
again, test again, and then -r.

Both read the server's index and index.sig, and testing's, and check that the lists are
signed by KEYFILE's key (a key file, or a .env with PKG_KEY, as pkg-repo.py takes; or by its
PKG_OLD_KEY, while keys are being changed, when a new list is signed with both). A signed
list vouches for the packages it names, so those aren't fetched. A new PACKAGE's line
replaces the line of the package's older version: a list names only the newest version of
each package (pkg-repo.py), so the list doesn't grow with each new version. obj/pkg/site/
gets the packages to put up under All/, and the new index and index.sig. pkg-upload.sh puts
up the packages, reads each back, then the list. Nothing is taken off the server: an older
version stays there, unlisted, for a pkg that read an older list.

A package already on the server is fine if it's the same file, and refused if it isn't: a
new build needs a new version. That goes for testing too, whose packages a test system may
have, and a cache may keep. A package older than the version the list has is refused: no
pkg would install it. If there is nothing to change, nothing is uploaded. With -n,
pkg-publish.py stops before uploading and leaves obj/pkg/site/ to look at.

-d drops the package NAME from the list, so that no pkg installs it any more. pkg upgrade
removes a base- or src- package that the list no longer has, and leaves any other as it is.
When tools/pkg-base.py stops making a package, because its files moved to another, its old
line has to go, or new systems would get both. So a new package of the system's is refused
while the list has a base- or src- package that pkg-base.py doesn't make, unless -d drops it.
-r wants the same -d again, before it drops anything from the server's list.

A server with no list yet is started with pkg-repo.py and pkg-upload.sh (docs/release.md).
"""
import hashlib, importlib.util, os, shutil, subprocess, sys, tarfile, time, urllib.error, \
    urllib.request

TOOLS = os.path.dirname(os.path.abspath(__file__))
SITE = os.path.normpath(os.path.join(TOOLS, '..', 'obj', 'pkg', 'site'))
TESTING = 'testing/'        # the directory of the server that -t publishes to

sys.path.insert(0, TOOLS)
import ed25519  # noqa: E402

spec = importlib.util.spec_from_file_location('pkg_repo', os.path.join(TOOLS, 'pkg-repo.py'))
pkg_repo = importlib.util.module_from_spec(spec)
spec.loader.exec_module(pkg_repo)


def die(msg):
    sys.exit('pkg-publish: %s' % msg)


def fetch(url, missing=False):
    """What url gives. With missing, None if the server has no such file."""
    try:
        with urllib.request.urlopen(url, timeout=60) as r:
            return r.read()
    except urllib.error.HTTPError as e:
        if missing and e.code == 404:
            return None
        die('%s: %s %s' % (url, e.code, e.reason))
    except urllib.error.URLError as e:
        die('%s: %s' % (url, e.reason))


def signed_by(index, sig, pubs):
    """whether a line of sig is a good signature of index (its BLAKE2s hash) by one of
    pubs"""
    digest = hashlib.blake2s(index).digest()
    for line in sig.decode('ascii', 'replace').splitlines():
        f = line.split('\t')
        if len(f) == 3 and f[0] == 'ed25519' and len(f[2]) == 128:
            for pub in pubs:
                if f[1] == pub.hex():
                    try:
                        if ed25519.verify(pub, digest, bytes.fromhex(f[2])):
                            return True
                    except ValueError:
                        pass
    return False


def entries(index):
    """the list's date, and its packages as (name, version, size, hash, path, line).  The
    line has its #needs line after it, if there is one (pkg-repo.py's entry)."""
    lines = index.decode('ascii').splitlines()
    if len(lines) < 2 or lines[0] not in ('pkg-index 1', 'pkg-index 2') or \
            not lines[1].startswith('date '):
        die('the server\'s index isn\'t a package list (pkg-index 1 or 2)')
    out = []
    for i, line in enumerate(lines[2:], 3):
        if not line or line.startswith('#'):
            continue
        f = line.split('\t')
        if len(f) not in (7, 8):       # the eighth names the packages it needs
            die('the server\'s index has a bad line: %s' % line)
        name, version, size, flatsize, sha, path = f[:6]
        parts = path.split('/')
        if path.startswith('/') or '..' in parts or '' in parts or '.' in parts:
            die('the server\'s index has a bad path: %s' % path)
        if lines[i:i + 1] and lines[i].startswith('#needs '):
            line += '\n' + lines[i]
        out.append((name, version, int(size), sha, path, line))
    return int(lines[1][5:]), out


def fetch_package(url, entry):
    """The package that entry, from the list at url, names"""
    name, version, size, sha, path, _ = entry
    data = fetch(url + path)
    if len(data) != size or hashlib.blake2s(data).hexdigest() != sha:
        die('%s%s isn\'t the file the list names' % (url, path))
    return data


class List:
    """The signed list at url: its date and entries, and its files as they are. A list that
    isn't there, if it may be missing, has no entries."""
    def __init__(self, url, pubs, missing=False):
        self.url, self.date, self.have, self.sig = url, 0, [], None
        self.index = fetch(url + 'index', missing)
        if self.index is None:
            return
        self.sig = fetch(url + 'index.sig')
        if not signed_by(self.index, self.sig, pubs):
            die('%sindex isn\'t signed by the key' % url)
        self.date, self.have = entries(self.index)

    def newest(self):
        """each package's entry, by name: its newest version's"""
        out = {}
        for e in self.have:
            if e[0] not in out or pkg_repo.debcmp(e[1], out[e[0]][1]) > 0:
                out[e[0]] = e
        return out


def save(path, data):
    path = os.path.join(SITE, path)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'wb') as f:
        f.write(data)


def made():
    """the names of the packages tools/pkg-base.py makes"""
    spec = importlib.util.spec_from_file_location('pkg_base',
                                                  os.path.join(TOOLS, 'pkg-base.py'))
    pkg_base = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(pkg_base)
    return {name for name, _ in pkg_base.PACKAGES + pkg_base.SRC_PACKAGES}


def test(server, testing, keyfile, drop, packages):
    """-t: make testing's list in SITE, and the packages testing doesn't have. Returns what
    is new, for the person, and the new packages' paths."""
    for name in drop:
        if name not in [e[0] for e in server.have]:
            die('-d %s: the list has no package of that name' % name)
    have = [e for e in server.have if e[0] not in drop]
    listed = {e[0]: e[1] for e in server.newest().values() if e[0] not in drop}
    new, lines = [], []
    for p in packages:
        try:
            data = open(p, 'rb').read()
            meta = pkg_repo.package_meta(p)
        except OSError as e:   # (gzip's errors are OSErrors too)
            die('%s: not a package (%s)' % (p, e.strerror or e))
        except (tarfile.ReadError, EOFError) as e:
            die('%s: not a package (%s)' % (p, e or 'cut short'))
        path = 'All/' + os.path.basename(p)
        same = [e for e in have if (e[0], e[1]) == (meta['name'], meta['version'])
                or e[4] == path]
        if same:
            if any(e[3] != hashlib.blake2s(data).hexdigest() or e[4] != path for e in same):
                die('%s %s is on the server already as a different file (%s): a new build '
                    'needs a new version' % (meta['name'], meta['version'], same[0][4]))
            continue
        if meta['name'] in listed and pkg_repo.debcmp(meta['version'],
                                                      listed[meta['name']]) < 0:
            die('%s %s is older than the server\'s %s: no pkg would install it' %
                (meta['name'], meta['version'], listed[meta['name']]))
        if meta['name'] in drop:
            die('%s is given both to add and to drop' % meta['name'])
        if path in [n[0] for n in new]:
            die('%s is given twice' % path)
        if meta['name'] in [n[2] for n in new]:
            die('%s is given twice: the list names one version of it' % meta['name'])
        save(path, data)
        new.append((path, '%s %s' % (meta['name'], meta['version']), meta['name']))
        lines.append(pkg_repo.entry(os.path.join(SITE, path), path))
    ours = made()
    if any(n[2] in ours for n in new):
        gone = sorted({e[0] for e in have if e[0].startswith(('base-', 'src-'))} - ours)
        if gone:
            die('the list has packages that pkg-base.py no longer makes: %s. To drop them, '
                'add %s' % (', '.join(gone), ' '.join('-d ' + name for name in gone)))
    lines = sorted(pkg_repo.newest([e[5] for e in have] + lines),
                   key=lambda l: l.split('\t')[5])
    if lines == [e[5] for e in testing.have]:
        return None, []
    date = int(time.time())
    if date < max(server.date, testing.date):
        die('the new list would be dated %d, before the old one\'s %d: pkg would refuse it '
            '(is this machine\'s clock right?)' % (date, max(server.date, testing.date)))
    pkg_repo.write(SITE, lines, keyfile, date)
    # The packages testing's old list names are there. Of the others, those that aren't new
    # come from the server.
    there = {(e[4], e[3]) for e in testing.have}
    paths = []
    for e in entries(open(os.path.join(SITE, 'index'), 'rb').read())[1]:
        if (e[4], e[3]) not in there:
            paths.append(e[4])
            if e[4] not in [n[0] for n in new]:
                save(e[4], fetch_package(server.url, e))
    return change([n[1] for n in new], drop), paths


def release(server, testing, drop):
    """-r: put testing's list and signatures in SITE, as they are, and the packages the
    server doesn't have. Returns as test does."""
    if testing.index is None:
        die('%s has no list: there is nothing in testing (-t puts it there)' % testing.url)
    old, new = server.newest(), testing.newest()
    again = 'Put the packages in testing again (-t), and test them'
    for name in sorted(old):
        if name not in new:
            if name not in drop:
                die('the server has %s %s, and testing does not. To drop it from the '
                    'server\'s list, add -d %s. If it is newer than testing: %s' %
                    (name, old[name][1], name, again[0].lower() + again[1:]))
        elif pkg_repo.debcmp(new[name][1], old[name][1]) < 0:
            die('the server has %s %s, and testing has the older %s. %s' %
                (name, old[name][1], new[name][1], again))
        elif new[name][1] == old[name][1] and new[name][5] != old[name][5]:
            die('%s %s in testing is not the server\'s. %s' % (name, new[name][1], again))
    for name in drop:
        if name not in old:
            die('-d %s: the list has no package of that name' % name)
        if name in new:
            die('-d %s: testing has it. %s' % (name, again))
    if [e[5] for e in testing.have] == [e[5] for e in server.have]:
        return None, []
    if testing.date < server.date:
        die('the server\'s list is newer than testing\'s. %s' % again)
    save('index', testing.index)
    save('index.sig', testing.sig)
    add = [e for e in testing.have if e not in server.have]
    for e in add:
        save(e[4], fetch_package(testing.url, e))
    return change(['%s %s' % e[:2] for e in add], drop), [e[4] for e in add]


def change(new, drop):
    """What a new list changes in the server's, in words"""
    what = []
    if new:
        what.append('add %s' % ', '.join(new))
    if drop:
        what.append('drop %s from the list' % ', '.join(drop))
    return ' and '.join(what)


def main():
    args = sys.argv[1:]
    dry, drop, how = False, [], []
    while args and args[0].startswith('-'):
        if args[0] == '-n':
            dry = True
            args = args[1:]
        elif args[0] in ('-t', '-r'):
            how.append(args[0])
            args = args[1:]
        elif args[0] == '-d' and len(args) > 1:
            drop.append(args[1])
            args = args[2:]
        else:
            args = []
    if len(args) < 3 or len(how) != 1 or how == ['-r'] and len(args) > 3:
        sys.exit(__doc__.strip().split('\n\n')[1])
    keyfile, dest, url, packages = args[0], args[1].rstrip('/'), args[2], args[3:]
    if not dest.startswith('s3://'):
        die('%s: not s3://BUCKET[/DIR]' % dest)
    if not url.startswith('http://'):
        die('%s: not an http:// URL (pkg can\'t use HTTPS)' % url)
    url = url.rstrip('/') + '/'
    pubs = [ed25519.public_key(k) for k in pkg_repo.read_keys(keyfile)]

    server, testing = List(url, pubs), List(url + TESTING, pubs, missing=True)
    print('%s: %d package(s), signed' % (url, len(server.have)))
    shutil.rmtree(SITE, ignore_errors=True)
    os.makedirs(os.path.join(SITE, 'All'))
    if how == ['-t']:
        what, paths = test(server, testing, keyfile, drop, packages)
        who, dest, url = 'testing', dest + '/' + TESTING.rstrip('/'), testing.url
    else:
        what, paths = release(server, testing, drop)
        who = 'the server'
    same = 'the server\'s own list'
    if what is None:
        print('pkg-publish: nothing new: %s has this list already' % who)
        return
    if dry:
        print('pkg-publish: %s would %s; %s is ready, not uploaded (-n)' %
              (who, what or 'get ' + same, SITE))
        return
    # (with no new package, only the list goes up: the packages it names are there)
    sys.stdout.flush()
    r = subprocess.run(['sh', os.path.join(TOOLS, 'pkg-upload.sh')] +
                       ([] if paths else ['-l']) + [SITE, dest, url] + paths)
    if r.returncode:
        sys.exit(r.returncode)
    print('pkg-publish: done: %s: %s' % (who, what or same))


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""Add packages to a pkg server whose files are in S3: fetch the server's list, add these
packages, sign the new list and upload it.

  pkg-publish.py [-n] [-d NAME]... KEYFILE s3://BUCKET[/DIR] http://SERVER[/DIR]/
      [PACKAGE...]

Reads the server's index and index.sig and checks the list is signed by KEYFILE's key
(a key file, or a .env with PKG_KEY, as pkg-repo.py takes; or by its PKG_OLD_KEY, while
keys are being changed, when the new list is signed with both). The signed list vouches
for the packages already there, so they are not fetched: the new list is the old one's
lines with a line for each new PACKAGE, signed again. A new PACKAGE's line replaces the
line of the package's older version: a list names only the newest version of each
package (pkg-repo.py), so the list doesn't grow with each new version. obj/pkg/site/ gets
the new packages under All/, and the new index and index.sig. pkg-upload.sh puts up the
new packages, reads each back, then the list. Nothing is taken off the server: an older
version stays there, unlisted, for a pkg that read an older list. Publishing takes
seconds, whatever the server holds.

A package already on the server is fine if it's the same file, and refused if it isn't: a
new build needs a new version. A package older than the version the list has is refused:
no pkg would install it. If every PACKAGE is up already, and the list has no older
versions to drop, nothing is uploaded. With no PACKAGE, pkg-publish.py only drops the
older versions' lines, if the list has any. With -n, pkg-publish.py stops before
uploading and leaves obj/pkg/site/ to look at.

-d drops the package NAME from the list, so that no pkg installs it any more. pkg upgrade
removes a base- or src- package that the list no longer has, and leaves any other as it is.
When tools/pkg-base.py stops making a package, because its files moved to another, its old
line has to go, or new systems would get both. So a new base- package is refused while the
list has a base- or src- package that pkg-base.py doesn't make, unless -d drops it.

A server with no list yet is started with pkg-repo.py and pkg-upload.sh (docs/release.md).
"""
import hashlib, importlib.util, os, shutil, subprocess, sys, tarfile, time, urllib.error, \
    urllib.request

TOOLS = os.path.dirname(os.path.abspath(__file__))
SITE = os.path.normpath(os.path.join(TOOLS, '..', 'obj', 'pkg', 'site'))

sys.path.insert(0, TOOLS)
import ed25519  # noqa: E402

spec = importlib.util.spec_from_file_location('pkg_repo', os.path.join(TOOLS, 'pkg-repo.py'))
pkg_repo = importlib.util.module_from_spec(spec)
spec.loader.exec_module(pkg_repo)


def die(msg):
    sys.exit('pkg-publish: %s' % msg)


def fetch(url):
    try:
        with urllib.request.urlopen(url, timeout=60) as r:
            return r.read()
    except urllib.error.HTTPError as e:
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
    """the list's date, and its packages as (name, version, size, hash, path, line)"""
    lines = index.decode('ascii').splitlines()
    if len(lines) < 2 or lines[0] not in ('pkg-index 1', 'pkg-index 2') or \
            not lines[1].startswith('date '):
        die('the server\'s index isn\'t a package list (pkg-index 1 or 2)')
    out = []
    for line in lines[2:]:
        if not line or line.startswith('#'):
            continue
        f = line.split('\t')
        if len(f) not in (7, 8):       # the eighth names the packages it needs
            die('the server\'s index has a bad line: %s' % line)
        name, version, size, flatsize, sha, path = f[:6]
        parts = path.split('/')
        if path.startswith('/') or '..' in parts or '' in parts or '.' in parts:
            die('the server\'s index has a bad path: %s' % path)
        out.append((name, version, int(size), sha, path, line))
    return int(lines[1][5:]), out


def made():
    """the names of the packages tools/pkg-base.py makes"""
    spec = importlib.util.spec_from_file_location('pkg_base',
                                                  os.path.join(TOOLS, 'pkg-base.py'))
    pkg_base = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(pkg_base)
    return {name for name, _ in pkg_base.PACKAGES + pkg_base.SRC_PACKAGES}


def main():
    args = sys.argv[1:]
    dry, drop = False, []
    while args and args[0].startswith('-'):
        if args[0] == '-n':
            dry = True
            args = args[1:]
        elif args[0] == '-d' and len(args) > 1:
            drop.append(args[1])
            args = args[2:]
        else:
            args = []
    if len(args) < 3:
        sys.exit(__doc__.strip().split('\n\n')[1])
    keyfile, dest, url, packages = args[0], args[1], args[2], args[3:]
    if not dest.startswith('s3://'):
        die('%s: not s3://BUCKET[/DIR]' % dest)
    if not url.startswith('http://'):
        die('%s: not an http:// URL (pkg can\'t use HTTPS)' % url)
    url = url.rstrip('/') + '/'
    pubs = [ed25519.public_key(k) for k in pkg_repo.read_keys(keyfile)]

    index, sig = fetch(url + 'index'), fetch(url + 'index.sig')
    if not signed_by(index, sig, pubs):
        die('%sindex isn\'t signed by %s\'s key' % (url, keyfile))
    old_date, have = entries(index)

    shutil.rmtree(SITE, ignore_errors=True)
    os.makedirs(os.path.join(SITE, 'All'))
    print('%s: %d package(s), signed' % (url, len(have)))
    for name in drop:
        if name not in [e[0] for e in have]:
            die('-d %s: the list has no package of that name' % name)
    have = [e for e in have if e[0] not in drop]

    listed = {}   # each name's newest version in the list
    for e in have:
        if e[0] not in listed or pkg_repo.debcmp(e[1], listed[e[0]]) > 0:
            listed[e[0]] = e[1]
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
            print('%s %s is on the server already' % (meta['name'], meta['version']))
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
        with open(os.path.join(SITE, path), 'wb') as f:
            f.write(data)
        new.append((path, '%s %s' % (meta['name'], meta['version']), meta['name']))
        lines.append(pkg_repo.entry(os.path.join(SITE, path), path))
    if any(n[2].startswith('base-') for n in new):
        ours = made()
        gone = sorted({e[0] for e in have if e[0].startswith(('base-', 'src-'))} - ours)
        if gone:
            die('the list has packages that pkg-base.py no longer makes: %s. To drop them, '
                'add %s' % (', '.join(gone), ' '.join('-d ' + name for name in gone)))
    dropped = len(have) + len(lines) - len(pkg_repo.newest([e[5] for e in have] + lines))
    if not new and not dropped and not drop:
        print('pkg-publish: nothing new')
        return

    date = int(time.time())
    if date < old_date:
        die('the new list would be dated %d, before the old one\'s %d: pkg would refuse it '
            '(is this machine\'s clock right?)' % (date, old_date))
    lines = sorted([e[5] for e in have] + lines, key=lambda l: l.split('\t')[5])
    pkg_repo.write(SITE, lines, keyfile, date)   # (which drops the older versions)
    what = []
    if new:
        what.append('add %s' % ', '.join(n[1] for n in new))
    if drop:
        what.append('drop %s from the list' % ', '.join(drop))
    if dropped:
        what.append('drop %d older version(s) from the list' % dropped)
    what = ' and '.join(what)
    if dry:
        print('pkg-publish: would %s; %s is ready, not uploaded (-n)' % (what, SITE))
        return
    # (with no new package, only the list goes up: it names only packages the old signed
    # list named, which are on the server)
    r = subprocess.run(['sh', os.path.join(TOOLS, 'pkg-upload.sh')] +
                       ([] if new else ['-l']) + [SITE, dest, url] + [n[0] for n in new])
    if r.returncode:
        sys.exit(r.returncode)
    print('pkg-publish: done: %s' % what)


if __name__ == '__main__':
    main()

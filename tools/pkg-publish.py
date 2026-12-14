#!/usr/bin/env python3
"""Add packages to a pkg server whose files are in S3: fetch the server's list, add these
packages, sign the new list and upload it.

  pkg-publish.py [-n] KEYFILE s3://BUCKET[/DIR] http://SERVER[/DIR]/ PACKAGE...

Reads the server's index and index.sig and checks the list is signed by KEYFILE's key
(a key file, or a .env with PKG_KEY, as pkg-repo.py takes; or by its PKG_OLD_KEY, while
keys are being changed, when the new list is signed with both). The signed list vouches
for the packages already there, so they are not fetched: the new list is the old one's
lines with a line for each new PACKAGE, signed again. obj/pkg/site/ gets the new packages
under All/, and the new index and index.sig. pkg-upload.sh puts up the new packages, reads
each back, then the list. So the new list names everything the old one did, and nothing is
taken off the server. Publishing takes seconds, whatever the server holds.

A package already on the server is fine if it's the same file, and refused if it isn't: a
new build needs a new version. If every PACKAGE is up already, nothing is uploaded. With
-n, pkg-publish.py stops before uploading and leaves obj/pkg/site/ to look at.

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
        if len(f) != 7:
            die('the server\'s index has a bad line: %s' % line)
        name, version, size, flatsize, sha, path = f[:6]
        parts = path.split('/')
        if path.startswith('/') or '..' in parts or '' in parts or '.' in parts:
            die('the server\'s index has a bad path: %s' % path)
        out.append((name, version, int(size), sha, path, line))
    return int(lines[1][5:]), out


def main():
    args = sys.argv[1:]
    dry = args[:1] == ['-n']
    if dry:
        args = args[1:]
    if len(args) < 4:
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
        if path in [n[0] for n in new]:
            die('%s is given twice' % path)
        with open(os.path.join(SITE, path), 'wb') as f:
            f.write(data)
        new.append((path, '%s %s' % (meta['name'], meta['version'])))
        lines.append(pkg_repo.entry(os.path.join(SITE, path), path))
    if not new:
        print('pkg-publish: nothing new')
        return

    date = int(time.time())
    if date < old_date:
        die('the new list would be dated %d, before the old one\'s %d: pkg would refuse it '
            '(is this machine\'s clock right?)' % (date, old_date))
    lines = sorted([e[5] for e in have] + lines, key=lambda l: l.split('\t')[5])
    pkg_repo.write(SITE, lines, keyfile, date)
    names = ', '.join(n[1] for n in new)
    if dry:
        print('pkg-publish: would add %s; %s is ready, not uploaded (-n)' % (names, SITE))
        return
    r = subprocess.run(['sh', os.path.join(TOOLS, 'pkg-upload.sh'), SITE, dest, url] +
                       [n[0] for n in new])
    if r.returncode:
        sys.exit(r.returncode)
    print('pkg-publish: added %s' % names)


if __name__ == '__main__':
    main()

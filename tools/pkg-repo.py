#!/usr/bin/env python3
"""Make a pkg repository's package list, and the key that signs it.

  pkg-repo.py keygen KEYFILE              make a signing key: KEYFILE gets
                                          the secret, the public key is printed
  pkg-repo.py pubkey KEYFILE              print KEYFILE's public key
  pkg-repo.py index [-d DATE] DIR [KEYFILE]
                                          write DIR/index, listing the newest
                                          version of each *.pkg under DIR, and
                                          DIR/index.sig signing it with KEYFILE

A list names only the newest version of each package, as pkg uses only
that one, so the list grows with the number of packages and not with each
new version.  Older packages may stay on the server, unlisted.

KEYFILE may also be a .env file holding the key as PKG_KEY=ed25519-secret ...
(this repository's .env is ignored by git).  While keys are being changed,
the .env's PKG_OLD_KEY signs the list too (docs/release.md).  Keep the secret
safe and private.

The list is dated now, or DATE (seconds since 1970): pkg refuses a list older
than the one it has.  Then copy DIR to the server as it is.  The public key
is what pkg must trust: built in for the default server
(usr/src/local/pkg/defaults.h), or a key line in /etc/pkg.conf.
"""
import gzip, hashlib, os, re, sys, tarfile, time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ed25519  # noqa: E402

PREFIX = 'ed25519-secret '
# The list's format: 2 since pkg 0.8, which reads 1 and 2.  pkg 0.7 refuses
# it, and so does not try to install a package it cannot: it can't
# install a file of 64K or more (docs/pkg-internals.md).
FORMAT = 2


def die(msg):
    sys.exit('pkg-repo: %s' % msg)


def read_keys(path):
    """The keys in a key file, or in a .env: PKG_KEY, then PKG_OLD_KEY if it has one"""
    try:
        text = open(path).read().strip()
    except OSError as e:
        die('can\'t read %s: %s' % (path, e.strerror))
    env = {}
    for line in text.splitlines():
        name, eq, value = line.partition('=')
        if eq:
            env[name.strip()] = value.strip().strip('"\'')
    texts = [env[n] for n in ('PKG_KEY', 'PKG_OLD_KEY') if n in env] if 'PKG_KEY' in env \
        else [text]
    for t in texts:   # (never say what's in the file: it's a secret)
        if not t.startswith(PREFIX) or len(t) != len(PREFIX) + 64:
            die('%s isn\'t a key made by pkg-repo.py keygen' % path)
    return [bytes.fromhex(t[len(PREFIX):]) for t in texts]


def keygen(path):
    seed = os.urandom(32)
    fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    with os.fdopen(fd, 'w') as f:
        f.write(PREFIX + seed.hex() + '\n')
    print(ed25519.public_key(seed).hex())


def package_meta(path):
    with gzip.open(path) as z, tarfile.open(fileobj=z, mode='r|') as tar:
        first = tar.next()
        if first is None or first.name != '+PKG' or not first.isfile():
            die('%s doesn\'t start with +PKG: not a package' % path)
        text = tar.extractfile(first).read().decode('ascii')
    lines = [line.partition(' ')[::2] for line in text.splitlines()
             if line and not line.startswith('#')]
    meta = dict(lines)
    for key in ('name', 'version', 'comment', 'flatsize'):
        if key not in meta:
            die('%s: +PKG has no %s: make it with pkg-build.py' % (path, key))
    # a package may have several needs lines, each with several names
    meta['needs'] = ' '.join(n for key, value in lines if key == 'needs'
                             for n in value.split())
    return meta


def entry(full, rel):
    """The list's line for the package FULL, which the server has at REL.  A package
    that needs others has an eighth field, their names with spaces between them.  If it
    needs a version of one, a second line says so, "#needs NAME>=VERSION ...", with all that
    it needs.  pkg 1.0p1 and before skip that line.  They refuse the whole list, and so can't
    upgrade even themselves, if the eighth field has anything but names."""
    data = open(full, 'rb').read()
    m = package_meta(full)
    if '\t' in rel or '\t' in m['comment']:
        die('%s: no tabs allowed' % rel)
    return '\t'.join((m['name'], m['version'], str(len(data)), m['flatsize'],
                      hashlib.blake2s(data).hexdigest(), rel, m['comment']) +
                     ((re.sub('>=[^ ]*', '', m['needs']),) if m['needs'] else ())) + \
        ('\n#needs ' + m['needs'] if '>=' in m['needs'] else '')


def debcmp(a, b):
    """Compares versions as pkg does (Debian's order: util.c's vercmp)"""
    def order(c):
        if c == '~':
            return -1
        if c.isdigit() or c == '':
            return 0
        if c.isalpha():
            return ord(c)
        return ord(c) + 256

    while a or b:
        na, nb = re.match(r'\D*', a).group(), re.match(r'\D*', b).group()
        for i in range(max(len(na), len(nb))):
            ca, cb = order(na[i:i + 1]), order(nb[i:i + 1])
            if ca != cb:
                return -1 if ca < cb else 1
        a, b = a[len(na):], b[len(nb):]
        da, db = re.match(r'\d*', a).group(), re.match(r'\d*', b).group()
        if int(da or 0) != int(db or 0):
            return -1 if int(da or 0) < int(db or 0) else 1
        a, b = a[len(da):], b[len(db):]
    return 0


def newest(entries):
    """ENTRIES, list lines, with one line for each package: its newest version's, where
    the first of them was."""
    best = {}
    for i, line in enumerate(entries):
        name, version = line.split('\t')[:2]
        if name not in best or debcmp(version, best[name][0]) > 0:
            best[name] = (version, i)
    keep = {i for version, i in best.values()}
    return [l for i, l in enumerate(entries) if i in keep]


def write(top, entries, keyfile, date):
    """Write TOP/index, listing the newest of ENTRIES (newest), and TOP/index.sig,
    signing it with KEYFILE's keys (or none)."""
    seeds = read_keys(keyfile) if keyfile else []
    lines = ['pkg-index %d' % FORMAT, 'date %d' % date] + newest(list(entries))
    text = ('\n'.join(lines) + '\n').encode('ascii')
    with open(os.path.join(top, 'index'), 'wb') as f:
        f.write(text)
    sig_path = os.path.join(top, 'index.sig')
    digest = hashlib.blake2s(text).digest()
    if seeds:
        with open(sig_path, 'w') as f:
            for seed in seeds:
                f.write('ed25519\t%s\t%s\n' % (ed25519.public_key(seed).hex(),
                                                ed25519.sign(seed, digest).hex()))
    elif os.path.exists(sig_path):
        os.remove(sig_path)
    print('%s: %d packages, %s' % (os.path.join(top, 'index'), len(lines) - 2,
                                   'signed by %d keys' % len(seeds) if len(seeds) > 1
                                   else 'signed' if seeds else 'unsigned'))


def index(top, keyfile, date):
    entries = []
    for dirpath, dirs, files in os.walk(top):
        dirs.sort()
        for name in sorted(files):
            if name.endswith('.pkg'):
                full = os.path.join(dirpath, name)
                entries.append(entry(full, os.path.relpath(full, top)))
    write(top, entries, keyfile, date)


def main():
    a = sys.argv[1:]
    if a[:1] == ['keygen'] and len(a) == 2:
        keygen(a[1])
    elif a[:1] == ['pubkey'] and len(a) == 2:
        print(ed25519.public_key(read_keys(a[1])[0]).hex())
    elif a[:1] == ['index'] and 2 <= len(a) <= 5:
        date = int(time.time())
        if a[1] == '-d':
            if len(a) < 4 or not a[2].isdigit():
                die('-d takes the date as seconds since 1970')
            date, a = int(a[2]), a[2:]
        if len(a) > 3:
            sys.exit('usage: ' + __doc__.strip().split('\n\n')[1].strip())
        index(a[1], a[2] if len(a) == 3 else None, date)
    else:
        sys.exit('usage: ' + __doc__.strip().split('\n\n')[1].strip())


if __name__ == '__main__':
    main()

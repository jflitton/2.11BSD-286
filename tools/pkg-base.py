#!/usr/bin/env python3
"""The system's own files as packages, which pkg installs, upgrades and
checks as it does any other (docs/pkg-internals.md, "The system's packages").

  pkg-base.py packages [--src] PROTO VERSION OUTDIR [PREVIOUS]
  pkg-base.py records PACKAGES DIR
  pkg-base.py previous DIR

PROTO is a root's proto, as tools/build/proto.py writes it
(obj/nbuild/root.proto): each file's type, path, mode, owner and group,
and where its contents are.  packages cuts it into the packages that
GROUPS below lists, by path, and writes each to OUTDIR as
NAME-VERSION.pkg.  Left out are the devices, which MAKEDEV makes; pkg's
own records, in /var/db/pkg, and pkg's own package, which is a package
of its own (tools/pkg-self.py); and /lost+found, the file system's.  A
file with several names is in the package of the name it has in PROTO
first.  CONFIG says which files are the system's to change: pkg leaves
them as they are once they have been changed (docs/pkg-internals.md).

With --src, PROTO is the sources' proto, as tools/srcmk.py writes it,
whose paths are under /usr/src, and the packages are SRC_GROUPS': the
sources of each directory of /usr/src, named src-DIR, so that
pkg install -x '^base-' installs the system without them.

With PREVIOUS, a directory of base packages made before (the ones on
the server), a package whose files are the same as in its newest
version there is copied from there, keeping that version, and only the
others are VERSION.  The same means the same paths, kinds, modes,
owners, groups, links and contents, and the same +PKG but for its
version: not the same times, which differ from build to build.  In a
package made again, a file that is the same as in the version before
keeps that version's time, and a file that is not has the time now.
So make, on the system, finds a source file that a patch changed newer
than what it built from the one before.

previous fetches into DIR the newest version of each base- and src-
package on pkg's own server, main, checked against its list, which
must be signed by a key pkg has built in
(usr/src/local/pkg/defaults.h).  That DIR is PREVIOUS for a release or
a fix (docs/release.md).

records writes into DIR the record pkg keeps of each package in the
directory PACKAGES, as pkg would if it had installed it from the main
server (tools/pkg-self.py does the same for pkg): an image that has
these in /var/db/pkg/installed has the packages installed, and pkg
upgrade brings them up to date.  The records list no directories, as
pkg-self.py's do not: pkg removes only directories it made.
"""
import fnmatch
import functools
import gzip
import hashlib
import importlib.util
import os
import re
import shutil
import sys
import tarfile
import time
import zlib

TOOLS = os.path.dirname(os.path.abspath(__file__))
TOP = os.path.dirname(TOOLS)


def load(name, file):
    spec = importlib.util.spec_from_file_location(name, os.path.join(TOOLS, file))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


pkg_build = load('pkg_build', 'pkg-build.py')
pkg_self = load('pkg_self', 'pkg-self.py')
pkg_publish = load('pkg_publish', 'pkg-publish.py')

# Each package: its name, its comment, and the paths it has, as patterns
# of fnmatch's; a pattern takes what is under a directory too.  A path
# goes in the first package with a pattern for it.  Every path of the
# root but those left out must be in one: packages says which is not.
GROUPS = [
    ('base-kernel', 'The kernel, and the programs that load it',
     ['unix', 'boot', 'mdec']),
    ('base-dev', 'The C compiler\'s passes, the libraries and the headers',
     ['lib', 'usr/lib', 'usr/include', 'usr/libdata']),
    ('base-root', 'The root file system: its programs, settings and logs',
     ['bin', 'sbin', 'etc', 'dev', 'tmp', 'mnt', 'home', 'root', '.profile', 'sys',
      'var', 'usr/adm', 'usr/spool', 'usr/msgs', 'usr/preserve', 'usr/tmp',
      'usr/src', 'usr/skel']),
    ('base-usr-bin', 'The programs in /usr/bin', ['usr/bin']),
    ('base-ucb', 'The programs from Berkeley, in /usr/ucb', ['usr/ucb']),
    ('base-usr-sbin', 'The administrator\'s programs in /usr/sbin, and /usr/libexec',
     ['usr/sbin', 'usr/libexec']),
    ('base-games', 'The games', ['usr/games']),
    ('base-new', 'jove, kermit, rn, NNTP, RCS and the rest of /usr/new',
     ['usr/new']),
    ('base-local', 'less, gzip, ve, mtools, zmodem and the rest of /usr/local',
     ['usr/local']),
    ('base-man-dev', 'The manual\'s sections 2 and 3: the system calls and the libraries',
     ['usr/man/cat2', 'usr/man/cat3', 'usr/man/cat3f']),
    ('base-man', 'The manual: its other sections, and whatis',
     ['usr/man']),
    ('base-learn', 'learn\'s lessons', ['usr/share/learn']),
    ('base-share', 'termcap, fonts, macros, time zones, dictionaries and the rest of '
     '/usr/share', ['usr/share', 'usr/dict', 'usr/pub']),
]

# The sources, under /usr/src: a package for each directory there
SRC_GROUPS = [('src-' + d.replace('.', '-'), 'The sources of ' + what,
               ['usr/src/' + d] + extra) for d, what, extra in (
    ('bin', '/bin', []),
    ('sbin', '/sbin', []),
    ('etc', '/etc, and the Makefile that builds the system', ['usr/src/Makefile']),
    ('lib', 'the C library and the compiler', []),
    ('libexec', '/usr/libexec', []),
    ('usr.bin', '/usr/bin', []),
    ('usr.lib', 'the libraries in /usr/lib', []),
    ('usr.sbin', '/usr/sbin', []),
    ('ucb', '/usr/ucb', []),
    ('games', 'the games', []),
    ('new', '/usr/new', []),
    ('local', '/usr/local', []),
    ('man', 'the manual', []),
    ('share', '/usr/share', []),
    ('sys', 'the kernel and the programs that load it', []))]

# Left out of every package
LEFT_OUT = ['lost+found', 'var/db/pkg'] + [f for f in pkg_self.FILES]

# The files that are the system's to change: its settings, logs and
# scores.  In /etc, every file but a program.
CONFIG = ['etc', '.profile', 'root', 'var', 'usr/adm', 'usr/spool', 'usr/msgs',
          'usr/preserve', 'usr/man/whatis', 'usr/new/man/whatis',
          'usr/local/man/whatis'] + ['usr/games/lib/' + f for f in (
              'battlestar.log', 'cfscores', 'robots_roll', 'rogue.scores', 'saillog',
              'snakerawscores', 'atc/ATC_scores', 'hackdir/perm', 'hackdir/record',
              'phantasia/characs', 'phantasia/enemy', 'phantasia/gold',
              'phantasia/lastdead', 'phantasia/mess', 'phantasia/motd', 'phantasia/void')]

MAGIC = b'\x86\x02'     # a program (docs/executable-format.md)


def die(msg):
    sys.exit('pkg-base: %s' % msg)


def under(path, patterns):
    return any(fnmatch.fnmatchcase(path, p) or path.startswith(p + '/') for p in patterns)


def names(path, field):
    """number -> name, from master.passwd or group"""
    out = {}
    for line in open(path):
        w = line.split(':')
        if len(w) > field and w[field].isdigit():
            out.setdefault(int(w[field]), w[0])
    return out


def read_proto(proto, prefix=''):
    """PROTO's entries, as Members, in its order, each path under prefix"""
    users = names(os.path.join(TOP, 'usr', 'src', 'etc', 'master.passwd'), 2)
    groups = names(os.path.join(TOP, 'usr', 'src', 'etc', 'group'), 2)
    out = []
    for n, line in enumerate(open(proto), 1):
        w = line.split()
        if not w:
            continue
        if len(w) < 3 or w[0] not in 'fdlhbc' or not w[1].startswith('/'):
            die('%s line %d isn\'t understood' % (proto, n))
        kind, rel = w[0], prefix + w[1].lstrip('/')
        if kind in 'bc':
            continue
        if kind in 'lh':
            target = prefix + w[2].lstrip('/') if kind == 'h' else w[2]
            out.append(pkg_build.Member(rel, kind, 0o777 if kind == 'l' else 0,
                                        target=target))
            continue
        mode, _, owner = w[2].partition(':')
        uid, _, gid = owner.partition('.') if owner else ('0', '', '0')
        m = pkg_build.Member(rel, kind, int(mode, 8), int(uid), int(gid),
                             uname=users.get(int(uid), uid), gname=groups.get(int(gid), gid))
        if kind == 'f':
            if len(w) < 4:
                die('%s line %d has no file' % (proto, n))
            m.src = w[3]
            m.mtime = int(os.path.getmtime(m.src))
        out.append(m)
    return out


def is_config(m):
    if m.kind != 'f' or not under(m.rel, CONFIG):
        return False
    if m.rel.startswith('etc/'):
        with open(m.src, 'rb') as f:
            return f.read(2) != MAGIC
    return True


def cut(members, groups=GROUPS):
    """{package name: its members}, every package of groups"""
    out = {name: [] for name, comment, patterns in groups}
    home = {}           # each file's package, for the links to it
    stray = []
    for m in members:
        if under(m.rel, LEFT_OUT):
            continue
        if m.kind == 'h':
            if m.target not in home:
                die('/%s: a link to /%s, which comes after it or is left out'
                    % (m.rel, m.target))
            name = home[m.target]
        else:
            name = next((g[0] for g in groups if under(m.rel, g[2])), None)
            if name is None:
                stray.append(m.rel)
                continue
            home[m.rel] = name
        out[name].append(m)
    for name in out:
        out[name] = with_parents(out[name], members)
    # a directory in no package is still there if it's above what one has
    have = {m.rel for ms in out.values() for m in ms}
    stray = [p for p in stray if p not in have]
    if stray:
        die('in no package: ' + ', '.join('/' + p for p in stray))
    return out


def with_parents(members, every):
    """members, each with the directories above it that the root has, in
    order: a package makes the directories it needs as the root has them"""
    dirs = {m.rel: m for m in every if m.kind == 'd'}
    have = {m.rel for m in members}
    out = []
    for m in sorted(members, key=lambda m: m.rel.split('/')):
        parts = m.rel.split('/')
        for i in range(1, len(parts)):
            d = '/'.join(parts[:i])
            if d not in have:
                if d not in dirs:
                    die('/%s: the root has no directory /%s' % (m.rel, d))
                out.append(dirs[d])
                have.add(d)
        out.append(m)
    # a link after its file, whatever their names
    files = [m for m in out if m.kind != 'h']
    return files + [m for m in out if m.kind == 'h']


def meta_lines(name, comment, version, members):
    lines = [('name', name), ('version', version), ('comment', comment),
             ('origin', 'base/' + name.split('-', 1)[1])]
    lines += [('config', '/' + m.rel) for m in members if is_config(m)]
    if name == 'base-kernel':
        lines.append(('kernel', '/unix'))
    return lines


def contents(path):
    """What a package holds, but for times and its version: to compare two"""
    out = []
    with gzip.open(path) as z, tarfile.open(fileobj=z, mode='r|') as tar:
        for m in tar:
            data = tar.extractfile(m).read() if m.isfile() else b''
            if m.name == '+PKG':
                data = re.sub(rb'(?m)^version .*\n', b'', data)
            out.append((m.name, m.type, m.mode, m.uid, m.gid, m.linkname,
                        hashlib.sha256(data).hexdigest()))
    return out


def newest(previous, name):
    """The newest NAME-VERSION.pkg in previous, or None"""
    found = []
    for f in os.listdir(previous) if previous else []:
        if f.startswith(name + '-') and f.endswith('.pkg') and \
                re.fullmatch(re.escape(name) + r'-[^-]+\.pkg', f):
            found.append(f)
    if not found:
        return None
    found.sort(key=functools.cmp_to_key(lambda a, b: debcmp(a[len(name) + 1:-4],
                                                  b[len(name) + 1:-4])))
    return os.path.join(previous, found[-1])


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


def sha(path):
    with open(path, 'rb') as f:
        return hashlib.sha256(f.read()).hexdigest()


def times(path):
    """{member: (its contents' hash, its time)} of the package at path"""
    out = {}
    with gzip.open(path) as z, tarfile.open(fileobj=z, mode='r|') as tar:
        for m in tar:
            if m.isfile() and m.name != '+PKG':
                out[m.name] = (hashlib.sha256(tar.extractfile(m).read()).hexdigest(),
                               m.mtime)
    return out


def packages(proto, version, outdir, previous=None, src=False):
    os.makedirs(outdir, exist_ok=True)
    if src:
        groups = SRC_GROUPS
        every = [pkg_build.Member('usr', 'd', 0o755), pkg_build.Member('usr/src', 'd', 0o755)]
        every += read_proto(proto, 'usr/src/')
    else:
        groups = GROUPS
        every = read_proto(proto)
    cuts = cut(every, groups)
    made = []
    now = int(time.time())
    for name, comment, patterns in groups:
        members = cuts[name]
        old = newest(previous, name)
        if old:
            was = times(old)
            for m in members:
                if m.kind == 'f':
                    h, t = was.get(m.rel, (None, None))
                    m.mtime = t if h == sha(m.src) else now
        path = pkg_build.write(meta_lines(name, comment, version, members), [], members,
                               outdir)
        if old and contents(old) == contents(path):
            os.unlink(path)
            path = os.path.join(outdir, os.path.basename(old))
            shutil.copyfile(old, path)
        made.append(path)
    return made


def previous(outdir):
    url = pkg_self.server()
    keys = re.findall(r'"([0-9a-f]{64})"',
                      open(os.path.join(pkg_self.SRC, 'defaults.h')).read())
    index = pkg_publish.fetch(url + 'index')
    if not pkg_publish.signed_by(index, pkg_publish.fetch(url + 'index.sig'),
                                 [bytes.fromhex(k) for k in keys]):
        die('%sindex isn\'t signed by a key pkg has built in' % url)
    best = {}
    for name, version, size, sha, path in pkg_publish.entries(index)[1]:
        if name.startswith(('base-', 'src-')) and (
                name not in best or debcmp(version, best[name][0]) > 0):
            best[name] = (version, size, sha, path)
    shutil.rmtree(outdir, ignore_errors=True)
    os.makedirs(outdir)
    for name, (version, size, sha, path) in sorted(best.items()):
        data = pkg_publish.fetch(url + path)
        if len(data) != size or hashlib.blake2s(data).hexdigest() != sha:
            die('%s%s isn\'t the file the list names' % (url, path))
        with open(os.path.join(outdir, os.path.basename(path)), 'wb') as f:
            f.write(data)
    return sorted(best)


def records(pkgdir, outdir):
    os.makedirs(outdir, exist_ok=True)
    when = int(time.time())
    for f in sorted(os.listdir(pkgdir)):
        if not f.endswith('.pkg'):
            continue
        text, name = '', None
        with gzip.open(os.path.join(pkgdir, f)) as z, \
                tarfile.open(fileobj=z, mode='r|') as tar:
            for m in tar:
                data = tar.extractfile(m).read() if m.isfile() else None
                if m.name == '+PKG':
                    name = re.search(r'(?m)^name (.*)$', data.decode('ascii')).group(1)
                    text = data.decode('ascii') + 'installed %d\nfrom %sAll/%s\n' \
                        'server main\n' % (when, pkg_self.server(), f)
                elif m.isfile():
                    text += 'f\t%s\t%o\t%d\t%d\t%d\t%08x\n' % (
                        m.name, m.mode & 0o7777, m.uid, m.gid, len(data), zlib.crc32(data))
                elif m.issym() or m.islnk():
                    text += '%s\t%s\t%s\n' % ('l' if m.issym() else 'h', m.name, m.linkname)
        with open(os.path.join(outdir, name), 'w') as out:
            out.write(text)


def main():
    a = sys.argv[1:]
    src = a[1:2] == ['--src']
    if src:
        del a[1]
    if a[:1] == ['packages'] and len(a) in (4, 5):
        for path in packages(*a[1:], src=src):
            print(path)
    elif a[:1] == ['records'] and len(a) == 3:
        records(a[1], a[2])
    elif a[:1] == ['previous'] and len(a) == 2:
        print('%d packages' % len(previous(a[1])))
    else:
        sys.exit('usage: ' + __doc__.strip().split('\n\n')[1].strip())


if __name__ == '__main__':
    main()

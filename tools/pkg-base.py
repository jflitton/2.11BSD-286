#!/usr/bin/env python3
"""The system's own files as packages, which pkg installs, upgrades and
checks as it does any other (docs/pkg.md, "The system's packages").

  pkg-base.py packages PROTO VERSION OUTDIR [PREVIOUS]
  pkg-base.py records PACKAGES DIR

PROTO is a root's proto, as tools/build/proto.py writes it
(obj/nbuild/root.proto): each file's type, path, mode, owner and group,
and where its contents are.  packages cuts it into the packages that
GROUPS below lists, by path, and writes each to OUTDIR as
NAME-VERSION.pkg.  Left out are the devices, which MAKEDEV makes; pkg's
own records, in /var/db/pkg, and pkg's own package, which is a package
of its own (tools/pkg-self.py); and /lost+found, the file system's.  A
file with several names is in the package of the name it has in PROTO
first.  CONFIG says which files are the system's to change: pkg leaves
them as they are once they have been changed (docs/pkg.md).

With PREVIOUS, a directory of base packages made before (the ones on
the server), a package whose files are the same as in its newest
version there is copied from there, keeping that version, and only the
others are VERSION.  The same means the same paths, kinds, modes,
owners, groups, links and contents, and the same +PKG but for its
version: not the same times, which differ from build to build.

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


def read_proto(proto):
    """PROTO's entries, as Members, in its order"""
    users = names(os.path.join(TOP, 'usr', 'src', 'etc', 'master.passwd'), 2)
    groups = names(os.path.join(TOP, 'usr', 'src', 'etc', 'group'), 2)
    out = []
    for n, line in enumerate(open(proto), 1):
        w = line.split()
        if not w:
            continue
        if len(w) < 3 or w[0] not in 'fdlhbc' or not w[1].startswith('/'):
            die('%s line %d isn\'t understood' % (proto, n))
        kind, rel = w[0], w[1].lstrip('/')
        if kind in 'bc':
            continue
        if kind in 'lh':
            target = w[2].lstrip('/') if kind == 'h' else w[2]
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


def cut(members):
    """{package name: its members}, every package of GROUPS"""
    out = {name: [] for name, comment, patterns in GROUPS}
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
            name = next((g[0] for g in GROUPS if under(m.rel, g[2])), None)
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
             ('origin', 'base/' + name[5:])]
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


def packages(proto, version, outdir, previous=None):
    os.makedirs(outdir, exist_ok=True)
    groups = cut(read_proto(proto))
    made = []
    for name, comment, patterns in GROUPS:
        members = groups[name]
        path = pkg_build.write(meta_lines(name, comment, version, members), [], members,
                               outdir)
        old = newest(previous, name)
        if old and contents(old) == contents(path):
            os.unlink(path)
            path = os.path.join(outdir, os.path.basename(old))
            shutil.copyfile(old, path)
        made.append(path)
    return made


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
    if a[:1] == ['packages'] and len(a) in (4, 5):
        for path in packages(*a[1:]):
            print(path)
    elif a[:1] == ['records'] and len(a) == 3:
        records(a[1], a[2])
    else:
        sys.exit('usage: ' + __doc__.strip().split('\n\n')[1].strip())


if __name__ == '__main__':
    main()

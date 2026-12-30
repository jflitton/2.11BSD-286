#!/usr/bin/env python3
"""Make a pkg package from a directory.

  pkg-build.py DIR [OUTDIR]

DIR holds the package's +PKG (docs/pkg-internals.md) and its files laid out as they
are installed, from /: DIR/usr/local/hello becomes /usr/local/hello.  A
+DESC file there, if there is one, is the package's description.  Writes
OUTDIR/NAME-VERSION.pkg (OUTDIR is the current directory if not given) and
prints its path.

The +PKG in the package has format, name, version, comment, abi (the
system's, unless DIR's +PKG names another) and flatsize (the bytes of its
files) first, then DIR's other lines, then the description as desc lines.
Files keep their modes and modification times and are owned by root.
Symbolic links stay links.  A file with several names is one file, with
its other names as links to it (hard links).  macOS's clutter (.DS_Store,
._ files) is left out.  The output is the same each time for the same DIR.

The format is 1, which every pkg reads, unless the package has a hard
link, or a config or kernel line, which pkg 0.8 first understood: then 2.
With a needs line, which names the packages this one needs and pkg 0.21
first understood, it is 3.

write() makes a package from a list of members instead, each with its
owner, group and mode (tools/pkg-base.py).
"""
import gzip, io, os, re, stat, sys, tarfile, zlib

NAME = re.compile(r'[a-z0-9][a-z0-9+._-]{0,63}$')
VERSION = re.compile(r'[A-Za-z0-9+._~-]{1,64}$')
KEY = re.compile(r'[a-z][a-z0-9_]*$')
ABI = '2.11BSD:1:i286'
FORMAT = '1'            # what pkg 0.7 and before read
FORMAT2 = '2'           # hard links, and config and kernel lines: pkg 0.8
FORMAT3 = '3'           # needs lines: pkg 0.21
FORMAT4 = '4'           # needs lines with a version: pkg 1.1p3
PKGDIR = 'var/db/pkg'
METAMAX = 4096          # the most of a +PKG pkg reads
MAXNAMLEN = 63          # of a name in a directory, on 2.11BSD
MAXPATHLEN = 255


def die(msg):
    sys.exit('pkg-build: %s' % msg)


def read_meta(top):
    """+PKG's lines, as (key, value), and +DESC's"""
    path = os.path.join(top, '+PKG')
    lines = []
    try:
        text = open(path, encoding='ascii').read()
    except (OSError, UnicodeDecodeError) as e:
        die('%s: %s' % (path, e))
    for n, line in enumerate(text.splitlines(), 1):
        if not line or line.startswith('#'):
            continue
        key, sep, value = line.partition(' ')
        if not sep or not value:
            die('%s line %d has no value' % (path, n))
        if not KEY.match(key):
            die('%s line %d: %r isn\'t a key' % (path, n, key))
        if key in ('format', 'installed', 'from', 'server', 'flatsize', 'desc'):
            die('%s: pkg-build or pkg writes %s, not +PKG' % (path, key))
        lines.append((key, value))
    meta = dict(lines)
    for key in ('name', 'version', 'comment'):
        if key not in meta:
            die('%s has no %s line' % (path, key))
    for key in ('name', 'version', 'comment', 'abi'):
        if sum(k == key for k, v in lines) > 1:
            die('%s has two %s lines' % (path, key))
    if not NAME.match(meta['name']) or meta['name'].endswith('.pkg'):
        die('%s: name %r isn\'t allowed (docs/pkg-internals.md)' % (path, meta['name']))
    if not VERSION.match(meta['version']):
        die('%s: version %r isn\'t allowed (docs/pkg-internals.md)' % (path, meta['version']))
    if '\t' in meta['comment']:
        die('%s: the comment has a tab in it' % path)
    desc = []
    path = os.path.join(top, '+DESC')
    if os.path.exists(path):
        try:
            desc = open(path, encoding='ascii').read().rstrip('\n').split('\n')
        except (OSError, UnicodeDecodeError) as e:
            die('%s: %s' % (path, e))
    return lines, desc


def check_path(rel):
    if any(ord(c) < 0x20 or ord(c) >= 0x7f for c in rel):
        die('%r: only printable ASCII is allowed in names' % rel)
    if len(rel) + 1 > MAXPATHLEN:
        die('/%s: longer than %d bytes' % (rel, MAXPATHLEN))
    if any(len(part) > MAXNAMLEN for part in rel.split('/')):
        die('/%s: a name in it is longer than %d bytes' % (rel, MAXNAMLEN))
    if rel == PKGDIR or rel.startswith(PKGDIR + '/'):
        die('/%s: nothing may go in pkg\'s own directory' % rel)
    if rel.startswith('+'):
        die('%s: names starting with + are reserved' % rel)


def walk(top):
    """(relative path, full path) of everything under top, sorted, with +PKG, +DESC and
    clutter left out."""
    out = []
    for dirpath, dirs, files in os.walk(top):
        dirs.sort()
        rel_dir = os.path.relpath(dirpath, top)
        for name in dirs + files:
            if name == '.DS_Store' or name.startswith('._'):
                continue
            rel = name if rel_dir == '.' else rel_dir + '/' + name
            if rel not in ('+PKG', '+DESC'):
                out.append((rel, os.path.join(dirpath, name)))
    return sorted(out)


class Member:
    """What goes in a package: rel, its path from /; kind, 'f' (a file,
    whose contents are in the file src), 'd', 'l' (a symbolic link to
    target) or 'h' (another name of the file target, a path in the
    package that comes before it); mode, uid, gid and mtime."""
    def __init__(self, rel, kind, mode=0o644, uid=0, gid=0, mtime=0, src=None,
                 target=None, uname='root', gname='root'):
        self.rel, self.kind, self.mode, self.uid, self.gid = rel, kind, mode, uid, gid
        self.mtime, self.src, self.target = mtime, src, target
        self.uname, self.gname = uname, gname


def members_of(top):
    """DIR's members, in the order walk() gives them"""
    out, seen = [], {}
    for rel, full in walk(top):
        check_path(rel)
        st = os.lstat(full)
        m = Member(rel, None, stat.S_IMODE(st.st_mode), mtime=int(st.st_mtime), src=full)
        if stat.S_ISLNK(st.st_mode):
            m.kind, m.target = 'l', os.readlink(full)
        elif stat.S_ISDIR(st.st_mode):
            m.kind = 'd'
        elif stat.S_ISREG(st.st_mode):
            key = (st.st_dev, st.st_ino)
            if st.st_nlink > 1 and key in seen:
                m.kind, m.target = 'h', seen[key]
            else:
                m.kind = 'f'
                seen[key] = rel
        else:
            die('%s: only files, directories and symbolic links can go in a package' % rel)
        out.append(m)
    return out


def build(top, outdir):
    lines, desc = read_meta(top)
    return write(lines, desc, members_of(top), outdir)


def write(lines, desc, members, outdir):
    """The package of +PKG's lines (key, value) and description lines, with
    members, written to OUTDIR/NAME-VERSION.pkg: its path"""
    meta = dict(lines)
    flatsize = 0
    names = {}
    for m in members:
        check_path(m.rel)
        if m.rel in names:
            die('%s: in the package twice' % m.rel)
        if m.kind == 'h' and names.get(m.target) != 'f':
            die('%s: another name of %s, which isn\'t a file before it' % (m.rel, m.target))
        names[m.rel] = m.kind
        if m.kind == 'f':
            flatsize += os.path.getsize(m.src)
    for key, path in lines:
        if key not in ('shell', 'config', 'kernel'):
            continue
        if not path.startswith('/') or set(path[1:].split('/')) & {'', '.', '..'} or \
                names.get(path[1:]) not in (('f', 'l', 'h') if key == 'shell' else ('f',)):
            die('%s %s: should be a path from /, of a file in the package' % (key, path))
    for key, value in lines:
        if key == 'needs' and not all(
                NAME.match(name) and (not op or VERSION.match(version))
                for name, op, version in (n.partition('>=') for n in value.split())):
            die('needs %s: should be names of packages, with spaces between them, each alone '
                'or as NAME>=VERSION' % value)
    config = {path[1:] for key, path in lines if key == 'config'}
    for m in members:
        if m.kind == 'h' and (m.rel in config or m.target in config):
            die('%s: a config file can\'t have another name' % m.rel)
    new = any(m.kind == 'h' for m in members) or \
        any(key in ('config', 'kernel') for key, v in lines)
    needs = [v for key, v in lines if key == 'needs']
    form = FORMAT4 if '>=' in ' '.join(needs) else FORMAT3 if needs else \
        FORMAT2 if new else FORMAT
    head = [('format', form), ('name', meta['name']),
            ('version', meta['version']), ('comment', meta['comment']),
            ('abi', meta.get('abi', ABI)), ('flatsize', str(flatsize))]
    rest = [(k, v) for k, v in lines if k not in dict(head)]
    text = ''.join('%s %s\n' % kv for kv in head + rest)
    text += ''.join('desc %s\n' % line for line in desc)
    pkg = text.encode('ascii')
    if len(pkg) > METAMAX:
        die('+PKG would be %d bytes, more than the %d pkg reads: shorten +DESC'
            % (len(pkg), METAMAX))
    raw = io.BytesIO()
    crcs = []
    with tarfile.open(fileobj=raw, mode='w', format=tarfile.USTAR_FORMAT,
                      encoding='ascii') as tar:
        info = tarfile.TarInfo('+PKG')
        info.size, info.mode, info.mtime = len(pkg), 0o644, 0
        tar.addfile(info, io.BytesIO(pkg))
        for m in members:
            info = tarfile.TarInfo(m.rel)
            info.mode, info.mtime = m.mode, m.mtime
            info.uid, info.gid, info.uname, info.gname = m.uid, m.gid, m.uname, m.gname
            if m.kind == 'l':
                info.type, info.linkname = tarfile.SYMTYPE, m.target
                tar.addfile(info)
            elif m.kind == 'h':
                info.type, info.linkname = tarfile.LNKTYPE, m.target
                tar.addfile(info)
            elif m.kind == 'd':
                info.type = tarfile.DIRTYPE
                tar.addfile(info)
            else:
                info.size = os.path.getsize(m.src)
                with open(m.src, 'rb') as f:
                    data = f.read()
                crcs.append((tar.offset, zlib.crc32(data)))
                tar.addfile(info, io.BytesIO(data))
    out = os.path.join(outdir, '%s-%s.pkg' % (meta['name'], meta['version']))
    with open(out, 'wb') as f:
        with gzip.GzipFile(filename='', mode='wb', fileobj=f, mtime=0, compresslevel=9) as z:
            z.write(with_crcs(raw.getvalue(), crcs))
    return out


def with_crcs(archive, crcs):
    """The archive with each file's CRC-32 in its header's last 12 bytes,
    which ustar leaves unused: 11 octal digits and a NUL.  pkg 0.9
    records that CRC instead of computing it; tar and earlier pkg ignore
    those 12 bytes.  crcs is (header offset, CRC) for each file."""
    buf = bytearray(archive)
    for off, crc in crcs:
        h = buf[off:off + 512]
        h[500:512] = b'%011o\0' % crc
        h[148:156] = b' ' * 8
        h[148:155] = b'%06o\0' % sum(h)
        buf[off:off + 512] = h
    return bytes(buf)


def main():
    if len(sys.argv) not in (2, 3):
        sys.exit('usage: ' + __doc__.strip().split('\n\n')[1].strip())
    print(build(sys.argv[1], sys.argv[2] if len(sys.argv) == 3 else '.'))


if __name__ == '__main__':
    main()

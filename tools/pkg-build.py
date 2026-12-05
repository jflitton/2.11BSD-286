#!/usr/bin/env python3
"""Make a pkg package from a directory.

  pkg-build.py DIR [OUTDIR]

DIR holds the package's +PKG (docs/pkg.md) and its files laid out as they
are installed, from /: DIR/usr/local/hello becomes /usr/local/hello.  A
+DESC file there, if there is one, is the package's description.  Writes
OUTDIR/NAME-VERSION.pkg (OUTDIR is the current directory if not given) and
prints its path.

The +PKG in the package has format, name, version, comment, abi (the
system's, unless DIR's +PKG names another) and flatsize (the bytes of its
files) first, then DIR's other lines, then the description as desc lines.
Files keep their modes and modification times and are owned by root.
Symbolic links stay links; a file with several names becomes separate
copies.  macOS's clutter (.DS_Store, ._ files) is left out.  The output is
the same each time for the same DIR.
"""
import gzip, io, os, re, stat, sys, tarfile

NAME = re.compile(r'[a-z0-9][a-z0-9+._-]{0,63}$')
VERSION = re.compile(r'[A-Za-z0-9+._~-]{1,64}$')
KEY = re.compile(r'[a-z][a-z0-9_]*$')
ABI = '2.11BSD:1:i286'
FORMAT = '1'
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
        if key in ('installed', 'from', 'server', 'flatsize', 'desc'):
            die('%s: pkg-build or pkg writes %s, not +PKG' % (path, key))
        lines.append((key, value))
    meta = dict(lines)
    for key in ('name', 'version', 'comment'):
        if key not in meta:
            die('%s has no %s line' % (path, key))
    for key in ('format', 'name', 'version', 'comment', 'abi'):
        if sum(k == key for k, v in lines) > 1:
            die('%s has two %s lines' % (path, key))
    if meta.get('format', FORMAT) != FORMAT:
        die('%s: this pkg-build makes format %s' % (path, FORMAT))
    if not NAME.match(meta['name']) or meta['name'].endswith('.pkg'):
        die('%s: name %r isn\'t allowed (docs/pkg.md)' % (path, meta['name']))
    if not VERSION.match(meta['version']):
        die('%s: version %r isn\'t allowed (docs/pkg.md)' % (path, meta['version']))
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


def build(top, outdir):
    lines, desc = read_meta(top)
    meta = dict(lines)
    members = walk(top)
    flatsize = 0
    for rel, full in members:
        check_path(rel)
        st = os.lstat(full)
        if stat.S_ISREG(st.st_mode):
            flatsize += st.st_size
        elif not (stat.S_ISDIR(st.st_mode) or stat.S_ISLNK(st.st_mode)):
            die('%s: only files, directories and symbolic links can go in a package' % rel)
    for key, shell in lines:
        if key != 'shell':
            continue
        full = os.path.join(top, shell[1:])
        if not shell.startswith('/') or set(shell[1:].split('/')) & {'', '.', '..'} or \
                not (os.path.islink(full) or os.path.isfile(full)):
            die('shell %s: should be a path from /, of a file in the package' % shell)
    head = [('format', FORMAT), ('name', meta['name']), ('version', meta['version']),
            ('comment', meta['comment']), ('abi', meta.get('abi', ABI)),
            ('flatsize', str(flatsize))]
    rest = [(k, v) for k, v in lines if k not in dict(head)]
    text = ''.join('%s %s\n' % kv for kv in head + rest)
    text += ''.join('desc %s\n' % line for line in desc)
    pkg = text.encode('ascii')
    if len(pkg) > METAMAX:
        die('+PKG would be %d bytes, more than the %d pkg reads: shorten +DESC'
            % (len(pkg), METAMAX))
    raw = io.BytesIO()
    with tarfile.open(fileobj=raw, mode='w', format=tarfile.USTAR_FORMAT,
                      encoding='ascii') as tar:
        info = tarfile.TarInfo('+PKG')
        info.size, info.mode, info.mtime = len(pkg), 0o644, 0
        tar.addfile(info, io.BytesIO(pkg))
        for rel, full in members:
            st = os.lstat(full)
            info = tarfile.TarInfo(rel)
            info.mode = stat.S_IMODE(st.st_mode)
            info.mtime = int(st.st_mtime)
            info.uid = info.gid = 0
            info.uname = info.gname = 'root'
            if stat.S_ISLNK(st.st_mode):
                info.type = tarfile.SYMTYPE
                info.linkname = os.readlink(full)
                tar.addfile(info)
            elif stat.S_ISDIR(st.st_mode):
                info.type = tarfile.DIRTYPE
                tar.addfile(info)
            else:
                info.size = st.st_size
                with open(full, 'rb') as f:
                    tar.addfile(info, f)
    out = os.path.join(outdir, '%s-%s.pkg' % (meta['name'], meta['version']))
    with open(out, 'wb') as f:
        with gzip.GzipFile(filename='', mode='wb', fileobj=f, mtime=0, compresslevel=9) as z:
            z.write(raw.getvalue())
    return out


def main():
    if len(sys.argv) not in (2, 3):
        sys.exit('usage: ' + __doc__.strip().split('\n\n')[1].strip())
    print(build(sys.argv[1], sys.argv[2] if len(sys.argv) == 3 else '.'))


if __name__ == '__main__':
    main()

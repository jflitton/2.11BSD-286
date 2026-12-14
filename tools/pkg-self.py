#!/usr/bin/env python3
"""pkg as a package of its own.

  pkg-self.py record DEST        record the pkg installed under DEST as a
                                 package installed from the repository
  pkg-self.py package DEST DIR   make DIR/pkg-VERSION.pkg of the same files

DEST is a root the build installed into (obj/nbuild/dest).  The record,
DEST/var/db/pkg/installed/pkg, says what pkg would if it had installed
the package: so pkg upgrade replaces this pkg with the next, and pkg
check checks it.  tools/build/build.sh writes the record before it
makes the root's proto.
"""
import gzip, importlib.util, os, re, shutil, sys, tarfile, tempfile, time, zlib

TOOLS = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(TOOLS, '..', 'usr', 'src', 'local', 'pkg')
FILES = ('usr/local/pkg', 'usr/local/man/cat8/pkg.0')
COMMENT = 'Installs software from packages'
DESC = '''pkg installs, upgrades and removes packages: programs and their files,
made to be installed together.  It gets them from repositories on the
network, whose signed lists say what they have, or from package files.
Its commands follow FreeBSD's pkg(8).
'''

spec = importlib.util.spec_from_file_location('pkg_build',
                                              os.path.join(TOOLS, 'pkg-build.py'))
pkg_build = importlib.util.module_from_spec(spec)
spec.loader.exec_module(pkg_build)


def die(msg):
    sys.exit('pkg-self: %s' % msg)


def define(path, name):
    m = re.search(r'#define\s+%s\s+(.*)' % name, open(path).read())
    if not m:
        die('%s has no %s' % (path, name))
    return m.group(1)


def version():
    return define(os.path.join(SRC, 'pkg.h'), 'PKG_VERSION').split('"')[1]


def server():
    """main's address, as defaults.h has it: "http://..." ABI "/" """
    abi = define(os.path.join(SRC, 'pkg.h'), 'ABI').split('"')[1]
    s = define(os.path.join(SRC, 'defaults.h'), 'DEFAULT_SERVER')
    return ''.join(re.findall(r'"([^"]*)"', s.replace('ABI', '"%s"' % abi)))


def numbers(name, field):
    """name -> number, from usr/src/etc's master.passwd or group"""
    out = {}
    for line in open(os.path.join(SRC, '..', '..', 'etc', name)):
        w = line.split(':')
        if len(w) > field and w[field].isdigit():
            out[w[0]] = int(w[field])
    return out


def installed(dest):
    """The mode, owner and group install gave each file under dest, from
    the build's meta (tools/build/proto.py): the file's own mode is the
    build host's.  - is whoever runs make, which is root, and = is no
    change."""
    out = {}
    meta = os.path.join(os.path.dirname(os.path.abspath(dest)), 'meta')
    if os.path.exists(meta):
        for line in open(meta):
            w = line.split()
            if len(w) < 4:
                continue
            mode, owner, group = out.get(w[0].lstrip('/'), (None, 'root', 'wheel'))
            if w[1].isdigit():
                mode = int(w[1], 8)
            if w[2] != '=':
                owner = 'root' if w[2] == '-' else w[2]
            if w[3] != '=':
                group = 'wheel' if w[3] == '-' else w[3]
            out[w[0].lstrip('/')] = (mode, owner, group)
    return out


def package(dest, outdir):
    top = tempfile.mkdtemp(prefix='pkg-self.')
    how = installed(dest)
    users, groups = numbers('master.passwd', 2), numbers('group', 2)
    try:
        tree = os.path.join(top, 'pkg-' + version())
        for rel in FILES:
            full = os.path.join(dest, rel)
            if not os.path.isfile(full):
                die('%s isn\'t there: build the system first' % full)
            os.makedirs(os.path.dirname(os.path.join(tree, rel)), exist_ok=True)
            shutil.copy2(full, os.path.join(tree, rel))
        with open(os.path.join(tree, '+PKG'), 'w') as f:
            f.write('name pkg\nversion %s\ncomment %s\norigin local/pkg\n'
                    % (version(), COMMENT))
        with open(os.path.join(tree, '+DESC'), 'w') as f:
            f.write(DESC)
        lines, desc = pkg_build.read_meta(tree)
        members = pkg_build.members_of(tree)
        for m in members:
            if m.rel in how:
                mode, m.uname, m.gname = how[m.rel]
                if mode is not None:
                    m.mode = mode
                m.uid, m.gid = users[m.uname], groups[m.gname]
        return pkg_build.write(lines, desc, members, outdir)
    finally:
        shutil.rmtree(top)


def record(dest):
    top = tempfile.mkdtemp(prefix='pkg-self.')
    try:
        path = package(dest, top)
        with gzip.open(path) as z, tarfile.open(fileobj=z, mode='r|') as tar:
            text = ''
            for m in tar:
                data = tar.extractfile(m).read() if m.isfile() else None
                if m.name == '+PKG':
                    text = data.decode('ascii') + 'installed %d\nfrom %sAll/%s\nserver main\n' \
                        % (int(time.time()), server(), os.path.basename(path))
                elif m.isfile():
                    text += 'f\t%s\t%o\t%d\t%d\t%d\t%08x\n' % (
                        m.name, m.mode & 0o7777, m.uid, m.gid, len(data), zlib.crc32(data))
    finally:
        shutil.rmtree(top)
    d = os.path.join(dest, 'var', 'db', 'pkg', 'installed')
    os.makedirs(d, mode=0o755, exist_ok=True)
    with open(os.path.join(d, 'pkg'), 'w') as f:
        f.write(text)
    os.chmod(os.path.join(d, 'pkg'), 0o644)


def main():
    a = sys.argv[1:]
    if a[:1] == ['record'] and len(a) == 2:
        record(a[1])
    elif a[:1] == ['package'] and len(a) == 3:
        print(package(a[1], a[2]))
    else:
        sys.exit('usage: ' + __doc__.strip().split('\n\n')[1].strip())


if __name__ == '__main__':
    main()

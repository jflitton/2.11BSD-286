#!/usr/bin/env python3
"""The system's own packages (tools/pkg-base.py), installed and upgraded by
pkg on the host.

  base.py PKG PROTO SRCPROTO

PROTO is the root the build made (obj/nbuild/root.proto), and SRCPROTO
the sources tools/srcmk.py lists for /usr/src.  The system's packages
are made from PROTO, and pkg installs every one into an empty root (pkg
-r).  That root must then match PROTO, entry for entry: each file's
contents and mode, the owner and group each record gives it (pkg runs
as a user here, and gives no file away), each hard link, each symbolic
link and each directory, with nothing extra except pkg's own records,
and nothing missing except what pkg-base.py leaves out.  The records must be the ones
pkg-base.py writes for an image, and pkg check must pass.  And no program or
script may name a file or directory that only another optional package has,
unless its own package needs that one (NEEDS in pkg-base.py), because a
system can be without the optional ones.  A base- package needs none.

Then a patch: the same root with a program, a config file and the
kernel changed.  Only the packages that hold those files are made
again, at the patch's version; pkg upgrades those, keeps the config file the
system changed with the new one beside it, and keeps the old kernel.

Then a release that gives every package its version (--all), with the
patch's files.  Each file must keep its time, and pkg must upgrade every
package and leave the config files the system changed as they are, with no
new one beside them.  Made once more, the packages must be the same files.

The sources' packages are installed into another empty root, which must
then have the sources under /usr/src.  A patch to one source file
remakes only that file's package, with that file's modification time
now and the other files' times unchanged.
"""
import importlib.util, os, re, shutil, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.join(HERE, '..', '..', 'tools')
PKG = os.path.abspath(sys.argv[1])
PROTO = os.path.abspath(sys.argv[2])
SRCPROTO = os.path.abspath(sys.argv[3])
# on the repository's volume, which tells names apart by case (/usr/ucb/Mail
# and mail), where the host's temporary directory may not
WORK = os.path.join(HERE, '..', '..', 'obj', 'tests', 'pkg-base')
ROOT = os.path.join(WORK, 'root')
SRCROOT = os.path.join(WORK, 'srcroot')
passed = failed = 0

spec = importlib.util.spec_from_file_location('pkg_base', os.path.join(TOOLS, 'pkg-base.py'))
pkg_base = importlib.util.module_from_spec(spec)
spec.loader.exec_module(pkg_base)


def check(ok, what, detail=''):
    global passed, failed
    if ok:
        passed += 1
        print('ok   %s' % what)
    else:
        failed += 1
        print('FAIL %s\n%s' % (what, ''.join('     | %s\n' % l for l in str(detail)
                                                  .splitlines()[:40])))


def pkg(*args, root=None):
    p = subprocess.run([PKG, '-r', root or ROOT] + list(args), capture_output=True,
                       text=True)
    return p.returncode, p.stdout + p.stderr


def tool(*args):
    return subprocess.run([sys.executable, '-I', os.path.join(TOOLS, 'pkg-base.py')] +
                          list(args), check=True, capture_output=True, text=True).stdout


def install(paths, root=None):
    """pkg add each package, after the packages it needs, as pkg add refuses
    it before; what went wrong"""
    bad = []
    by_name = {os.path.basename(p).rsplit('-', 1)[0]: p for p in paths}
    order = []

    def place(name):
        if name in by_name and by_name[name] not in order:
            for n in pkg_base.needs(name):
                place(n)
            order.append(by_name[name])
    for name in by_name:
        place(name)
    for path in order:
        code, out = pkg('add', path, root=root)
        if code:
            bad.append(out)
    return bad


def contents(path):
    """A file's contents, though its mode may not let its owner read it"""
    mode = os.lstat(path).st_mode & 0o7777
    if not mode & 0o400:
        os.chmod(path, mode | 0o400)
    try:
        return open(path, 'rb').read()
    finally:
        if not mode & 0o400:
            os.chmod(path, mode)


def remove(top):
    for dirpath, dirs, files in os.walk(top):
        for d in dirs:
            os.chmod(os.path.join(dirpath, d), 0o755)
    shutil.rmtree(top)


def compare(proto, root=None, prefix=''):
    """How the root differs from proto, as lines"""
    ROOT = root or globals()['ROOT']
    members = pkg_base.read_proto(proto, prefix)
    if prefix:
        members = [pkg_base.pkg_build.Member(d, 'd', 0o755) for d in ('usr', 'usr/src')] + \
            members
    want = {}
    for m in members:
        if not pkg_base.under(m.rel, pkg_base.LEFT_OUT):
            want[m.rel] = m
    records = {}
    for name in os.listdir(os.path.join(ROOT, 'var', 'db', 'pkg', 'installed')):
        for line in open(os.path.join(ROOT, 'var', 'db', 'pkg', 'installed', name)):
            f = line.rstrip('\n').split('\t')
            if f[0] == 'f':
                records[f[1]] = (int(f[2], 8), int(f[3]), int(f[4]))
    out = []
    seen = set()
    for dirpath, dirs, files in os.walk(ROOT):
        for n in dirs + files:
            rel = os.path.relpath(os.path.join(dirpath, n), ROOT)
            if rel == 'var/db/pkg' or rel.startswith('var/db/pkg/') or \
                    (rel in ('var', 'var/db') and rel not in want):
                continue        # pkg's own
            seen.add(rel)
            if rel not in want:
                out.append('/%s: not in the proto' % rel)
    for rel, m in want.items():
        full = os.path.join(ROOT, rel)
        if rel not in seen:
            out.append('/%s: missing' % rel)
        elif m.kind == 'd':
            if not os.path.isdir(full) or os.path.islink(full):
                out.append('/%s: not a directory' % rel)
            elif os.stat(full).st_mode & 0o7777 != m.mode:
                out.append('/%s: mode %o, not %o' % (rel, os.stat(full).st_mode & 0o7777,
                                                     m.mode))
        elif m.kind == 'l':
            if not os.path.islink(full) or os.readlink(full) != m.target:
                out.append('/%s: not a link to %s' % (rel, m.target))
        elif m.kind == 'h':
            if not os.path.samefile(full, os.path.join(ROOT, m.target)):
                out.append('/%s: not another name of /%s' % (rel, m.target))
        else:
            st = os.lstat(full)
            if contents(full) != open(m.src, 'rb').read():
                out.append('/%s: different contents' % rel)
            if st.st_mode & 0o7777 != m.mode:
                out.append('/%s: mode %o, not %o' % (rel, st.st_mode & 0o7777, m.mode))
            if records.get(rel) != (m.mode, m.uid, m.gid):
                out.append('/%s: recorded as %s, not %s' % (rel, records.get(rel),
                                                            (m.mode, m.uid, m.gid)))
    return out


def recorded(top):
    """The f, l and h lines of each record under top"""
    out = {}
    for name in os.listdir(top):
        out[name] = sorted(l for l in open(os.path.join(top, name))
                           if l[:2] in ('f\t', 'l\t', 'h\t'))
    return out


def unreadable(proto):
    """What pkg check, run by a user here, says of the files the proto's
    modes give no one to read: root, on the system, reads them"""
    return sorted('%s-2: can\'t read /%s\n' % (name, m.rel)
                  for name, ms in pkg_base.cut(pkg_base.read_proto(proto)).items()
                  for m in ms if m.kind == 'f' and not m.mode & 0o400)


# Directories programs only search, which may be missing: ld's for libraries,
# login's for commands, ex's for tags and the news programs' for their files
# (/usr/lib), cpp's for headers, and rb's and sb's for a restricted user's files
SEARCHED = ['usr/local/lib', 'usr/games', 'usr/lib', 'usr/include',
            'usr/spool/uucppublic']


def reach(name):
    """The packages name's programs can count on besides the base- ones: itself,
    unless it is a base- package, the packages it needs, and those they need"""
    out, more = set(), [] if pkg_base.base(name) else [name]
    while more:
        n = more.pop()
        if n not in out:
            out.add(n)
            more += pkg_base.needs(n)
    return out


def needed(proto):
    """The paths a package's programs and scripts name that only a package it
    does not need has, as lines.  A base- package needs no other.  A path not
    in the proto counts as the nearest directory above it that is:
    /usr/spool/uucp/LCK.tty00 needs /usr/spool/uucp.  A script may name what
    it first tests for (test -x /usr/sbin/ac), and its comments don't count."""
    cuts = pkg_base.cut(pkg_base.read_proto(proto))
    home = {}
    for name, ms in cuts.items():
        for m in ms:
            home.setdefault(m.rel, set()).add(name)
    out = set()
    for name, ms in cuts.items():
        ok = reach(name)
        for m in ms:
            if m.kind != 'f' or not m.mode & 0o111:
                continue
            data = open(m.src, 'rb').read()
            tested = []
            if data[:2] != pkg_base.MAGIC:
                data = re.sub(rb'(?m)^\s*#.*$', b'', data)
                tested = re.findall(rb'\btest -[a-z] /([\w./+-]+)', data)
            for path in re.findall(rb'/((?:usr|etc|var|bin|lib|sbin)/[\w./+-]+)', data):
                if path in tested:
                    continue
                path = path.decode()
                while path and path not in home:
                    path = path.rpartition('/')[0]
                if path and path not in SEARCHED and not home[path] & ok and \
                        not any(pkg_base.base(n) for n in home[path]):
                    out.add('/%s, in %s, names /%s, in %s' % (
                        m.rel, name, path, ' and '.join(sorted(home[path]))))
    return sorted(out)


def unknown(proto):
    """The settings the packages' messages name that nothing knows, or longer lines
    than a screen's, as lines.  /etc/rc.conf has a setting turned off, or the package's
    own script in /usr/local/etc/rc.d takes it as off when /etc/rc.conf does not have it"""
    conf = next(open(m.src).read() for m in pkg_base.read_proto(proto)
                if m.rel == 'etc/rc.conf')
    own = {name: ''.join(open(m.src).read() for m in ms
                         if m.rel.startswith('usr/local/etc/rc.d/') and m.kind == 'f')
           for name, ms in pkg_base.cut(pkg_base.read_proto(proto)).items()}
    out = []
    for name, lines in pkg_base.MESSAGES.items():
        out += ['%s: too long: %s' % (name, l) for l in lines if len(l) > 79]
        out += ['%s: %s=NO is not in /etc/rc.conf' % (name, v)
                for v in re.findall(r'(\w+)=YES', ' '.join(lines))
                if not re.search('(?m)^%s=NO$' % v, conf) and
                '"${%s-NO}" = YES' % v not in own[name]]
    return out


def main():
    if os.path.exists(WORK):
        remove(WORK)
    os.makedirs(WORK)
    v1 = os.path.join(WORK, 'v1')
    made = tool('packages', PROTO, '2', v1).split()
    check(len(made) == len(pkg_base.PACKAGES), 'a package for each of the system\'s', made)
    found = needed(PROTO)
    check(not found, 'no program needs a package that its own does not name',
          '\n'.join(found))
    os.makedirs(ROOT)
    found = unknown(PROTO)
    check(not found, 'what the packages\' messages say to set is a setting',
          '\n'.join(found))
    bad = install(made)
    check(not bad, 'pkg installs them all', '\n'.join(bad))
    code, out = pkg('info', 'lp')
    check('\nMessage        :\n%s\n' % pkg_base.MESSAGES['lp'][0] in out,
          'pkg info shows a package\'s message', out)
    diffs = compare(PROTO)
    check(not diffs, 'the root is the proto\'s', '\n'.join(diffs))
    code, out = pkg('check', '-a')
    want = unreadable(PROTO)
    check(code == (1 if want else 0) and sorted(out.splitlines(True)) == want,
          'pkg check passes, but for what only root can read', out)
    code, out = pkg('info')
    check(code == 0 and out.count('\n') == len(made) and 'base-runtime-2 ' in out,
          'pkg info lists them', out)
    images = os.path.join(WORK, 'records')
    tool('records', v1, images)
    check(recorded(images) == recorded(os.path.join(ROOT, 'var', 'db', 'pkg', 'installed')),
          'the records for an image are the ones pkg keeps', sorted(os.listdir(images)))
    for f in sorted(os.listdir(images)):
        text = open(os.path.join(images, f)).read()
        if 'server main\n' not in text or 'from http' not in text:
            check(False, 'the records for an image say where the packages came from', text)
            break
    else:
        check(True, 'the records for an image say where the packages came from')

    # a patch: ls, rc.conf and the kernel changed
    src = {}
    for m in pkg_base.read_proto(PROTO):
        if m.kind == 'f':
            src[m.rel] = m.src
    patch = os.path.join(WORK, 'patch')
    os.makedirs(patch)
    changed = {'bin/ls': b'\x86\x02a new ls\n', 'etc/rc.conf': b'# a new rc.conf\n',
               'unix': b'\x86\x02a new kernel\n'}
    lines = []
    for line in open(PROTO):
        w = line.split()
        if len(w) >= 4 and w[0] == 'f' and w[1][1:] in changed:
            f = os.path.join(patch, w[1][1:].replace('/', '_'))
            with open(f, 'wb') as fh:
                fh.write(changed[w[1][1:]])
            w[3] = f
            line = ' '.join(w) + '\n'
        lines.append(line)
    proto2 = os.path.join(WORK, 'root2.proto')
    with open(proto2, 'w') as f:
        f.writelines(lines)
    v2 = os.path.join(WORK, 'v2')
    made2 = [os.path.basename(p) for p in tool('packages', proto2, '2p1', v2, v1).split()]
    new = sorted(p for p in made2 if p.endswith('-2p1.pkg'))
    check(new == ['base-kernel-2p1.pkg', 'base-runtime-2p1.pkg'] and
          len(made2) == len(made), 'a patch makes again only what changed', made2)
    mine = 'my own rc.conf\n'
    with open(os.path.join(ROOT, 'etc', 'rc.conf'), 'w') as f:
        f.write(mine)
    with open(os.path.join(ROOT, 'etc', 'hosts'), 'a') as f:
        f.write('10.0.0.1 mine\n')
    hosts = open(os.path.join(ROOT, 'etc', 'hosts')).read()
    outs = []
    for p in new:
        code, out = pkg('add', os.path.join(v2, p))
        outs.append(out)
        check(code == 0, 'pkg upgrades to %s' % p, out)
    out = ''.join(outs)
    root = lambda p: os.path.join(ROOT, p)
    check(open(root('bin/ls'), 'rb').read() == changed['bin/ls'], 'the new ls is in place')
    check(open(root('etc/rc.conf')).read() == mine and
          open(root('etc/rc.conf.pkgnew'), 'rb').read() == changed['etc/rc.conf'] and
          'Kept /etc/rc.conf, which has been changed' in out,
          'a config file changed here is kept, the new one beside it', out)
    check(open(root('etc/hosts')).read() == hosts and not os.path.exists(
        root('etc/hosts.pkgnew')), 'one the patch did not change is left as it is')
    check(open(root('unix'), 'rb').read() == changed['unix'] and
          open(root('unix.old'), 'rb').read() == open(src['unix'], 'rb').read() and
          "Type `reboot' to start the new kernel, /unix." in out,
          'the new kernel is in place, the one before it /unix.old', out)
    code, out = pkg('check', '-a')
    check(code == (1 if want else 0) and sorted(out.splitlines(True)) == want,
          'pkg check passes after the patch', out)

    # a release that gives every package its version
    v3 = os.path.join(WORK, 'v3')
    made3 = tool('packages', '--all', proto2, '3', v3, v2).split()
    check(len(made3) == len(made) and all(p.endswith('-3.pkg') for p in made3),
          'with --all every package has the new version', made3)
    check(all(pkg_base.times(p) == pkg_base.times(pkg_base.newest(
        v2, os.path.basename(p)[:-len('-3.pkg')])) for p in made3),
          'the files, which are the same, keep their times')
    os.unlink(root('etc/rc.conf.pkgnew'))
    bad = install(made3)
    check(not bad, 'pkg upgrades them all', '\n'.join(bad))
    code, out = pkg('info')
    check(code == 0 and len(re.findall(r'(?m)^\S+-3 ', out)) == len(made3),
          'pkg info shows the new version of each', out)
    check(open(root('etc/rc.conf')).read() == mine and
          open(root('etc/hosts')).read() == hosts and
          not os.path.exists(root('etc/rc.conf.pkgnew')) and
          not os.path.exists(root('etc/hosts.pkgnew')),
          'the config files changed here are left as they are')
    v4 = os.path.join(WORK, 'v4')
    made4 = tool('packages', '--all', proto2, '3', v4, v3).split()
    check([contents(p) for p in made4] == [contents(p) for p in made3],
          'the same version made again is the same files')

    # the sources
    s1 = os.path.join(WORK, 's1')
    made = tool('packages', '--src', SRCPROTO, '2', s1).split()
    check(len(made) == len(pkg_base.SRC_PACKAGES), 'a package for each of the sources\'',
          made)
    os.makedirs(SRCROOT)
    bad = install(made, SRCROOT)
    check(not bad, 'pkg installs them all', '\n'.join(bad))
    diffs = compare(SRCPROTO, SRCROOT, 'usr/src/')
    check(not diffs, 'the root has the sources under /usr/src', '\n'.join(diffs))
    code, out = pkg('check', '-a', root=SRCROOT)
    check(code == 0 and out == '', 'pkg check passes', out)
    lines = []
    for line in open(SRCPROTO):
        w = line.split()
        if len(w) >= 4 and w[1] == '/bin/cat.c':
            f = os.path.join(patch, 'cat.c')
            with open(f, 'w') as fh:
                fh.write('/* a new cat */\n')
            w[3] = f
            line = ' '.join(w) + '\n'
        lines.append(line)
    src2 = os.path.join(WORK, 'src2.proto')
    with open(src2, 'w') as f:
        f.writelines(lines)
    s2 = os.path.join(WORK, 's2')
    before = int(time.time())
    made2 = [os.path.basename(p) for p in tool('packages', '--src', src2, '2p1', s2, s1).split()]
    new = [p for p in made2 if p.endswith('-2p1.pkg')]
    check(new == ['src-runtime-2p1.pkg'], 'a patch makes again only the package it is in',
          made2)
    was = pkg_base.times(os.path.join(s1, 'src-runtime-2.pkg'))
    now = pkg_base.times(os.path.join(s2, 'src-runtime-2p1.pkg'))
    check(now['usr/src/bin/cat.c'][1] >= before and
          all(now[k][1] == was[k][1] for k in now if k != 'usr/src/bin/cat.c'),
          'the file it changed has the time now, the others theirs',
          (now['usr/src/bin/cat.c'], before))
    code, out = pkg('add', os.path.join(s2, new[0]), root=SRCROOT)
    check(code == 0 and open(os.path.join(SRCROOT, 'usr/src/bin/cat.c')).read() ==
          '/* a new cat */\n' and os.path.getmtime(os.path.join(
              SRCROOT, 'usr/src/bin/cat.c')) >= before, 'pkg upgrades the sources', out)

    print('base.py: %d passed, %d failed' % (passed, failed))
    if not failed:
        remove(WORK)
    else:
        print('base.py: left %s' % WORK)
    sys.exit(1 if failed else 0)


if __name__ == '__main__':
    main()

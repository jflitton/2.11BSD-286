#!/usr/bin/env python3
"""pkg from end to end on the host.  Builds packages and signed
repositories with tools/, serves them over HTTP, and runs pkg against a
scratch root (pkg -r).

  host.py PKG

The server answers under a few prefixes, for the ways a server or network
can behave: /plain/ (as it is), /chunked/ (chunked replies), /redirect/ (a
302 to /plain/), /https/ (a redirect to HTTPS), /tampered/ (the list
changed after signing), /unsigned/ (no index.sig), /future/ (no
index.sig, and a list in a format pkg doesn't read yet), /damaged/
(packages changed after the list was made).  /second/ is another
repository, with its own key.
"""
import contextlib, gzip, http.server, importlib.util, io, os, re, shutil, subprocess, sys
import tarfile, tempfile
import threading

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.join(HERE, '..', '..', 'tools')
PKG = os.path.abspath(sys.argv[1])
WORK = tempfile.mkdtemp(prefix='pkg-test.')
ROOT = os.path.join(WORK, 'root')
REPO = os.path.join(WORK, 'repo')
REPO2 = os.path.join(WORK, 'repo2')
KEY = os.path.join(WORK, 'key')
KEY2 = os.path.join(WORK, 'key2')
CONF = os.path.join(ROOT, 'etc', 'pkg.conf')
DB = os.path.join(ROOT, 'var', 'db', 'pkg')
META = b'format 1\nname evil\nversion 1\ncomment x\nabi 2.11BSD:1:i286\n'
passed = failed = 0
date = 1764900000       # each list's date: one later than the last, unless told


def check(ok, what, detail=''):
    global passed, failed
    if ok:
        passed += 1
        print('ok   %s' % what)
    else:
        failed += 1
        print('FAIL %s\n%s' % (what, ''.join('     | %s\n' % l for l in str(detail)
                                                  .splitlines())))


def pkg(*args, root=True, cwd=None, split=False, input=''):
    """pkg's exit status and output; split gives stdout and stderr apart"""
    p = subprocess.run([PKG] + (['-r', ROOT] if root else []) + list(args), cwd=cwd,
                       capture_output=True, text=True, input=input)
    return (p.returncode, p.stdout, p.stderr) if split else (p.returncode,
                                                             p.stdout + p.stderr)


def tool(*args):
    return subprocess.run([sys.executable, '-I'] + list(args), check=True,
                          capture_output=True, text=True).stdout


def make_tree(top, meta, files, desc=None):
    """files: path -> bytes (a file, mode 644), (bytes, mode), ('link', target), or
    ('hard', path): another name of the file at path, made before it"""
    os.makedirs(top)
    with open(os.path.join(top, '+PKG'), 'w') as f:
        f.write(''.join('%s %s\n' % kv for kv in meta))
    if desc is not None:
        with open(os.path.join(top, '+DESC'), 'w') as f:
            f.write(desc)
    for path, what in files.items():
        full = os.path.join(top, path)
        os.makedirs(os.path.dirname(full), exist_ok=True)
        if isinstance(what, tuple) and what[0] == 'link':
            os.symlink(what[1], full)
            continue
        if isinstance(what, tuple) and what[0] == 'hard':
            os.link(os.path.join(top, what[1]), full)
            continue
        data, mode = what if isinstance(what, tuple) else (what, 0o644)
        with open(full, 'wb') as f:
            f.write(data)
        os.chmod(full, mode)


def build(name, version, files, comment='A test package', extra=(), repo=REPO, desc=None):
    top = os.path.join(WORK, 'src', os.path.basename(repo), '%s-%s' % (name, version))
    make_tree(top, [('name', name), ('version', version), ('comment', comment)] +
              list(extra), files, desc)
    os.makedirs(os.path.join(repo, 'All'), exist_ok=True)
    return tool(os.path.join(TOOLS, 'pkg-build.py'), top, os.path.join(repo, 'All')).strip()


def package_members(path):
    """A package's +PKG, as text, and its other members, by name"""
    with gzip.open(path) as z, tarfile.open(fileobj=z, mode='r|') as tar:
        meta, members = '', {}
        for m in tar:
            if m.name == '+PKG':
                meta = tar.extractfile(m).read().decode('ascii')
            else:
                members[m.name] = m
    return meta, members


def record(name):
    path = os.path.join(DB, 'installed', name)
    return open(path).read() if os.path.exists(path) else ''


def raw_package(path, members):
    """A package made by hand, for the bad ones: members are (name, bytes or None)."""
    buf = io.BytesIO()
    with tarfile.open(fileobj=buf, mode='w', format=tarfile.USTAR_FORMAT) as tar:
        for name, data in members:
            info = tarfile.TarInfo(name)
            if data is None:
                info.type = tarfile.DIRTYPE
                tar.addfile(info)
            else:
                info.size = len(data)
                tar.addfile(info, io.BytesIO(data))
    with open(path, 'wb') as f:
        f.write(gzip.compress(buf.getvalue()))


def index(repo=REPO, key=KEY, when=None):
    global date
    date += 1
    tool(os.path.join(TOOLS, 'pkg-repo.py'), 'index', '-d', str(when or date), repo, key)


def conf(*lines):
    with open(CONF, 'w') as f:
        f.write(''.join(l + '\n' for l in lines))


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'

    def log_message(self, *args):
        pass

    def send(self, code, body=b'', headers=()):
        self.send_response(code)
        for k, v in headers:
            self.send_header(k, v)
        if ('Transfer-Encoding', 'chunked') not in headers:
            self.send_header('Content-Length', str(len(body)))
        self.send_header('Connection', 'close')
        self.end_headers()
        if ('Transfer-Encoding', 'chunked') in headers:
            for i in range(0, len(body), 1000):
                part = body[i:i + 1000]
                self.wfile.write(b'%x\r\n%s\r\n' % (len(part), part))
            self.wfile.write(b'0\r\nX-Trailer: yes\r\n\r\n')
        else:
            self.wfile.write(body)

    def do_GET(self):
        m = re.match(r'/(\w+)/(.*)$', self.path)
        if not m:
            return self.send(404)
        mode, rel = m.groups()
        if mode == 'redirect':
            return self.send(302, headers=[('Location', '/plain/' + rel)])
        if mode == 'https':
            return self.send(301, headers=[('Location', 'https://example.com/' + rel)])
        full = os.path.join(REPO2 if mode == 'second' else REPO, rel)
        if '..' in rel or not os.path.isfile(full):
            return self.send(404, b'not here')
        if mode in ('unsigned', 'future') and rel == 'index.sig':
            return self.send(404)
        body = open(full, 'rb').read()
        if mode == 'future' and rel == 'index':
            body = re.sub(rb'^pkg-index \d+', b'pkg-index 3', body)
        if mode == 'tampered' and rel == 'index':
            body = body.replace(b'A test package', b'A test pAckage')
        if mode == 'damaged' and rel.endswith('.pkg'):
            body = body[:-20] + bytes([body[-20] ^ 1]) + body[-19:]
        headers = [('Transfer-Encoding', 'chunked')] if mode == 'chunked' else []
        self.send(200, body, headers)


def files_under(top):
    out = []
    for dirpath, dirs, files in os.walk(top):
        out += [os.path.relpath(os.path.join(dirpath, f), top) for f in files + dirs]
    return sorted(out)


def temporaries():
    return [f for f in files_under(ROOT) if '.pkg-' in f or f.endswith(('.part', '.new'))]


def main():
    os.makedirs(os.path.join(ROOT, 'etc'))
    server = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    port = server.server_address[1]
    base = 'http://localhost:%d' % port
    url = base + '/plain/'
    spec = importlib.util.spec_from_file_location('pkg_build',
                                                  os.path.join(TOOLS, 'pkg-build.py'))
    pkg_build = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(pkg_build)

    pub = tool(os.path.join(TOOLS, 'pkg-repo.py'), 'keygen', KEY).strip()
    hello10 = build('hello', '1.0', {
        'usr/local/bin/hello': (b'#!/bin/sh\necho hello\n', 0o755),
        'usr/local/bin/hi': ('link', 'hello'),
        'usr/local/share/hello/README': b'Says hello.\n',
    }, comment='Prints a greeting', extra=[('www', 'http://example.com/hello'),
                                          ('maintainer', 'nobody@example.com')],
        desc='Hello says hello.\n\nThat is all.\n')
    build('odd', '1.0', {
        'usr/local/lib/odd/a name': (b'\0\1odd', 0o755),
        'usr/local/lib/odd/%a name': b'\0\5percent',
    })
    build('clash', '1.0', {'usr/local/bin/hello': b'mine\n'})
    bad = os.path.join(WORK, 'bad')
    os.makedirs(bad)
    raw_package(os.path.join(bad, 'nopkg.pkg'), [('usr/x', b'x')])
    raw_package(os.path.join(bad, 'dotdot.pkg'), [('+PKG', META), ('../etc/x', b'x')])
    raw_package(os.path.join(bad, 'future.pkg'), [('+PKG', META.replace(b'format 1',
                                                                        b'format 3'))])
    raw_package(os.path.join(bad, 'noshell.pkg'), [('+PKG', META + b'shell /usr/x\n'),
                                                   ('usr/y', b'1')])
    raw_package(os.path.join(bad, 'relshell.pkg'), [('+PKG', META + b'shell usr/y\n'),
                                                    ('usr/y', b'1')])
    raw_package(os.path.join(bad, 'own.pkg'), [('+PKG', META),
                                               ('var/db/pkg/installed/x', b'x')])
    raw_package(os.path.join(bad, 'twice.pkg'), [('+PKG', META), ('usr/y', b'1'),
                                                 ('usr/y', b'2')])
    raw_package(os.path.join(bad, 'pkgkey.pkg'), [('+PKG', META + b'server main\n')])
    raw_package(os.path.join(bad, 'pdp11.pkg'), [('+PKG', META.replace(b'i286', b'pdp11'))])
    raw_package(os.path.join(bad, 'noabi.pkg'), [('+PKG', META.replace(
        b'abi 2.11BSD:1:i286\n', b''))])
    with open(os.path.join(bad, 'text.pkg'), 'w') as f:
        f.write('not a package\n')

    # the package lists
    conf('# test', 'key %s' % pub)
    code, out = pkg('update')
    check(code == 1 and "no repository to get packages from" in out, 'update without a repository', out)
    index()
    conf('server %s' % url, 'key %s' % pub)
    code, out = pkg('update')
    check(code == 0 and out == 'Updating main repository catalogue...\n'
          'main repository update completed. 3 packages processed.\n'
          'All repositories are up to date.\n', 'update', out)
    code, out = pkg('update')
    check(code == 0 and 'main repository is up to date.\n' in out and 'completed' not in out,
          'update when nothing has changed', out)
    code, out = pkg('update', '-f')
    check(code == 0 and 'update completed' in out, 'update -f', out)
    conf('server %s' % (base + '/tampered/'), 'key %s' % pub)
    code, out = pkg('update')
    check(code == 1 and "is not signed by a trusted key" in out and
          'using the old package list from main' in out, 'tampered list refused', out)
    code, out = pkg('search', 'hello')
    check(code == 0 and 'hello-1.0' in out, '...leaving the one pkg had', out)
    conf('server %s' % (base + '/unsigned/'), 'key %s' % pub)
    code, out = pkg('update')
    check(code == 1 and "is not signed" in out, 'unsigned list refused', out)
    conf('server %s' % (base + '/unsigned/'), 'key %s' % pub, 'unsigned')
    code, out = pkg('update')
    check(code == 0 and "the package list from main is not signed" in out, 'unsigned list taken', out)
    code, out = pkg('install', '-yU', 'odd')
    check(code == 0 and "is not signed: installing odd unchecked" in out,
          '...and what is installed from it is marked', out)
    pkg('delete', '-y', 'odd')
    check(open(os.path.join(REPO, 'index')).read().startswith('pkg-index 2\n'),
          'the tools make lists of format 2', open(os.path.join(REPO, 'index')).read())
    conf('server %s' % (base + '/future/'), 'key %s' % pub, 'unsigned')
    code, out = pkg('update')
    check(code == 1 and 'is for a newer pkg; upgrade pkg' in out,
          'a list of a newer format refused', out)
    conf('server %s' % (base + '/unsigned/'), 'key %s' % pub, 'unsigned')
    conf('server %s' % url, 'key %s' % pub)
    pkg('update')

    # an old list
    index(when=date - 5)
    code, out = pkg('update')
    check(code == 1 and 'older than the one pkg has' in out, 'an older list refused', out)
    code, out = pkg('update', '-f')
    check(code == 0 and 'update completed' in out, '...unless with -f', out)
    index()
    code, out = pkg('update')
    check(code == 0 and 'update completed' in out, 'a newer one taken', out)

    # a long list: pkg reads it a line at a time, so it may be any size
    fills = [pkg_build.write([('name', 'fill%03d' % i), ('version', '1'),
                              ('comment', 'A package to make the list long')], [],
                             [pkg_build.Member('usr', 'd', 0o755)], os.path.join(REPO, 'All'))
             for i in range(400)]
    index()
    size = os.path.getsize(os.path.join(REPO, 'index'))
    code, out = pkg('update')
    check(code == 0 and '403 packages processed' in out and size > 40000,
          'a list of more than 32000 bytes', '%d bytes\n%s' % (size, out))
    conf('server %s' % (base + '/chunked/'), 'key %s' % pub)
    code, out = pkg('update')
    check(code == 0 and '403 packages processed' in out, '...sent in chunks', out)
    code, out = pkg('install', '-y', 'fill399')
    check(code == 0 and record('fill399'), '...and its packages install', out)
    pkg('delete', '-y', 'fill399')
    for f in fills:
        os.remove(f)
    conf('server %s' % url, 'key %s' % pub)
    index()
    code, out = pkg('update')
    check(code == 0 and '3 packages processed' in out, '...and a short one after it', out)

    # finding packages
    code, out = pkg('search', 'hel')
    check(code == 0 and re.search(r'^hello-1\.0 +Prints a greeting$', out, re.M) and
          'odd' not in out, 'search', out)
    code, out = pkg('search', '-c', 'GREET')
    check(code == 0 and 'hello-1.0' in out and 'odd' not in out, 'search -c', out)
    code, out = pkg('search', 'greeting')
    check(code == 0 and 'hello-1.0' in out and 'odd' not in out, 'search finds comments', out)
    code, out = pkg('search')
    check(code == 0 and len(out.splitlines()) == 3, 'search without a word lists them', out)
    code, out = pkg('search', '^ell')
    check(code == 1 and "No packages matching '^ell'" in out, 'search without a match', out)
    code, out = pkg('search', '.')
    check(code == 0 and len(out.splitlines()) == 3, 'search . finds them all', out)
    code, out = pkg('search', 'h.*o$')
    check(code == 0 and out.startswith('hello-1.0'), 'search with * and $', out)
    code, out = pkg('info')
    check(code == 0 and out == '', 'info with nothing installed', out)
    code, out = pkg('info', '-F', hello10)
    check(code == 0 and 'Name           : hello\n' in out and
          'WWW            : http://example.com/hello\n' in out and
          'Architecture   : 2.11BSD:1:i286\n' in out and
          'Description    :\nHello says hello.\n\nThat is all.\n' in out and
          'Installed on' not in out, 'info -F', out)

    # installing
    hello = os.path.join(ROOT, 'usr/local/bin/hello')
    code, out = pkg('install', '-n', 'hello')
    check(code == 0 and 'New packages to be INSTALLED:\n\thello: 1.0\n' in out and
          'Number of packages to be installed: 1\n' in out and
          '\nThe process will require 33 B more space.\n' in out and
          'to be downloaded.\n' in out and 'Proceed' not in out and
          not os.path.exists(hello), 'install -n', out)
    code, out = pkg('install', 'hello')
    check(code == 1 and out.endswith('Proceed with this action? [y/N]: \n') and
          not os.path.exists(hello), 'install asks, and no answer is no', out)
    code, out = pkg('install', 'hello', input='y\n')
    check(code == 0 and '[1/1] Installing hello-1.0...\n' in out and os.path.exists(hello),
          'install, answered yes', out)
    check(open(hello).read() == '#!/bin/sh\necho hello\n' and
          os.stat(hello).st_mode & 0o777 == 0o755, 'installed file and mode')
    check(os.readlink(os.path.join(ROOT, 'usr/local/bin/hi')) == 'hello', 'installed link')
    code, out = pkg('install', '-y', 'hello')
    check(code == 0 and 'main repository is up to date.\n' in out and
          'The most recent versions of packages are already installed\n' in out,
          'install updates first, and again does nothing', out)
    code, out = pkg('install', '-yf', 'hello')
    check(code == 0 and 'Installed packages to be REINSTALLED:\n\thello-1.0\n' in out and
          '[1/1] Reinstalling hello-1.0...\n' in out, 'install -f reinstalls', out)
    code, out = pkg('info')
    check(code == 0 and re.match(r'hello-1\.0 +Prints a greeting\n$', out), 'info', out)
    code, out = pkg('info', 'hello')
    check(code == 0 and out.startswith('hello-1.0\nName           : hello\n') and
          re.search(r'^Installed on   : \d{4}-\d\d-\d\d \d\d:\d\d UTC$', out, re.M) and
          'Repository     : main\n' in out and 'Flat size      : 33 B\n' in out and
          'Maintainer     : nobody@example.com\n' in out, 'info of a package', out)
    code, out = pkg('info', '-l', 'hello')
    check(code == 0 and out == 'hello-1.0:\n\t/usr/local/bin/hello\n\t/usr/local/bin/hi\n'
          '\t/usr/local/share/hello/README\n', 'info -l', out)
    code, out = pkg('info', '-e', 'hello')
    check(code == 0 and out == '', 'info -e', out)
    code, out = pkg('info', '-e', 'nope')
    check(code == 1 and out == '', 'info -e of one not installed', out)
    code, out = pkg('info', 'nope')
    check(code == 1 and "nope: not installed" in out, 'info of one not installed', out)
    code, out = pkg('which', '/usr/local/bin/hello')
    check(code == 0 and out == '/usr/local/bin/hello was installed by package hello-1.0\n',
          'which', out)
    code, out = pkg('which', '/usr//local/bin/hello/')
    check(code == 0 and out.startswith('/usr/local/bin/hello was installed'),
          'which, with // and a trailing /', out)
    code, out = pkg('which', '/usr/local/share/hello')
    check(code == 0 and 'by package hello-1.0' in out, 'which of a directory it made', out)
    code, out = pkg('which', '/etc/pkg.conf')
    check(code == 1 and out == '/etc/pkg.conf was not found in the database\n',
          'which of a file no package installed', out)
    code, out = pkg('which', '/etc')
    check(code == 1 and 'not found' in out, "which of a directory it didn't make", out)
    code, out = pkg('version')
    check(code == 0 and re.match(r'hello-1\.0 +=\n$', out), 'version', out)
    code, out = pkg('version', '-v')
    check(code == 0 and 'up-to-date with remote' in out, 'version -v', out)

    # checking
    code, out = pkg('check', '-s')
    check(code == 0 and out == '', 'check -s', out)
    readme = os.path.join(ROOT, 'usr/local/share/hello/README')
    with open(readme, 'w') as f:
        f.write('Says hullo.\n')
    code, out = pkg('check', '-s', 'hello')
    check(code == 1 and out == 'hello-1.0: checksum mismatch for '
          '/usr/local/share/hello/README\n', 'check finds a change', out)
    with open(readme, 'w') as f:
        f.write('Says hello.\n')
    os.chmod(hello, 0o700)
    code, out = pkg('check')
    check(code == 1 and 'permissions changed for /usr/local/bin/hello' in out,
          'check finds a mode changed', out)
    os.chmod(hello, 0o755)
    os.rename(hello, hello + '.x')
    code, out = pkg('check', '-a')
    check(code == 1 and 'hello-1.0: missing file /usr/local/bin/hello' in out,
          'check finds a file gone', out)
    os.rename(hello + '.x', hello)

    # files in the way
    before = files_under(ROOT)
    code, out = pkg('install', '-yU', 'clash')
    check(code == 1 and 'already exists, from package hello' in out,
          "won't overwrite another package's file", out)
    check(files_under(ROOT) == before and not os.path.exists(os.path.join(
        DB, 'installed/clash')), '...and changes nothing',
        set(files_under(ROOT)) ^ set(before))
    odd = os.path.join(ROOT, 'usr/local/lib/odd')
    os.makedirs(odd)
    with open(os.path.join(odd, 'a name'), 'w') as f:
        f.write('mine')
    before = files_under(ROOT)
    code, out = pkg('install', '-yU', 'odd')
    check(code == 1 and 'is not from a package' in out,
          "won't overwrite a file no package installed", out)
    check(files_under(ROOT) == before, '...and changes nothing',
          set(files_under(ROOT)) ^ set(before))
    shutil.rmtree(odd)
    code, out = pkg('install', '-yU', 'odd')
    check(code == 0 and os.path.exists(os.path.join(odd, '%a name')),
          'names with spaces and %', out)

    # upgrading
    build('hello', '1.1', {
        'usr/local/bin/hello': (b'#!/bin/sh\necho hello again\n', 0o755),
        'usr/local/bin/hi': ('link', 'hello'),
        'usr/local/share/hello/NEWS': b'Now says it again.\n',
    }, comment='Prints a greeting')
    index()
    pkg('update')
    code, out = pkg('version', '-v')
    check(re.search(r'^hello-1\.0 +<   needs updating \(remote has 1\.1\)$', out, re.M) and
          re.search(r'^odd-1\.0 +=', out, re.M), 'version shows an upgrade', out)
    code, out = pkg('upgrade', '-n')
    check(code == 0 and 'Installed packages to be UPGRADED:\n\thello: 1.0 -> 1.1\n' in out
          and 'Number of packages to be upgraded: 1\n' in out and 'odd' not in out,
          'upgrade -n', out)
    code, out = pkg('upgrade', '-y')
    check(code == 0 and '[1/1] Upgrading hello from 1.0 to 1.1...\n' in out, 'upgrade', out)
    check('again' in open(hello).read() and not os.path.exists(readme) and
          os.path.exists(os.path.join(ROOT, 'usr/local/share/hello/NEWS')),
          'upgrade replaces, removes and adds files')
    code, out = pkg('upgrade', '-y')
    check(code == 0 and out.endswith('Your packages are up to date.\n'),
          'upgrade with nothing to do', out)
    code, out = pkg('check', '-s')
    check(code == 0, 'check after upgrading', out)

    # a release candidate, 1.0~rc1, is before its release, 1.0
    news = 'usr/local/share/rc/NEWS'
    build('rc', '1.0~rc1', {news: b'The candidate.\n'})
    index()
    pkg('update')
    code, out = pkg('install', '-y', 'rc')
    check(code == 0 and 'candidate' in open(os.path.join(ROOT, news)).read(),
          'a package whose version has a ~ is fetched and installed', out)
    build('rc', '1.0', {news: b'The release.\n'})
    index()
    pkg('update')
    code, out = pkg('upgrade', '-y')
    check(code == 0 and '[1/1] Upgrading rc from 1.0~rc1 to 1.0...\n' in out and
          'release' in open(os.path.join(ROOT, news)).read(),
          'upgrade takes 1.0 over 1.0~rc1', out)
    pkg('delete', '-y', 'rc')
    for f in os.listdir(os.path.join(REPO, 'All')):
        if f.startswith('rc-'):
            os.remove(os.path.join(REPO, 'All', f))
    index()
    pkg('update')

    # deleting
    code, out = pkg('delete', '-n', 'hello')
    check(code == 0 and 'Installed packages to be REMOVED:\n\thello: 1.1\n' in out and
          'Number of packages to be removed: 1\n' in out and
          '\nThe operation will free ' in out and os.path.exists(hello), 'delete -n', out)
    code, out = pkg('delete', 'hello')
    check(code == 1 and 'Proceed with deinstalling packages? [y/N]: ' in out and
          os.path.exists(hello), 'delete asks', out)
    code, out = pkg('delete', '-y', 'hello')
    check(code == 0 and '[1/1] Deinstalling hello-1.1...\n' in out, 'delete', out)
    check(not os.path.exists(hello) and not os.path.exists(os.path.join(
        ROOT, 'usr/local/share')), 'delete takes files and the directories it made',
        files_under(ROOT))
    code, out = pkg('delete', '-y', 'hello')
    check(code == 1 and "hello: not installed" in out, 'delete what is not installed', out)
    code, out = pkg('remove', '-y', 'odd')
    check(code == 0 and 'Deinstalling odd-1.0' in out, 'remove is delete', out)

    # from a file, and bad files
    code, out = pkg('add', hello10)
    check(code == 0 and out == 'Installing hello-1.0...\n', 'add', out)
    code, out = pkg('info', 'hello')
    check('Installed from : %s\n' % hello10 in out, '...recording where it came from', out)
    check(open(os.path.join(DB, 'installed/hello')).read().startswith(
        'format 1\nname hello\nversion 1.0\ncomment Prints a greeting\n'
        'abi 2.11BSD:1:i286\nflatsize 33\n'), 'the record')
    code, out = pkg('add', hello10)
    check(code == 0 and 'the most recent version of hello-1.0 is already installed' in out,
          'add again', out)
    code, out = pkg('add', '-f', hello10)
    check(code == 0 and out == 'Reinstalling hello-1.0...\n', 'add -f', out)
    pkg('delete', '-y', 'hello')
    for name, expect in (('nopkg', "does not start with +PKG"),
                         ('dotdot', 'not allowed'),
                         ('future', 'newer pkg'),
                         ('own', "pkg's own directory"),
                         ('twice', 'in the package twice'),
                         ('pkgkey', 'installed, from and server lines are not allowed'),
                         ('noshell', "shell /usr/x is not a file in the package"),
                         ('relshell', "must start with /"),
                         ('pdp11', "built for 2.11BSD:1:pdp11, not 2.11BSD:1:i286"),
                         ('noabi', 'no abi line'),
                         ('text', 'gzip file')):
        before = files_under(ROOT)
        code, out = pkg('add', os.path.join(bad, name + '.pkg'))
        check(code == 1 and expect in out and files_under(ROOT) == before,
              'bad package refused: %s' % name, out)
    code, out = pkg('add', 'nothere.pkg', cwd=WORK)
    check(code == 1 and "can't open nothere.pkg" in out, 'add of a file not there', out)

    # what pkg-build refuses
    local = os.path.join(WORK, 'local')
    for what, files, extra, expect in (
            ('a shell not in it', {'usr/local/bin/other': b'x'},
             [('shell', '/usr/local/bin/ksh2')], 'of a file in the package'),
            ('pkg\'s own key', {'usr/x': b'x'}, [('flatsize', '1')], 'pkg-build or pkg'),
            ('a long name', {'usr/' + 'x' * 64: b'x'}, [], 'longer than 63')):
        try:
            build('ksh2', '0', files, repo=local, extra=extra)
            out = 'built'
        except subprocess.CalledProcessError as e:
            out = e.stderr
        check(expect in out, 'pkg-build refuses %s' % what, out)
        shutil.rmtree(os.path.join(WORK, 'src', 'local', 'ksh2-0'))

    # shells
    shells = os.path.join(ROOT, 'etc', 'shells')
    stock = '# List of known shells\n/bin/sh\n/bin/csh'    # no newline at the end
    with open(shells, 'w') as f:
        f.write(stock)
    os.chmod(shells, 0o640)
    passwd = os.path.join(ROOT, 'etc', 'passwd')

    def users(shell):
        with open(passwd, 'w') as f:
            f.write('root::0:0::/:/bin/sh\nuser::100:100:User:/home/user:%s\n' % shell)

    users('/bin/sh')
    ksh21 = build('ksh2', '1', {'usr/local/bin/ksh2': (b'x', 0o755)}, repo=local,
                  extra=[('shell', '/usr/local/bin/ksh2')])
    code, out = pkg('add', ksh21)
    check(code == 0 and 'Added /usr/local/bin/ksh2 to /etc/shells' in out,
          'add puts its shell in /etc/shells', out)
    check(open(shells).read() == stock + '\n/usr/local/bin/ksh2\n' and
          os.stat(shells).st_mode & 0o777 == 0o640, "...keeping the file's lines and mode",
          open(shells).read())
    code, out = pkg('info', 'ksh2')
    check('Shells         : /usr/local/bin/ksh2\n' in out, 'info shows the shell', out)
    with open(shells, 'w') as f:
        f.write(stock + '\n')
    code, out = pkg('check', 'ksh2')
    check(code == 1 and 'ksh2-1: not in /etc/shells: /usr/local/bin/ksh2' in out,
          'check finds the shell gone from /etc/shells', out)
    with open(shells, 'a') as f:
        f.write('/usr/local/bin/ksh2\n')
    users('/usr/local/bin/ksh2')
    before = files_under(ROOT)
    code, out = pkg('delete', '-y', 'ksh2')
    check(code == 1 and '/usr/local/bin/ksh2 is the login shell of user' in out and
          files_under(ROOT) == before, "delete refused while it's someone's login shell", out)
    ksh22 = build('ksh2', '2', {'usr/local/bin/ksh3': (b'x', 0o755)}, repo=local,
                  extra=[('shell', '/usr/local/bin/ksh3')])
    code, out = pkg('add', ksh22)
    check(code == 1 and 'login shell of user' in out and files_under(ROOT) == before,
          '...and so is an upgrade that drops it', out)
    users('/bin/sh')
    code, out = pkg('add', ksh22)
    check(code == 0 and 'Took /usr/local/bin/ksh2 out of /etc/shells' in out and
          'Added /usr/local/bin/ksh3' in out, 'an upgrade changes its shells', out)
    code, out = pkg('delete', '-y', 'ksh2')
    check(code == 0 and 'Took /usr/local/bin/ksh3 out of /etc/shells' in out and
          open(shells).read() == stock + '\n', 'delete takes its shell out', out)
    os.remove(shells)
    code, out = pkg('add', ksh21)
    check(code == 0 and "can't add /usr/local/bin/ksh2 to /etc/shells" in out,
          'no /etc/shells: installs, and says so', out)
    pkg('delete', '-y', 'ksh2')
    os.remove(passwd)

    # a message to whoever installs a package: last, once, and not for an upgrade
    said = [('message', 'To start it, set chat=YES.'), ('message', 'It is off now.')]
    chat = {'usr/local/chat': b'chat\n'}
    build('chat', '1', chat, extra=said)
    build('zchat', '1', {'usr/local/zchat': b'z\n'}, extra=[('message', 'Hello.')])
    index()
    tail = '\nMessage from chat-1:\nTo start it, set chat=YES.\nIt is off now.\n'
    code, out = pkg('install', '-y', 'chat', 'zchat')
    check(code == 0 and out.endswith('Installing zchat-1...\n' + tail +
                                     '\nMessage from zchat-1:\nHello.\n'),
          'the messages come after all that is installed', out)
    code, out = pkg('info', 'chat')
    check(out.endswith('\nMessage        :\nTo start it, set chat=YES.\nIt is off now.\n'),
          '...and info shows one again', out)
    build('chat', '2', chat, extra=said)
    index()
    code, out = pkg('upgrade', '-y')
    check(code == 0 and 'Upgrading chat from 1 to 2' in out and 'Message' not in out,
          'an upgrade shows none', out)
    pkg('delete', '-y', 'chat', 'zchat')
    code, out = pkg('add', os.path.join(REPO, 'All', 'chat-1.pkg'))
    check(code == 0 and out == 'Installing chat-1...\n' + tail, 'add shows it too', out)
    pkg('delete', '-y', 'chat')
    os.unlink(os.path.join(REPO, 'All', 'chat-1.pkg'))
    os.unlink(os.path.join(REPO, 'All', 'chat-2.pkg'))
    os.unlink(os.path.join(REPO, 'All', 'zchat-1.pkg'))
    index()

    # the network misbehaving
    conf('server %s' % (base + '/damaged/'), 'key %s' % pub)
    code, out = pkg('install', '-y', 'hello')
    check(code == 1 and "does not match the package list" in out and not temporaries(),
          'damaged download refused', out)
    conf('server %s' % (base + '/redirect/'), 'key %s' % pub)
    code, out = pkg('install', '-y', 'hello')
    check(code == 0 and 'update completed' in out and 'Installing hello-1.1' in out,
          'update and install through a redirect', out)
    pkg('delete', '-y', 'hello')
    conf('server %s' % (base + '/https/'), 'key %s' % pub)
    code, out = pkg('update')
    check(code == 1 and "HTTPS, which pkg can't use" in out, 'redirect to HTTPS refused', out)
    conf('server %s' % (base + '/chunked/'), 'key %s' % pub)
    code, out = pkg('install', '-y', 'hello')
    check(code == 0 and 'update completed' in out and 'Installing hello-1.1' in out,
          'update and install with chunked replies', out)
    conf('server http://0x7F.0x00.0x00.0x01:%d/plain/' % port, 'key %s' % pub)
    code, out = pkg('update')
    check(code == 0, 'an address in hex', out)
    conf('server http://localhost:1/', 'key %s' % pub)
    code, out = pkg('update')
    check(code == 1 and "can't connect" in out, 'server not there', out)
    conf('server http://no-such-host.invalid/', 'key %s' % pub)
    code, out = pkg('update')
    check(code == 1 and ('no host' in out or "can't look up" in out), 'no such host', out)
    conf('server https://example.com/', 'key %s' % pub)
    code, out = pkg('update')
    check(code == 1 and "can't use HTTPS" in out, 'https:// refused', out)

    # a repository in a directory of this system's
    here = os.path.join(WORK, 'here')
    shutil.copytree(REPO, here)
    conf('server file://%s' % here, 'key %s' % pub)
    code, out = pkg('update')
    check(code == 0 and 'main repository update completed' in out, 'update from file:///', out)
    code, out = pkg('update')
    check(code == 0 and 'main repository is up to date.\n' in out, '...when nothing has changed',
          out)
    code, out = pkg('install', '-fy', 'hello')
    check(code == 0 and 'Reinstalling hello-1.1' in out and 'to be downloaded' not in out and
          '\nfrom file://%s/All/hello-1.1.pkg\n' % here in record('hello'),
          '...installs a package, with nothing to download', out + record('hello'))
    check(os.path.exists(os.path.join(here, 'All', 'hello-1.1.pkg')) and not temporaries() and
          not os.listdir(os.path.join(DB, 'download')),
          '...from where it is, and leaves it there', os.listdir(os.path.join(DB, 'download')))
    pkg('delete', '-y', 'hello')
    with open(os.path.join(here, 'All', 'hello-1.1.pkg'), 'r+b') as f:
        f.seek(100)
        f.write(b'\0\0\0\0')
    code, out = pkg('install', '-Uy', 'hello')
    check(code == 1 and 'does not match the package list' in out and
          'The file is damaged' in out and not record('hello'), '...but not a damaged one', out)
    os.unlink(os.path.join(here, 'All', 'hello-1.1.pkg'))
    code, out = pkg('install', '-Uy', 'hello')
    check(code == 1 and "can't read %s/All/hello-1.1.pkg" % here in out and
          not record('hello'), '...nor one that is not there', out)
    with open(os.path.join(here, 'index'), 'a') as f:
        f.write('# changed\n')
    code, out = pkg('update')
    check(code == 1 and 'is not signed by a trusted key' in out, '...nor a changed list', out)
    os.unlink(os.path.join(here, 'index.sig'))
    code, out = pkg('update')
    check(code == 1 and 'is not signed by a trusted key' in out, '...nor one with no signature',
          out)
    shutil.rmtree(here)
    code, out = pkg('update')
    check(code == 1 and "can't read %s/index" % here in out and
          'using the old package list from main' in out, 'no such directory', out)
    conf('server file://localhost/', 'key %s' % pub)
    code, out = pkg('update')
    check(code == 1 and 'not an http:// or file:/// address' in out,
          'a file: address with a host refused', out)
    conf('server %s' % url, 'key %s' % pub)
    code, out = pkg('install', '-y', 'hello')
    check(code == 0 and record('hello'), 'the server again after a file:/// repository', out)
    conf('server %s' % url, 'key %s' % pub)
    pkg('update')

    # the lock
    lock = os.path.join(DB, 'lock')
    with open(lock, 'w') as f:
        f.write('%d\n' % os.getpid())
    code, out = pkg('delete', '-y', 'hello')
    check(code == 1 and 'another pkg is running' in out, 'lock held', out)
    with open(lock, 'w') as f:
        f.write('999999\n')
    code, out = pkg('delete', '-y', 'hello')
    check(code == 0 and not os.path.exists(lock), 'stale lock', out)

    # several repositories
    pub2 = tool(os.path.join(TOOLS, 'pkg-repo.py'), 'keygen', KEY2).strip()
    build('hello', '2.0', {'usr/local/bin/hello': (b'#!/bin/sh\necho hello from extra\n',
                                                   0o755)}, repo=REPO2)
    build('only', '1.0', {'usr/local/bin/only': b'only\n'}, repo=REPO2)
    index(REPO2, KEY2)
    second = base + '/second/'
    conf('server %s' % url, 'key %s' % pub, 'repo extra %s %s' % (second, pub2))
    code, out = pkg('update')
    check(code == 0 and 'main repository is up to date.\n' in out and
          'Updating extra repository catalogue...\n'
          'extra repository update completed. 2 packages processed.\n' in out,
          'update gets every repository', out)
    code, out = pkg('search', 'hello')
    check(out == '%-20s Prints a greeting\n%-20s A test package\n' % ('hello-1.1',
                                                                     'hello-2.0'),
          "search shows each repository's", out)
    code, out = pkg('install', '-y', 'hello')
    check(code == 0 and '\thello: 1.1 [main]\n' in out and 'Installing hello-1.1' in out,
          'the first repository with a package has it, not the highest version', out)
    code, out = pkg('upgrade', '-y')
    check(code == 0 and 'up to date' in out, "upgrade doesn't take another repository's",
          out)
    code, out = pkg('install', '-y', 'only')
    check(code == 0 and '\tonly: 1.0 [extra]\n' in out, 'install from the one with it', out)
    code, out = pkg('install', '-y', '-r', 'extra', 'hello')
    check(code == 0 and '\thello: 1.1 -> 2.0 [extra]\n' in out and
          'from extra' in open(hello).read(), 'install -r', out)
    code, out = pkg('info', 'hello')
    check('Repository     : extra\n' in out, 'info names the repository', out)
    build('hello', '3.0', {'usr/local/bin/hello': (b'#!/bin/sh\necho hello 3\n', 0o755)})
    index()
    code, out = pkg('upgrade', '-y')
    check(code == 0 and 'up to date' in out,
          'upgrade stays with the repository a package came from', out)
    code, out = pkg('install', '-yUrmain', 'hello')
    check(code == 0 and 'Upgrading hello from 2.0 to 3.0' in out, '...until told', out)
    code, out = pkg('install', '-yU', '-r', 'extra', 'hello')
    check(code == 0 and 'Installed packages to be DOWNGRADED:\n\thello: 3.0 -> 2.0' in out
          and 'Downgrading hello from 3.0 to 2.0' in out, 'downgrade', out)
    pkg('delete', '-y', 'hello')
    pkg('add', hello10)
    code, out = pkg('upgrade', '-yU')
    check(code == 0 and 'Upgrading hello from 1.0 to 3.0' in out,
          'one installed from a file follows the first repository that has it', out)
    pkg('delete', '-y', 'hello')
    code, out = pkg('install', '-yU', '-r', 'nowhere', 'hello')
    check(code == 1 and "nowhere: no such repository" in out, 'install -r nowhere',
          out)
    code, out = pkg('install', '-yU', '-r', 'extra', 'odd')
    check(code == 1 and "No packages available to install matching 'odd'" in out,
          "install -r of one that isn't there", out)
    code, out = pkg('search', '-r', 'extra', '.')
    check(code == 0 and 'only-1.0' in out and 'odd' not in out, 'search -r', out)

    # whose keys sign what
    conf('server %s' % second, 'key %s' % pub, 'repo extra %s %s' % (second, pub2))
    code, out = pkg('update')
    check(code == 1 and "is not signed by a trusted key.\n" in out and
          'using the old package list from main' in out,
          "main doesn't trust another repository's key", out)
    code, out = pkg('search', 'hello')
    check('hello-3.0' in out, '...and keeps its old list', out)
    conf('server %s' % url, 'key %s' % pub, 'repo extra %s %s' % (url, pub2))
    code, out = pkg('update')
    check(code == 1 and "is not signed by a trusted key for extra" in out,
          "a repo doesn't trust main's key", out)
    conf('server %s' % url, 'repo extra %s %s' % (second, pub2))
    code, out = pkg('update', '-f')
    check(code == 1 and "is not signed by a trusted key.\n" in out,
          "a repo's key doesn't sign main's list", out)
    conf('server %s' % url, 'key %s' % pub, 'repo loose %s unsigned' % (base + '/unsigned/'))
    code, out = pkg('update')
    check(code == 0 and "the package list from loose is not signed" in out and
          "main is not" not in out, 'a repo taken unsigned', out)
    conf('server %s' % url, 'key %s' % pub, 'repo loose %s' % (base + '/unsigned/'))
    code, out = pkg('update')
    check(code == 1 and 'trusted key for loose' in out, "...and refused once it isn't", out)

    # repositories coming and going
    conf('server %s' % url, 'key %s' % pub, 'repo extra %s %s' % (second, pub2))
    pkg('update')
    pkg('install', '-yU', '-r', 'extra', 'hello')
    lists = os.path.join(DB, 'lists')
    check(sorted(os.listdir(lists)) == ['extra', 'main'], 'a list per repository',
          os.listdir(lists))
    conf('server %s' % url, 'key %s' % pub, 'repo extra http://localhost:1/ %s' % pub2)
    code, out = pkg('update')
    check(code == 1 and "can't connect" in out and
          'using the old package list from extra' in out, 'a repository down', out)
    code, out = pkg('search', '-r', 'extra', 'hello')
    check(code == 0 and 'hello-2.0' in out, '...keeps its list', out)
    conf('server %s' % url, 'key %s' % pub)
    code, out = pkg('update')
    check(code == 0 and 'extra' not in out and os.listdir(lists) == ['main'],
          'a repository taken out of pkg.conf is dropped', out)
    code, out = pkg('upgrade', '-yU')
    check('hello came from extra, and pkg has no package list from there' in out and
          'up to date' not in out, "...and what came from it isn't upgraded from elsewhere",
          out)
    code, out = pkg('upgrade', '-yU', 'hello')
    check(code == 1 and 'came from extra' in out, '...even when named', out)
    code, out = pkg('version')
    check(re.search(r'^hello-2\.0 +\?$', out, re.M), 'version marks it ?', out)
    pkg('delete', '-y', 'hello', 'only')

    # pkg.conf mistakes
    conf('server %s' % url, 'key %s' % pub, 'repo main %s %s' % (second, pub2),
         'repo extra %s %s' % (second, pub2), 'repo extra %s %s' % (url, pub),
         'repo bad %s 1234' % second, 'frob')
    code, out = pkg('update')
    check('repo main: bad name' in out and
          'two repo lines for extra' in out and "bad key `1234' for repo bad" in out
          and "`frob' not understood" in out and 'extra repository update completed' in out,
          'pkg.conf lines that are no good', out)
    conf('server %s' % url, 'key %s' % pub)
    pkg('update')

    # the command line
    for args, expect in ((['instal', 'hello'], "instal: no such command"),
                         (['-x', 'info'], "-x: no such option"),
                         (['-r'], '-r needs a directory'),
                         (['-r', '/no/such/dir', 'info'], "not a directory"),
                         (['search', 'a', 'b'], 'usage: pkg search [-c] [-r repo] [word]\n'),
                         (['which', 'a', 'b'], 'usage: pkg which /path\n'),
                         (['info', '-x'], 'pkg info has no -x option'),
                         (['install', '-r'], "-r needs a repository's name"),
                         (['info', '-F'], 'usage: pkg info'),
                         (['info', '-e'], 'usage: pkg info'),
                         (['update', 'x'], 'usage: pkg update [-f]\n'),
                         (['help', 'nope'], "nope: no such command"),
                         (['which', 'usr/local/bin/hello'], 'must start with /'),
                         (['which', '/usr/local/bin/../bin/hello'], 'no . or ..')):
        code, out = pkg(*args, root=args[0] != '-r')
        check(code == 2 and expect in out and len(out.splitlines()) <= 2,
              'mistake: pkg %s' % ' '.join(args), out)
    code, out, err = pkg(split=True)
    check(code == 2 and out == '' and err.startswith('usage: pkg'), 'pkg alone', err)
    for args in (['help'], ['-h'], ['--help']):
        code, out, err = pkg(*args, split=True)
        check(code == 0 and out.startswith('usage: pkg') and '  which     which' in out and
              err == '', 'pkg %s' % ' '.join(args), out + err)
    code, out = pkg('help', 'install')
    check(code == 0 and out.startswith('usage: pkg install [-fnUxy] [-r repo] package ...\n\n'
                                       'Install packages from the repositories.\n') and
          "-U       don't update" in out, 'pkg help install', out)
    code, out = pkg('-v')
    check(code == 0 and re.match(r'\d+\.\d+\n$', out), 'pkg -v', out)
    code, out = pkg('delete', '-y', '--', '-x')
    check(code == 1 and "-x: not installed" in out, '-- ends the options', out)

    # format 2: hard links, owners, config files and kernels, and records of any size
    check(package_members(hello10)[0].startswith('format 1\n'),
          'a package with none of them is format 1', package_members(hello10)[0])
    a = os.path.join(ROOT, 'usr', 'local', 'bin', 'a')
    b = os.path.join(ROOT, 'usr', 'local', 'bin', 'b')
    c = os.path.join(ROOT, 'usr', 'local', 'bin', 'c')
    links1 = build('links', '1', {'usr/local/bin/a': (b'one\n', 0o755),
                                  'usr/local/bin/b': ('hard', 'usr/local/bin/a')}, repo=local)
    meta, members = package_members(links1)
    check(meta.startswith('format 2\n') and members['usr/local/bin/b'].islnk() and
          members['usr/local/bin/b'].linkname == 'usr/local/bin/a',
          'a file with two names is one file and a link, in format 2', meta)
    code, out = pkg('add', links1)
    check(code == 0 and os.path.samefile(a, b) and
          'h\tusr/local/bin/b\tusr/local/bin/a\n' in record('links'),
          'add makes the link', out + record('links'))
    code, out = pkg('check', 'links')
    check(code == 0 and out == '', 'check passes the link', out)
    os.unlink(b)
    shutil.copy(a, b)
    code, out = pkg('check', 'links')
    check(code == 1 and 'links-1: no longer linked to its other name: /usr/local/bin/b' in out,
          'check finds the link broken', out)
    links2 = build('links', '2', {'usr/local/bin/a': (b'two\n', 0o755),
                                  'usr/local/bin/c': ('hard', 'usr/local/bin/a')}, repo=local)
    code, out = pkg('add', links2)
    check(code == 0 and not os.path.exists(b) and os.path.samefile(a, c) and
          open(c).read() == 'two\n' and pkg('check', 'links')[0] == 0,
          'upgrade moves the link and drops the old one', out)
    code, out = pkg('delete', '-y', 'links')
    check(code == 0 and not os.path.exists(a) and not os.path.exists(c), 'delete takes both',
          out)

    # In a directory the install makes, files and links go straight to their places,
    # also after another directory has been made in it.
    nd = os.path.join(ROOT, 'usr', 'local', 'nd')
    made = {'usr/local/nd/a': (b'one\n', 0o755),
            'usr/local/nd/b': ('hard', 'usr/local/nd/a'),
            'usr/local/nd/sub/s': b'sub\n',
            'usr/local/nd/y': ('link', 'a'),
            'usr/local/nd/z': ('hard', 'usr/local/nd/a')}
    newdir1 = build('newdir', '1', made, repo=local)
    code, out = pkg('add', newdir1)
    check(code == 0 and os.path.samefile(os.path.join(nd, 'a'), os.path.join(nd, 'b')) and
          os.path.samefile(os.path.join(nd, 'a'), os.path.join(nd, 'z')) and
          os.readlink(os.path.join(nd, 'y')) == 'a' and
          open(os.path.join(nd, 'sub', 's')).read() == 'sub\n' and
          pkg('check', 'newdir')[0] == 0 and not temporaries(),
          'files and links in a directory the install makes', out + str(temporaries()))
    code, out = pkg('delete', '-y', 'newdir')
    check(code == 0 and not os.path.exists(nd), '...and delete takes them and it', out)
    # A package that fails after them leaves nothing.
    build('inway', '1', {'usr/local/zz/f': b'mine\n'}, repo=local)
    code, out = pkg('add', os.path.join(local, 'All', 'inway-1.pkg'))
    before = files_under(ROOT)
    newbad1 = build('newbad', '1', dict(made, **{'usr/local/zz/f': b'theirs\n'}), repo=local)
    code, bad = pkg('add', newbad1)
    check(code == 1 and 'already exists, from package inway' in bad and
          files_under(ROOT) == before and not record('newbad'),
          'one that fails after them leaves nothing',
          bad + str(set(files_under(ROOT)) ^ set(before)))
    code, out = pkg('delete', '-y', 'inway')
    check(code == 0, '...and the package in its way goes', out)

    src = os.path.join(WORK, 'owned')
    with open(src, 'wb') as f:
        f.write(b'game\n')
    owned = pkg_build.write([('name', 'owned'), ('version', '1'), ('comment', 'x')], [],
                            [pkg_build.Member('usr', 'd', 0o755),
                             pkg_build.Member('usr/games', 'd', 0o755),
                             pkg_build.Member('usr/games/g', 'f', 0o2755, 3, 7, src=src,
                                              uname='bin', gname='games')], local)
    meta, members = package_members(owned)
    g = members['usr/games/g']
    check(meta.startswith('format 1\n') and (g.uid, g.gid, g.mode) == (3, 7, 0o2755),
          'a member keeps its owner, group and mode', (meta, g.uid, g.gid, oct(g.mode)))
    code, out = pkg('add', owned)
    check(code == 0 and 'f\tusr/games/g\t2755\t3\t7\t5\t' in record('owned') and
          pkg('check', 'owned')[0] == 0, '...and the record has them', out + record('owned'))
    pkg('delete', '-y', 'owned')

    many = {'usr/local/share/many/%04d-%s' % (i, 'x' * 40): b'%d\n' % i for i in range(700)}
    big1 = build('many', '1', many, repo=local)
    code, out = pkg('add', big1)
    size = os.path.getsize(os.path.join(DB, 'installed', 'many'))
    check(code == 0 and size > 40000 and pkg('check', 'many')[0] == 0 and
          pkg('info', '-l', 'many')[1].count('\n') == 701,
          'a record of more than 32000 bytes', '%d bytes\n%s' % (size, out))
    del many['usr/local/share/many/0000-' + 'x' * 40]
    big2 = build('many', '2', many, repo=local)
    code, out = pkg('add', big2)
    check(code == 0 and 'Upgrading many from 1 to 2' in out and pkg('check', 'many')[0] == 0
          and len(os.listdir(os.path.join(ROOT, 'usr', 'local', 'share', 'many'))) == 699,
          '...is read back for an upgrade', out)
    pkg('delete', '-y', 'many')

    cfgfile = os.path.join(ROOT, 'etc', 'cfg.conf')
    pkgnew = cfgfile + '.pkgnew'

    def cfg(version, text):
        return build('cfg', version, {'etc/cfg.conf': text.encode()}, repo=local,
                     extra=[('config', '/etc/cfg.conf')])

    def write(text):
        with open(cfgfile, 'w') as f:
            f.write(text)

    def text():
        return open(cfgfile).read() if os.path.exists(cfgfile) else None

    c1, c2, c3, c4, c5 = (cfg('1', 'one\n'), cfg('2', 'two\n'), cfg('3', 'two\n'),
                          cfg('4', 'four\n'), cfg('5', 'five\n'))
    check(package_members(c1)[0].startswith('format 2\n'), 'a config file makes format 2',
          package_members(c1)[0])
    code, out = pkg('add', c1)
    check(code == 0 and text() == 'one\n', 'a config file is installed', out)
    code, out = pkg('add', c2)
    check(code == 0 and text() == 'two\n' and not os.path.exists(pkgnew),
          'one not changed here is upgraded', out)
    write('mine\n')
    code, out = pkg('check', 'cfg')
    check(code == 0 and out == '', 'check leaves a changed config file be', out)
    code, out = pkg('add', c3)
    check(code == 0 and text() == 'mine\n' and not os.path.exists(pkgnew) and
          'changed' not in out, 'one changed here stays, if the package\'s is the same', out)
    code, out = pkg('add', c4)
    check(code == 0 and text() == 'mine\n' and open(pkgnew).read() == 'four\n' and
          'Kept /etc/cfg.conf, which has been changed; the new one is '
          '/etc/cfg.conf.pkgnew\n' in out, '...and if not, the new one is FILE.pkgnew', out)
    os.unlink(pkgnew)
    write('five\n')
    code, out = pkg('add', c5)
    check(code == 0 and text() == 'five\n' and not os.path.exists(pkgnew),
          'one changed here to the new one stays', out)
    write('mine again\n')
    code, out = pkg('delete', '-y', 'cfg')
    check(code == 0 and text() == 'mine again\n' and
          'Kept /etc/cfg.conf, which has been changed\n' in out,
          'delete leaves a changed config file', out)
    code, out = pkg('add', c1)
    check(code == 0 and text() == 'mine again\n' and open(pkgnew).read() == 'one\n',
          'one there before the package goes beside it', out)
    os.unlink(pkgnew)
    code, out = pkg('delete', '-y', 'cfg')
    write('one\n')
    code, out = pkg('add', c1)
    check(code == 0 and not os.path.exists(pkgnew) and pkg('delete', '-y', 'cfg')[0] == 0
          and text() is None, '...unless it\'s the same, and then it\'s the package\'s', out)
    try:
        build('cfglink', '1', {'etc/x': b'x', 'etc/y': ('hard', 'etc/x')}, repo=local,
              extra=[('config', '/etc/x')])
        out = 'built'
    except subprocess.CalledProcessError as e:
        out = e.stderr
    check("a config file can't have another name" in out,
          'pkg-build refuses a config file with two names', out)

    unix = os.path.join(ROOT, 'unix')
    k1 = build('kern', '1', {'unix': (b'kernel one\n', 0o744)}, repo=local,
               extra=[('kernel', '/unix')])
    k2 = build('kern', '2', {'unix': (b'kernel two\n', 0o744)}, repo=local,
               extra=[('kernel', '/unix')])
    code, out = pkg('add', k1)
    check(code == 0 and open(unix).read() == 'kernel one\n' and
          not os.path.exists(unix + '.old') and 'kernel' not in out,
          'a first kernel is just installed', out)
    code, out = pkg('add', k2)
    check(code == 0 and open(unix).read() == 'kernel two\n' and
          open(unix + '.old').read() == 'kernel one\n' and
          "Type `reboot' to start the new kernel, /unix.  The old one is /unix.old.\n"
          in out and pkg('check', 'kern')[0] == 0,
          'a new kernel keeps the one before as /unix.old', out)
    pkg('delete', '-y', 'kern')
    os.unlink(unix + '.old')

    # install -x: the names are patterns
    code, out = pkg('install', '-n', '-x', '^hel', '^OD')
    check(code == 0 and '\thello: ' in out and '\todd: ' in out and 'clash' not in out,
          'install -x takes every package a pattern matches', out)
    code, out = pkg('install', '-n', '-x', '^hel', 'nothing.*here')
    check(code == 1 and "matching 'nothing.*here'" in out and 'hello' not in out,
          '...and refuses a pattern that matches none', out)

    # pkg upgrades itself first. With -r, the pkg that is running is not the
    # one it upgraded, so the running pkg carries on with the rest itself.
    new_pkg = {'usr/local/pkg': (b'#!/bin/sh\necho the new pkg ran\n', 0o755)}
    build('pkg', '1.0', new_pkg, comment='Installs packages')
    index()
    pkg('install', '-y', 'pkg')
    pkg('add', hello10)
    code, out = pkg('delete', '-y', 'pkg')
    check(code == 1 and 'pkg delete -f pkg' in out, "delete won't take pkg", out)
    build('pkg', '1.1', new_pkg, comment='Installs packages')
    index()
    code, out = pkg('upgrade', '-y')
    check(code == 0 and 'New version of pkg detected; it needs to be installed first.\n' in out
          and 'Upgrading pkg from 1.0 to 1.1' in out and 'hello' not in out.split(
              'Upgrading pkg')[0] and
          out.index('Upgrading pkg') < out.index('Upgrading hello from 1.0 to 3.0'),
          'upgrade does pkg first', out)
    build('pkg', '1.2', new_pkg, comment='Installs packages')
    build('hello', '3.1', {'usr/local/bin/hello': (b'#!/bin/sh\necho hello 3\n', 0o755)})
    index()
    code, out = pkg('upgrade', '-y', 'hello', 'pkg')
    check(code == 0 and out.index('Upgrading pkg from 1.1 to 1.2') <
          out.index('Upgrading hello from 3.0 to 3.1'), '...even when it is named last', out)
    code, out = pkg('delete', '-yf', 'pkg', 'hello')
    check(code == 0 and 'Deinstalling pkg-1.2' in out, 'delete -f takes pkg', out)

    # The system's packages, base- and src-, go together, and files move between them
    def system(name, version, files, more=()):
        return build(name, version, files, extra=[('origin', 'system/' + name)] + list(more))
    system('base-a', '1', {'bin/a': (b'a 1\n', 0o755), 'bin/moves': (b'moves\n', 0o755),
                           'etc/a.conf': b'a\n'}, [('config', '/etc/a.conf')])
    system('base-b', '1', {'bin/b': (b'b 1\n', 0o755)})
    system('base-c', '1', {'bin/c': (b'c 1\n', 0o755)})
    system('src-a', '1', {'usr/src/a.c': b'a 1\n'})
    system('src-b', '1', {'usr/src/b.c': b'b 1\n'})
    index()
    code, out = pkg('install', '-y', 'base-a', 'src-a')
    check(code == 0 and all(record(n) for n in ('base-a', 'base-b', 'base-c', 'src-a')) and
          not record('src-b') and "The packages of the system are upgraded together" in out,
          'installing one of the system\'s packages installs the rest, but no sources', out)
    check(record('pkg') and out.index('Installing pkg-') < out.index('Installing base-'),
          '...and pkg, first', out)
    code, out = pkg('search')
    check(code == 0 and 'hello-' in out and 'base-' not in out and 'src-' not in out,
          'search without a word leaves out the system\'s packages', out)
    conf_a = os.path.join(ROOT, 'etc/a.conf')
    with open(conf_a, 'w') as f:
        f.write('mine\n')
    system('base-a', '2', {'bin/a': (b'a 2\n', 0o755)})
    system('base-b', '2', {'bin/b': (b'b 2\n', 0o755), 'bin/moves': (b'moves\n', 0o755),
                           'etc/a.conf': b'a\n'}, [('config', '/etc/a.conf')])
    system('base-d', '1', {'bin/d': (b'd 1\n', 0o755)})
    system('src-a', '2', {'usr/src/a.c': b'a 2\n'})
    os.unlink(os.path.join(REPO, 'All', 'base-c-1.pkg'))
    index()
    code, out = pkg('upgrade', '-y', 'base-b')
    check(code == 0 and 'Upgrading base-a from 1 to 2' in out and 'Installing base-d-1' in out
          and 'Upgrading src-a from 1 to 2' in out and not record('src-b') and
          out.index('Installing base-d-1') < out.index('Deinstalling base-c-1') and
          not os.path.exists(os.path.join(ROOT, 'bin/c')),
          'upgrading one upgrades the rest, adds the new and removes the dropped, last', out)
    check("base-b took over 2 of base-a's files" in out and 'bin/moves' in record('base-b')
          and 'bin/moves' not in record('base-a') and 'etc/a.conf' in record('base-b') and
          open(os.path.join(ROOT, 'bin/moves')).read() == 'moves\n' and
          open(conf_a).read() == 'mine\n' and not os.path.exists(conf_a + '.pkgnew') and
          pkg('check', 'base-a', 'base-b')[0] == 0,
          'files move between them, a config file kept as it was changed', out)

    # Publishing: a package that pkg-base.py no longer makes has to be dropped from the
    # list before a new base- package goes in
    spec = importlib.util.spec_from_file_location('pkg_publish',
                                                  os.path.join(TOOLS, 'pkg-publish.py'))
    pkg_publish = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(pkg_publish)
    pkg_publish.SITE = os.path.join(WORK, 'site')

    def publish(*args):
        said = io.StringIO()
        sys.argv = ['pkg-publish.py', '-n'] + list(args)
        try:
            with contextlib.redirect_stdout(said):
                pkg_publish.main()
        except SystemExit as e:
            return str(e.code)
        return said.getvalue()
    where = [KEY, 's3://bucket', url]
    listed = [l.split('\t')[0] for l in open(os.path.join(REPO, 'index')) if '\t' in l]
    gone = sorted(n for n in listed if n.startswith(('base-', 'src-')))
    kernel = os.path.join(WORK, 'kernel')
    build('base-kernel', '1', {'unix': b'a kernel\n'}, repo=kernel)
    kernel = os.path.join(kernel, 'All', 'base-kernel-1.pkg')
    out = publish(*where, kernel)
    check('no longer makes: %s. ' % ', '.join(gone) in out and
          out.endswith(' '.join('-d ' + n for n in gone)),
          'pkg-publish names the packages to drop from the list', out)
    out = publish('-d', 'nope', *where, kernel)
    check('-d nope: the list has no package of that name' in out,
          '...and refuses to drop one that is not in it', out)
    out = publish(*(a for n in gone for a in ('-d', n)), *where, kernel)
    now = [l.split('\t')[0] for l in open(os.path.join(WORK, 'site', 'index')) if '\t' in l]
    check('would add base-kernel 1 and drop %s from the list' % ', '.join(gone) in out and
          sorted(now) == sorted((set(listed) - set(gone)) | {'base-kernel'}),
          '-d drops them, and keeps the rest', (out, now))
    out = publish('-d', 'hello', *where)
    now = [l.split('\t')[0] for l in open(os.path.join(WORK, 'site', 'index')) if '\t' in l]
    check('would drop hello from the list' in out and 'hello' not in now and
          len(set(now)) == len(set(listed)) - 1, '-d works with no package to add', (out, now))

    code, out = pkg('delete', '-y', 'base-a')
    check(code == 1 and "base-a is part of the system; type `pkg delete -f base-a' to remove it"
          in out and record('base-a'), "delete won't take one of the system's packages", out)
    pkg('add', hello10)
    taker = system('base-x', '1', {'usr/local/bin/hello': b'mine\n'})
    code, out = pkg('add', os.path.join(REPO, 'All', taker))
    check(code == 1 and 'already exists, from package hello' in out and not record('base-x'),
          "nor take a file over from a package that isn't the system's", out)
    os.unlink(os.path.join(REPO, 'All', taker))
    code, out = pkg('delete', '-yf', 'base-a', 'base-b', 'base-d', 'src-a', 'hello')
    check(code == 0 and 'Deinstalling base-a-2' in out, 'delete -f takes them', out)

    check(not temporaries(), 'no temporaries left', temporaries())
    server.shutdown()
    print('host.py: %d passed, %d failed' % (passed, failed))
    if not failed:
        shutil.rmtree(WORK)
    else:
        print('host.py: left %s' % WORK)
    sys.exit(1 if failed else 0)


if __name__ == '__main__':
    main()

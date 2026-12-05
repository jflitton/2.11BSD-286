#!/usr/bin/env python3
"""pkg from end to end on the host.  Builds packages and signed
repositories with tools/, serves them over HTTP, and runs pkg against a
scratch root (pkg -r).

  host.py PKG

The server answers under a few prefixes, for the ways a server or network
can behave: /plain/ (as it is), /chunked/ (chunked replies), /redirect/ (a
302 to /plain/), /https/ (a redirect to HTTPS), /tampered/ (the list changed
after signing), /unsigned/ (no index.sig), /damaged/ (packages changed after
the list was made).  /second/ is another repository, with its own key.
"""
import gzip, http.server, io, os, re, shutil, subprocess, sys, tarfile, tempfile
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
    """files: path -> bytes (a file, mode 644), (bytes, mode), or ('link', target)"""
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
        if mode == 'unsigned' and rel == 'index.sig':
            return self.send(404)
        body = open(full, 'rb').read()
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
                                                                        b'format 2'))])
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
    check(code == 1 and "there's no repository" in out, 'update without a repository', out)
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
    check(code == 1 and "isn't signed by a key pkg trusts" in out and
          'kept the package list pkg had from main' in out, 'tampered list refused', out)
    code, out = pkg('search', 'hello')
    check(code == 0 and 'hello-1.0' in out, '...leaving the one pkg had', out)
    conf('server %s' % (base + '/unsigned/'), 'key %s' % pub)
    code, out = pkg('update')
    check(code == 1 and "isn't signed" in out, 'unsigned list refused', out)
    conf('server %s' % (base + '/unsigned/'), 'key %s' % pub, 'unsigned')
    code, out = pkg('update')
    check(code == 0 and "the list from main isn't signed" in out, 'unsigned list taken', out)
    code, out = pkg('install', '-yU', 'odd')
    check(code == 0 and "wasn't signed: installing odd unchecked" in out,
          '...and what is installed from it is marked', out)
    pkg('delete', '-y', 'odd')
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

    # finding packages
    code, out = pkg('search', 'hel')
    check(code == 0 and re.search(r'^hello-1\.0 +Prints a greeting$', out, re.M) and
          'odd' not in out, 'search', out)
    code, out = pkg('search', '-c', 'GREET')
    check(code == 0 and 'hello-1.0' in out and 'odd' not in out, 'search -c', out)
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
    check(code == 1 and "nope isn't installed" in out, 'info of one not installed', out)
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
    check(code == 1 and 'already there, from package hello' in out,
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
    check(code == 1 and 'no package installed it' in out,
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
    check(code == 1 and "hello isn't installed" in out, 'delete what is not installed', out)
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
    for name, expect in (('nopkg', "doesn't start with +PKG"),
                         ('dotdot', "isn't allowed"),
                         ('future', 'newer pkg'),
                         ('own', "pkg's own directory"),
                         ('twice', 'in it twice'),
                         ('pkgkey', "pkg's own"),
                         ('noshell', "shell /usr/x isn't a file in it"),
                         ('relshell', "isn't a path from /"),
                         ('pdp11', "it's for 2.11BSD:1:pdp11, not 2.11BSD:1:i286"),
                         ('noabi', 'it has no abi'),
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

    # the network misbehaving
    conf('server %s' % (base + '/damaged/'), 'key %s' % pub)
    code, out = pkg('install', '-y', 'hello')
    check(code == 1 and "doesn't match the package list" in out and not temporaries(),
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
    check(out == '%-30s Prints a greeting\n%-30s A test package\n' % ('hello-1.1',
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
    check(code == 1 and "there's no repository called nowhere" in out, 'install -r nowhere',
          out)
    code, out = pkg('install', '-yU', '-r', 'extra', 'odd')
    check(code == 1 and "No packages available to install matching 'odd'" in out,
          "install -r of one that isn't there", out)
    code, out = pkg('search', '-r', 'extra', '.')
    check(code == 0 and 'only-1.0' in out and 'odd' not in out, 'search -r', out)

    # whose keys sign what
    conf('server %s' % second, 'key %s' % pub, 'repo extra %s %s' % (second, pub2))
    code, out = pkg('update')
    check(code == 1 and "isn't signed by a key pkg trusts.\n" in out and
          'kept the package list pkg had from main' in out,
          "main doesn't trust another repository's key", out)
    code, out = pkg('search', 'hello')
    check('hello-3.0' in out, '...and keeps its old list', out)
    conf('server %s' % url, 'key %s' % pub, 'repo extra %s %s' % (url, pub2))
    code, out = pkg('update')
    check(code == 1 and "isn't signed by a key pkg trusts for extra" in out,
          "a repo doesn't trust main's key", out)
    conf('server %s' % url, 'repo extra %s %s' % (second, pub2))
    code, out = pkg('update', '-f')
    check(code == 1 and "isn't signed by a key pkg trusts.\n" in out,
          "a repo's key doesn't sign main's list", out)
    conf('server %s' % url, 'key %s' % pub, 'repo loose %s unsigned' % (base + '/unsigned/'))
    code, out = pkg('update')
    check(code == 0 and "the list from loose isn't signed" in out and
          "main isn't" not in out, 'a repo taken unsigned', out)
    conf('server %s' % url, 'key %s' % pub, 'repo loose %s' % (base + '/unsigned/'))
    code, out = pkg('update')
    check(code == 1 and 'trusts for loose' in out, "...and refused once it isn't", out)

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
          'kept the package list pkg had from extra' in out, 'a repository down', out)
    code, out = pkg('search', '-r', 'extra', 'hello')
    check(code == 0 and 'hello-2.0' in out, '...keeps its list', out)
    conf('server %s' % url, 'key %s' % pub)
    code, out = pkg('update')
    check(code == 0 and 'extra' not in out and os.listdir(lists) == ['main'],
          'a repository taken out of pkg.conf is dropped', out)
    code, out = pkg('upgrade', '-yU')
    check('hello came from extra, which pkg has no package list from' in out and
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
    check('"repo main": that name isn\'t allowed' in out and
          'two repo lines for extra' in out and '"1234" on the repo line for bad' in out
          and '"frob" isn\'t understood' in out and 'extra repository update completed' in out,
          'pkg.conf lines that are no good', out)
    conf('server %s' % url, 'key %s' % pub)
    pkg('update')

    # the command line
    for args, expect in ((['instal', 'hello'], "instal isn't a command"),
                         (['-x', 'info'], "-x isn't an option"),
                         (['-r'], '-r needs a directory'),
                         (['-r', '/no/such/dir', 'info'], "isn't a directory"),
                         (['search'], 'usage: pkg search [-c] [-r repo] pattern\n'),
                         (['which', 'a', 'b'], 'usage: pkg which /path\n'),
                         (['info', '-x'], 'pkg info has no -x option'),
                         (['install', '-r'], "-r needs a repository's name"),
                         (['info', '-F'], 'usage: pkg info'),
                         (['info', '-e'], 'usage: pkg info'),
                         (['update', 'x'], 'usage: pkg update [-f]\n'),
                         (['help', 'nope'], "nope isn't a command"),
                         (['which', 'usr/local/bin/hello'], 'starting with /'),
                         (['which', '/usr/local/bin/../bin/hello'], 'without . or ..')):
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
    check(code == 0 and out.startswith('usage: pkg install [-fnUy] [-r repo] package ...\n\n'
                                       'Install packages from the repositories.\n') and
          "-U       don't update" in out, 'pkg help install', out)
    code, out = pkg('-v')
    check(code == 0 and re.match(r'\d+\.\d+\n$', out), 'pkg -v', out)
    code, out = pkg('delete', '-y', '--', '-x')
    check(code == 1 and "-x isn't installed" in out, '-- ends the options', out)

    # pkg upgrades itself first. With -r it carries on itself, as the pkg running isn't
    # the one it upgraded.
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

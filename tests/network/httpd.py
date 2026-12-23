#!/usr/bin/env python3
"""A small HTTP server on the host for tests/network's checks of wget,
which the system reaches at 10.0.2.2, port 8286.

usage: httpd.py DIR [PORT]
       httpd.py -w FILE

It listens on every interface, as nntpd.py does, and answers HTTP/1.0,
closing each connection.  It serves:

    /hello.txt      a line of text
    /moved          a redirect to /hello.txt, as a relative URL
    /big.bin        100,000 bytes, the same each time
    /site/          index.html, with links to a.txt and sub/b.txt
    /long.html      40,000 bytes of HTML, with a link to near.txt at
                    its start and one to far.txt after 33,000 bytes
    /near.txt, /far.txt

As a proxy, it answers a request for http://secure.test/proxied.txt,
an absolute URL, as wget sends it to a proxy.  Anything else is 404.
It appends each request line to DIR/requests.  It runs until killed.
PORT is the port to listen on in place of 8286, for a suite that may run
while tests/network does (tests/soak).
With -w it writes /big.bin's bytes to FILE, for the system to compare.
"""
import http.server
import os
import sys

PORT = 8286


def big():
    """100,000 bytes, every value of a byte, in an order that repeats
    only after 64K: what a 16-bit count would get wrong."""
    return bytes((i * 7 + (i >> 8)) & 0xff for i in range(100000))


def long_html():
    head = b'<html><body><a href="near.txt">near</a>\n'
    tail = b'<a href="far.txt">far</a>\n</body></html>\n'
    pad = b'<!-- padding -->\n' * ((33000 - len(head)) // 17 + 1)
    body = head + pad + tail
    return body + b' ' * (40000 - len(body))


PAGES = {
    "/hello.txt": ("text/plain", b"hello-from-the-host\n"),
    "/big.bin": ("application/octet-stream", big()),
    "/site/index.html": ("text/html",
                         b'<html><body><a href="a.txt">a</a>\n'
                         b'<a href="sub/b.txt">b</a></body></html>\n'),
    "/site/a.txt": ("text/plain", b"site-a\n"),
    "/site/sub/b.txt": ("text/plain", b"site-b\n"),
    "/long.html": ("text/html", long_html()),
    "/near.txt": ("text/plain", b"near\n"),
    "/far.txt": ("text/plain", b"far\n"),
    "http://secure.test/proxied.txt": ("text/plain",
                                       b"fetched-by-the-proxy\n"),
}


class Handler(http.server.BaseHTTPRequestHandler):
    def log_request(self, code="-", size="-"):
        with open(os.path.join(out, "requests"), "a") as f:
            f.write(self.requestline + "\n")

    def log_message(self, format, *args):
        pass

    def do_GET(self, head=False):
        if self.path == "/moved":
            self.send_response(302)
            self.send_header("Location", "/hello.txt")
            self.send_header("Content-Length", "0")
            self.end_headers()
            return
        if self.path not in PAGES:
            self.send_error(404)
            return
        kind, body = PAGES[self.path]
        self.send_response(200)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        if not head:
            self.wfile.write(body)

    def do_HEAD(self):
        self.do_GET(head=True)


if sys.argv[1:2] == ["-w"]:
    with open(sys.argv[2], "wb") as f:
        f.write(big())
    sys.exit(0)
out = sys.argv[1]
if len(sys.argv) > 2:
    PORT = int(sys.argv[2])
http.server.ThreadingHTTPServer.allow_reuse_address = True
http.server.ThreadingHTTPServer(("0.0.0.0", PORT), Handler).serve_forever()

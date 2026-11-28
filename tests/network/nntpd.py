#!/usr/bin/env python3
"""A small NNTP (RFC 977) news server on the host for tests/network.
rn, getactive, inews and nntpxfer on the emulated system reach it at
10.0.2.2.

usage: nntpd.py DIR

It listens on port 119 on every interface, as 86Box listens on its
telnet port.  It serves one group, test.news, with two articles, and
answers the commands rn, getactive and inews use: LIST, GROUP, ARTICLE,
HEAD, BODY, STAT, XHDR, NEXT, POST and QUIT; and those nntpxfer uses:
SLAVE, NEWNEWS, which lists both articles whatever the date, and
ARTICLE with a message-id.  It appends each posted
article to DIR/posted, and each command it receives to DIR/commands,
one per line.  It runs until killed.
"""
import os
import socket
import sys
import threading

GROUP = "test.news"
ARTICLES = {
    1: ("<1@news.test>", [
        "Path: news.test!news",
        "From: news@news.test (The News)",
        "Newsgroups: test.news",
        "Subject: First of the tests",
        "Message-ID: <1@news.test>",
        "Date: Fri, 27 Nov 2026 12:00:00 GMT",
        "Lines: 2",
    ], [
        "first-article-body",
        ".a line that begins with a dot",
    ]),
    2: ("<2@news.test>", [
        "Path: news.test!news",
        "From: news@news.test (The News)",
        "Newsgroups: test.news",
        "Subject: Second of the tests",
        "Message-ID: <2@news.test>",
        "Date: Fri, 27 Nov 2026 12:05:00 GMT",
        "Lines: 1",
    ], [
        "second-article-body",
    ]),
}
LOW, HIGH = min(ARTICLES), max(ARTICLES)

out = sys.argv[1]
lock = threading.Lock()


def log(name, text):
    with lock, open(os.path.join(out, name), "a") as f:
        f.write(text)


def serve(conn):
    rf = conn.makefile("rb")

    def send(*lines):
        conn.sendall(b"".join(line.encode() + b"\r\n" for line in lines))

    def text(lines):
        send(*[("." + x if x.startswith(".") else x) for x in lines] + ["."])

    current = None
    send("200 news.test NNTP server ready (posting ok)")
    for raw in rf:
        line = raw.decode("latin-1").rstrip("\r\n")
        log("commands", line + "\n")
        words = line.split()
        cmd = words[0].upper() if words else ""
        arg = words[1:]
        if cmd == "QUIT":
            send("205 closing connection")
            break
        elif cmd == "LIST":
            send("215 list of newsgroups follows")
            text(["%s %05d %05d y" % (GROUP, HIGH, LOW)])
        elif cmd == "GROUP":
            if arg and arg[0] == GROUP:
                current = LOW
                send("211 %d %d %d %s" % (len(ARTICLES), LOW, HIGH, GROUP))
            else:
                send("411 no such news group")
        elif cmd == "SLAVE":
            send("202 slave status noted")
        elif cmd == "NEWNEWS":
            send("230 list of new articles by message-id follows")
            text([ARTICLES[n][0] for n in sorted(ARTICLES)])
        elif cmd in ("ARTICLE", "HEAD", "BODY", "STAT"):
            byid = [n for n in ARTICLES if arg and ARTICLES[n][0] == arg[0]]
            if arg and arg[0].startswith("<"):
                if not byid:
                    send("430 no such article")
                    continue
                n = byid[0]
            else:
                n = int(arg[0]) if arg and arg[0].isdigit() else current
                if n not in ARTICLES:
                    send("423 bad article number")
                    continue
                current = n
            mid, head, body = ARTICLES[n]
            code = {"ARTICLE": 220, "HEAD": 221, "BODY": 222, "STAT": 223}
            send("%d %d %s" % (code[cmd], 0 if byid else n, mid))
            if cmd == "ARTICLE":
                text(head + [""] + body)
            elif cmd == "HEAD":
                text(head)
            elif cmd == "BODY":
                text(body)
        elif cmd == "XHDR" and len(arg) == 2:
            field = arg[0].lower() + ":"
            lo, _, hi = arg[1].partition("-")
            lo = int(lo)
            hi = int(hi) if hi else lo
            send("221 %s fields follow" % arg[0])
            found = []
            for n in range(lo, hi + 1):
                if n in ARTICLES:
                    for h in ARTICLES[n][1]:
                        if h.lower().startswith(field):
                            found.append("%d %s" % (n, h[len(field):].strip()))
            text(found)
        elif cmd == "NEXT":
            if current is not None and current < HIGH:
                current += 1
                send("223 %d %s" % (current, ARTICLES[current][0]))
            else:
                send("421 no next article in this group")
        elif cmd == "POST":
            send("340 send article to be posted. End with <CR-LF>.<CR-LF>")
            article = []
            for raw in rf:
                x = raw.decode("latin-1").rstrip("\r\n")
                if x == ".":
                    break
                article.append(x[1:] if x.startswith("..") else x)
            log("posted", "\n".join(article) + "\n")
            send("240 article posted ok")
        else:
            send("500 command not recognized")
    conn.close()


s = socket.socket()
s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
s.bind(("0.0.0.0", 119))
s.listen(5)
while True:
    c, _ = s.accept()
    threading.Thread(target=serve, args=(c,), daemon=True).start()

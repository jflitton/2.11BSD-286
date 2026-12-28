#!/usr/bin/env python3
"""A small IRC (RFC 1459) server on the host for tests/network's checks
of tinyirc, which the system reaches at 10.0.2.2, port 8667.

usage: ircd.py DIR

It listens on every interface, as nntpd.py does.  Each connection has
the server, and every channel, to itself, apart from bob, who is in all
of the channels.  The server answers NICK, USER, JOIN, PART, MODE,
PRIVMSG, PONG and QUIT as a network's server would:

- The nick "taken" is always in use, and a nick is cut to 9 characters.
- JOIN is refused until the server has accepted the nick, as servers do.
- After the welcome it sends PING.
- A channel's topic was set, and the channel was made, at noon on 1
  January 2026, GMT.

bob answers these words, when they are said in a channel:

    hello      says hello, with a URL longer than a screen's line
    act        does something, as a client's /me sends it
    at         says a line of one word that begins with "@"
    escape     says a line with a terminal's control sequences in it
    long       says a line of 900 characters, and then another line
    mode       clears a mode that is not set, and sets one twice
    short      the server sends lines with their last words missing
    version    asks for the client's version, by CTCP
    drop       the server closes the connection without a word

It appends each command it receives to DIR/irc, after the connection's
number.  It runs until killed.
"""
import os
import socket
import sys
import threading

PORT = 8667
NOON = 1767268800
BOB = ":bob!bob@far.test "

out = sys.argv[1]
lock = threading.Lock()


def serve(conn, number):
    nick, user, welcome = None, False, False

    def send(*lines):
        conn.sendall(b"".join(x.encode("latin-1") + b"\r\n" for x in lines))

    def numeric(n, text):
        send(":irc.test %s %s %s" % (n, nick if welcome else "*", text))

    def bob(channel, word):
        said = BOB + "PRIVMSG %s :" % channel
        if word == "hello":
            send(said + "hello %s, see http://far.test/%s for more of it"
                 % (nick, "long-" * 18))
        elif word == "act":
            send(said + "\1ACTION waves\1")
        elif word == "at":
            send(said + "@everybody")
        elif word == "escape":
            send(said + "\33[2J\2plain\17\7 text")
        elif word == "long":
            send(said + "x" * 900, said + "after the long line")
        elif word == "mode":
            send(BOB + "MODE %s -i+mm" % channel, BOB + "MODE %s +s" % channel)
        elif word == "short":
            send("", ":", ":irc.test", ":irc.test 324", ":irc.test 352 x",
                 BOB + "MODE " + channel, BOB + "KICK", BOB + "PRIVMSG",
                 BOB + "TOPIC", BOB + "NICK", said + "after the short lines")
        elif word == "version":
            send(BOB + "PRIVMSG %s :\1VERSION\1" % nick)

    for raw in conn.makefile("rb"):
        line = raw.decode("latin-1").rstrip("\r\n")
        with lock, open(os.path.join(out, "irc"), "a") as f:
            f.write("%d %s\n" % (number, line))
        head, _, last = line.partition(" :")
        words = head.split() + ([last] if " :" in line else [])
        cmd = words[0].upper() if words else ""
        arg = words[1] if len(words) > 1 else ""
        me = ":%s!user@near.test " % nick
        if cmd == "NICK":
            if arg == "taken":
                numeric(433, "taken :Nickname is already in use.")
                continue
            if welcome:
                send(me + "NICK :" + arg[:9])
            nick = arg[:9]
        elif cmd == "USER":
            user = True
        elif cmd == "QUIT":
            send("ERROR :Closing Link: %s (Quit: %s)" % (nick, arg))
            break
        elif not welcome:
            numeric(451, ":You have not registered")
        elif cmd == "JOIN":
            send(me + "JOIN " + arg)
            numeric(332, arg + " :The topic of " + arg)
            numeric(333, "%s bob %d" % (arg, NOON))
            numeric(353, "= %s :@bob %s" % (arg, nick))
            numeric(366, arg + " :End of /NAMES list.")
        elif cmd == "PART":
            send(me + "PART " + arg)
        elif cmd == "MODE":
            numeric(324, arg + " +nt")
            numeric(329, "%s %d" % (arg, NOON))
        elif cmd == "PRIVMSG" and arg.startswith("#"):
            if last == "drop":
                break
            bob(arg, last)
        if nick and user and not welcome:
            welcome = True
            numeric("001", ":Welcome to the test network " + nick)
            send("PING :are-you-there")
    conn.shutdown(socket.SHUT_RDWR)
    conn.close()


def main():
    s = socket.socket()
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(("0.0.0.0", PORT))
    s.listen(5)
    number = 0
    while True:
        conn, _ = s.accept()
        number += 1
        threading.Thread(target=serve, args=(conn, number),
                         daemon=True).start()


main()

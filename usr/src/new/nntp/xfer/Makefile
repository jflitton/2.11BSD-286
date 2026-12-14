
# 80286: build and install nntpxfer.  Upstream left it to make's own
# rule, which does not link the dbm library nntpxfer uses.  BSD43 has
# nntpxfer use fd_set and h_addr_list, which this system has.  nntpxfer
# goes with nntpxmit, in /usr/new/lib/news.
CFLAGS=	-O -DBSD43

all: nntpxfer

nntpxfer: nntpxfer.c
	${CC} ${CFLAGS} -o nntpxfer nntpxfer.c -ldbm

install: nntpxfer
	install -c -s -m 755 nntpxfer /usr/new/lib/news/nntpxfer

clean:
	-rm -f *.o nntpxfer make*.out

distrib: clean
	rm -rf SCCS

check:;

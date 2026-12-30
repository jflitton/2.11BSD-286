/*
 *	uWeb 1.1
 *
 *	A minimal http server for small machines
 *
 * 80286: the port's changes are marked 80286.  README.286 lists them.
 */

#include <stdio.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <sys/time.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/dir.h>
#include <sys/socket.h>
#include <errno.h>
#include <ctype.h>
#include <pwd.h>
#include <syslog.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netdb.h>
#include <strings.h>
#include <string.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#ifndef pdp11
#include <time.h>
#endif

/* 80286: the arguments can change each of these */
#ifndef WEBROOT
#define WEBROOT "/var/www/docs"
#endif
#ifndef WEBPORT
#define WEBPORT 80
#endif
#ifndef WEBUSER
#define WEBUSER "nobody"
#endif
#define WEBINDEX "index.html"
#define WEBPID "/var/run/uweb.pid"

static fd_set rx_set;
static fd_set tx_set;
static fd_set ex_set;

/* Client specific data for each client */
struct client {
	int fd;
	unsigned int flags;
#define CLIENT_LIVE	1
#define CLIENT_DYING	2

	/* State bytes */
	unsigned char state_1;
#define S1_LINE		1	/* Collecting an input line */
#define S1_DISCARD	2	/* Discard input */
	unsigned char state_2;
#define O1_STOP		0	/* No output to follow */
#define O1_FILE		1	/* Outputting a file */
#define O1_TEXT		2	/* Outputting text */
#define O1_TEXTFMT	3	/* Outputting a formatted text */
#define O1_LIST		4	/* 80286: Outputting a directory's names */
	unsigned char state_3;
#define HTTP_CMD	0	/* Waiting command line */
#define HTTP_PARAM	1	/* Parsing parameter lines */
#define HTTP_REPLY	2	/* Replying with header line */
#define HTTP_REPLY_TYPE	3	/* Content type */
#define HTTP_REPLY_STAT	4	/* File information */
#define HTTP_REPLY_FILE	6	/* Replying with file */
/* 80286: these four are new */
#define HTTP_REPLY_SAME	7	/* Replying that the file has not changed */
#define HTTP_LIST_HEAD	8	/* Sending the top of a directory's list */
#define HTTP_LIST	9	/* Sending its names */
#define HTTP_LIST_END	10	/* Sending the end of the page */

#define HTTP_ERROR_IN	100	/* Reading rest of input then sending error */
#define HTTP_ERROR	101	/* Sending an error */
#define HTTP_ERROR_BODY	102	/* Sending the error's page */

	unsigned char	command;/* What HTTP are we doing */
#define CMD_NONE	0
#define CMD_GET		1
#define CMD_HEAD	2
#define CMD_POST	3
	unsigned char	file_type; /* HTTP file type */

	time_t tick;	/* Last active at */
	struct in_addr addr;

	/* Input low level state */
	/* 80286: linebuf was 80 bytes, and a longer path was refused as a
	   bad protocol.  It now holds the command line until the reply is
	   sent.  The lines after the command are not kept. */
#define LINESZ		256
	char linebuf[LINESZ];	/* Used in S1_LINE to build input */
	int lbp;
	int badline;		/* 80286: an error in the command line */
	char *path;		/* 80286: the path asked for, in linebuf */
	int error;		/* 80286: which of errors[] to send */
	long size;		/* 80286: the size of the file */
	time_t mtime;		/* 80286: when it was last changed */
	char list;		/* 80286: it is a directory, to be listed */
	char same;		/* 80286: the client has this file already */
	/* 80286: a line after the command, as much as matters of it.  Once
	   a directory is being listed, the last name that was sent. */
	char aux[MAXNAMLEN + 1];

	/* Output low level state */
	int out_fd;	/* Output file descriptor */
	int out_fmt;	/* Position within formatting when formatting */
	long out_len;	/* Length left to write, -1 means 'all' */
	off_t out_pos;	/* Position we are at */
	char *out_buf;	/* FIXME: union with out_pos */
	long out_param[2];/* Output parameters for formatting mode */
	
};

#define MAX_CLIENT 	16
#define MAX_IDLE	60	
#define BUSY_IDLE	5
#define TICK_GRAN	5
#define SENDBUF		2048	/* 80286: what a connection may queue */

static char *whitespace = " \t\r\n";

/*#define ctrace(c, x)	fprintf(stderr, "++ %d:%s\n", (c->fd), (x)) */
#define ctrace(c, x)


static struct client client[MAX_CLIENT];
static int client_max_fd = -1;
static int client_run_reaper;
static int client_idle = MAX_CLIENT;
static int client_max = MAX_CLIENT;
static int accept_wait;		/* 80286: no file is free for a new client */
static int quiet;		/* 80286: don't log requests */
static int list_dirs;		/* 80286: list a directory with no index */
static int server_fd;

static char *file_type[] = {
	"application/octet-stream",
	"text/html",
	"image/jpeg",
	"image/gif",
	"text/plain",
	"image/png",
	"text/css",
	"text/javascript"
};

#define FILE_TYPE_BIN	0
#define FILE_TYPE_HTML	1
#define FILE_TYPE_JPEG	2
#define FILE_TYPE_GIF	3
#define FILE_TYPE_PLAIN	4
#define FILE_TYPE_PNG	5
#define FILE_TYPE_CSS	6
#define FILE_TYPE_JS	7

struct ext_ent {
	char *ext;
	int type;
};

static struct ext_ent ext[] = {
	{"jpeg", FILE_TYPE_JPEG},
	{"jpg", FILE_TYPE_JPEG},
	{"gif", FILE_TYPE_GIF},
	{"html", FILE_TYPE_HTML},
	{"htm", FILE_TYPE_HTML},
	{"txt", FILE_TYPE_PLAIN},
	{"c", FILE_TYPE_PLAIN},
	{"h", FILE_TYPE_PLAIN},
	{"y", FILE_TYPE_PLAIN},
	{"lex", FILE_TYPE_PLAIN},
	{"png", FILE_TYPE_PNG},
	{"css", FILE_TYPE_CSS},
	{"js", FILE_TYPE_JS},
	{NULL, 0}
};

/* 80286: the errors were files, read from ../err.  They are here so that
   an error can be sent when no more files can be opened, and by a server
   that has changed its root directory. */
#define ERR_MOVED	0
#define ERR_BAD		1
#define ERR_FORBIDDEN	2
#define ERR_NOTFOUND	3
#define ERR_TOOLONG	4
#define ERR_METHOD	5
#define ERR_BUSY	6

static struct {
	char *status;
	char *text;
} errors[] = {
	{"301 Moved Permanently", "This is a directory."},
	{"400 Bad Request",
	 "This server does not understand the requested protocol"},
	{"403 Forbidden", "The server may not read this file."},
	{"404 Not Found",
"The content requested does not exist, is not accessible with your authentication\n\
or maybe I just hate you."},
	{"414 Request-URI Too Long", "The address requested is too long."},
	{"501 Not Implemented", "The requested method is not implemented."},
	{"503 Service Unavailable", "The server is busy.  Try again."}
};

static int decide_file_type(name)
char *name;
{
	char *p;
	struct ext_ent *ep = &ext[0];

	/* 80286: look for the dot in the file's own name, not in a
	   directory's, and take the capitals of a file from DOS */
	p = strrchr(name, '/');
	if (p)
		name = p + 1;
	p = strrchr(name, '.');
	if (p) {
		p++;
		while(ep->ext) {
			if (strcasecmp(ep->ext, p) == 0)
				return ep->type;
			ep++;
		}
		return FILE_TYPE_BIN;
	}
	return FILE_TYPE_PLAIN;
}



static void client_init()
{
	int i;
	for (i = 0; i < MAX_CLIENT; i++) {
		client[i].fd = -1;
		client[i].out_fd =-1;
	}
}

static struct client *client_alloc()
{
	int i;
	if (client_idle == 0)
		return NULL;
	for (i = 0; i < MAX_CLIENT; i++) {
		if (!(client[i].flags & CLIENT_LIVE)) {
			client[i].fd = -1;
			client[i].flags |= CLIENT_LIVE;
			client_idle--;
			return &client[i];
		}
	}
	syslog(LOG_ERR, "idlebotch");
	return NULL;
}

static void client_set_maxfd()
{
	int sfd = server_fd;
	int i;
	for (i = 0; i < MAX_CLIENT; i++)
		if(client[i].fd > sfd)
			sfd = client[i].fd;
	client_max_fd = sfd + 1;
}


static void client_free(c)
struct client *c;
{	
	if(c->fd != -1)
		syslog(LOG_ERR, "fdbotch");
	else
		client_idle++;
	accept_wait = 0;
	c->fd = -1;
	c->flags &= ~CLIENT_LIVE;
	client_set_maxfd();
}

static void client_active(c)
struct client *c;
{
	c->tick = time(NULL);
}


/*
 *	Establish our listening socket
 */
static int tcp_listener(port)
unsigned int port;
{
	struct sockaddr_in self;
	int fd;
	int one = 1;

	fd = socket(PF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (fd < 0) {
		perror("socket");
		exit(1);
	}

	bzero((char *)&self, sizeof(self));
	self.sin_port = htons(port);
	self.sin_family = AF_INET;
	self.sin_addr.s_addr = INADDR_ANY;

	if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one)))
		perror("setsockopt");

	if (ioctl(fd, FIONBIO, (char *)&one) == -1) {
		perror("ioctl");
		exit(1);
	}
	if (bind(fd, (struct sockaddr *)&self, sizeof(self)) == -1) {
		fprintf(stderr, "uweb: port %u: %s\n", port, strerror(errno));
		exit(1);
	}
	if (listen(fd, 5) == -1) {
		perror("listen");
		exit(1);
	}
	FD_SET(fd, &rx_set);
	FD_SET(fd, &ex_set);
	return fd;
	
}

/*
 *	Invoked for each new client. 
 */
static struct client *client_new(fd)
int fd;
{
	struct sockaddr_in remote;
	struct client *c;
	int size = sizeof(remote);
	int one = 1;
	int buf = SENDBUF;
	int rfd = accept(fd, (struct sockaddr *)&remote, &size);
	if (rfd == -1) {
		/* 80286: with no file free the client stays in the queue,
		   and select would return at once, over and over.  Leave
		   the queue alone until a client goes or a tick passes. */
		if (errno == EMFILE || errno == ENFILE)
			accept_wait = 1;
		return NULL;
	}
	if (ioctl(rfd, FIONBIO, (char *)&one) == -1) {
		syslog(LOG_ERR, "ioctl: %m");
		close(rfd);
		return NULL;
	}
	/* 80286: with the usual 4096, clients that stop reading could fill
	   every mbuf with what is queued for them.  Then nothing on the
	   machine could use the network. */
	(void)setsockopt(rfd, SOL_SOCKET, SO_SNDBUF, (char *)&buf, sizeof(buf));
	c = client_alloc();
	if (c == NULL) {
		close(rfd);
		return NULL;
	}
	FD_SET(rfd, &rx_set);
	FD_SET(rfd, &ex_set);
	FD_SET(rfd, &tx_set);	/* Testing */
	c->fd = rfd;
	c->addr = remote.sin_addr;
	c->lbp = 0;
	c->badline = 0;
	c->list = 0;
	c->same = 0;
	c->out_fmt = 0;
	c->state_1 = S1_LINE;
	c->state_2 = O1_STOP;
	c->command = CMD_NONE;
	c->state_3 = HTTP_CMD;
	client_active(c);
	ctrace(c, "new client");
	client_set_maxfd();
	return c;
}

static void client_destroy_action(c)
struct client *c;
{
	FD_CLR(c->fd, &rx_set);
	FD_CLR(c->fd, &tx_set);
	FD_CLR(c->fd, &ex_set);
	close(c->fd);
	if (c->out_fd != -1) {
		close(c->out_fd);
		c->out_fd = -1;
	}
	ctrace(c,"destroy");
	c->fd = -1;
	c->flags &= ~CLIENT_DYING;
	client_free(c);
}

static void client_destroy(c)
struct client *c;
{
	c->flags |= CLIENT_DYING;
	client_run_reaper = 1;
}

static void client_reaper()
{
	int i;
	if (client_run_reaper == 0)
		return;
	for (i = 0; i < MAX_CLIENT; i++) {
		struct client *c = &client[i];
		if (c->flags & CLIENT_DYING)
			client_destroy_action(c);
	}
	client_run_reaper = 0;
}

/* Called when the client discovers it cannot write data it
   wishes too */
static void client_waitw(c)
struct client *c;
{
	FD_SET(c->fd, &tx_set);
	ctrace(c, "waitw");
}

/* Called when the client write data is flushed */
static void client_wdone(c)
struct client *c;
{
	FD_CLR(c->fd, &tx_set);
	ctrace(c, "wdone");
}

/* Called when the client input is to be ignored */
/* FIXME: this acts on future input but not existing received data. Fixing
   that problem is *hard* because we've got read but unconsumed data in
   the pipeline and nowhere to shove it. Making the input never read
   more bytes than can be rammed into the input buffer by some means and
   changing how its processed would do the trick. Even then you'd need
   to add extra wakeup magic to the main loop in case all the read data
   is now in the buffer and there is no file based wakeup.

   For HTTP without persistence we don't need it so simply be aware we are
   ignoring the issue very carefully */
static void client_throttle(c)
struct client *c;
{
	FD_CLR(c->fd, &rx_set);
}

/* Called to continue accepting input from this client */
static void client_unthrottle(c)
struct client *c;
{
	FD_SET(c->fd, &rx_set);
}

/* Begin the s1 state machine for sending a file to the client */
/* 80286: send as much as Content-Length said, though the file may since
   have grown */
static void client_sendfile(c, fd)
struct client *c;
int fd;
{
	c->out_fd = fd;
	c->out_pos = 0;
	c->out_len = c->size;
	c->state_2 = O1_FILE;
	client_waitw(c);
	ctrace(c, "sendfile");
}

/* Begin the s1 state machine for sending text to the client. The
   text object must have a lifespan exceeding the completion event.

   In practice we keep them static */
static void client_sendtext(c, buf)
struct client *c;
char *buf;
{
	c->out_buf = buf;
	c->out_len = strlen(buf);
	c->state_2 = O1_TEXT;
	client_waitw(c);
	ctrace(c, "sendtext");
}

/* Similar to sendtext. The l1 and l2 values can be dynamic, they are
   two copied longs. The text for dates etc is recreated and chopped if
   it turns out to be needed twice across a split write */
static void client_sendtextfmt(c, buf, l, l2)
struct client *c;
char *buf;
long l;
long l2;
{
	c->out_buf = buf;
	c->out_len = strlen(buf);
	c->out_param[0] = l;
	c->out_param[1] = l2;
	c->state_2 = O1_TEXTFMT;
	client_waitw(c);
	ctrace(c, "sendtextfmt");
}

static void client_reply_file();
static void client_reply_stat();
static void client_reply_type();
static void client_error_body();
static void client_list();
static void client_list_end();
static char *clean_path();

/* We have finished the write operation. Kick off the next one according to
   the state_3 machine */
static void client_write_done(c)
struct client *c;
{

	switch(c->state_3) {
		case HTTP_REPLY:
			client_reply_type(c);
			break;
		case HTTP_REPLY_TYPE:
			client_reply_stat(c);
			break;
		case HTTP_REPLY_STAT:
			client_reply_file(c);
			break;
		case HTTP_ERROR:
			client_error_body(c);
			break;
		case HTTP_LIST_HEAD:
			client_list(c);
			break;
		case HTTP_LIST:
			client_list_end(c);
			break;
		default:
			/* We don't support keepalive */
			client_unthrottle(c);
/*			client_shutdown(c); */
			client_destroy(c);
			break;
	}
}

static int client_write_helper(c, buf, g)
struct client *c;
char *buf;
int g;
{
	int w;

	w = write(c->fd, buf, g);
	if (w <= 0) {
		/* 80286: ENOBUFS was also taken to mean that nothing was
		   written.  TCP returns it when it has queued the data but
		   has no mbuf for a header, so the client got the same data
		   twice.  Now it loses its connection, and can see that. */
		if (w == -1 && errno == EWOULDBLOCK)
			return 0;
		client_destroy(c);
		return -1;
	}

	c->out_pos += w;
	c->out_len -= w;
	c->out_buf += w;	/* No need on file but harmless */
	return w;
}

/* 80286: write a time as HTTP has it */
static char *http_date(t, buf)
long t;
char *buf;
{
	strftime(buf, 512, "%a, %d %b %Y %H:%M:%S GMT", gmtime(&t));
	return buf;
}

/* 80286: write a name as the text of a page, before end.  Return where it
   stopped.  A character that is not ASCII, or does not print, is a "?". */
static char *html_text(to, end, name)
char *to;
char *end;
char *name;
{
	char *t;
	int ch;

	while ((ch = *name++ & 0377) != 0 && to < end - 5) {
		if (ch == '&')
			t = "&amp;";
		else if (ch == '<')
			t = "&lt;";
		else if (ch == '>')
			t = "&gt;";
		else {
			*to++ = ch < ' ' || ch > '~' ? '?' : ch;
			continue;
		}
		strcpy(to, t);
		to += strlen(t);
	}
	*to = 0;
	return to;
}

/* 80286: write a name as part of an address.  Return where it stopped. */
static char *url_text(to, name)
char *to;
char *name;
{
	int ch;

	while ((ch = *name++ & 0377) != 0)
		if (isascii(ch) && (isalnum(ch) || strchr("-._~", ch)))
			*to++ = ch;
		else {
			sprintf(to, "%%%02X", ch);
			to += 3;
		}
	*to = 0;
	return to;
}

/* 80286: write the line of a directory's list for one name.  path is the
   file.  Return the line's length, or 0 to leave out a file that is not
   there, such as a symbolic link to something outside the directory. */
#define ROWSZ	600	/* room for the longest name, all in %xx and &amp; */
static int list_row(row, path, name)
char *row;
char *path;
char *name;
{
	struct stat st;
	char *slash = "";
	char *p;
	int n;

	if (stat(path, &st) < 0)
		return 0;
	if ((st.st_mode & S_IFMT) == S_IFDIR)
		slash = "/";
	strcpy(row, "<a href=\"");
	p = url_text(row + strlen(row), name);
	sprintf(p, "%s\">", slash);
	p += strlen(p);
	p = html_text(p, p + 5 * MAXNAMLEN + 6, name);
	sprintf(p, "%s</a>", slash);
	p += strlen(p);
	n = strlen(name) + strlen(slash);
	do
		*p++ = ' ';
	while (++n < 40);
	strftime(p, 20, "%d-%b-%Y %H:%M", localtime(&st.st_mtime));
	p += strlen(p);
	if (*slash)
		sprintf(p, "%11s\n", "-");
	else
		sprintf(p, "%11ld\n", (long)st.st_size);
	return p + strlen(p) - row;
}

/* 80286: send the next lines of a directory's list.  Nothing is kept for
   each client but the last name that it was sent and, in out_fmt, how
   much it has of the line after that.  The names are sent in order, so
   the next ones are the first few that come after the last.  buf is
   filled, with part of a line if need be: the kernel keeps a write of 1K
   in one piece, but a smaller one can take many of its few mbufs. */
#define LIST_NAMES	12	/* enough to fill buf */
static void client_send_names(c, buf, size)
struct client *c;
char *buf;		/* size is a multiple of DIRBLKSIZ */
int size;
{
	char names[LIST_NAMES][MAXNAMLEN + 1];
	int end[LIST_NAMES];
	char path[LINESZ + MAXNAMLEN + 1];
	char row[ROWSZ];
	struct direct *dp;
	char *p;
	char *file;
	int n = 0;
	int used = 0;
	int i, g, w, skip;

	if (lseek(c->out_fd, 0L, L_SET) < 0)
		g = -1;
	else while ((g = read(c->out_fd, buf, size)) > 0)
		for (p = buf; p < buf + g; p += dp->d_reclen) {
			dp = (struct direct *)p;
			if (dp->d_reclen == 0)
				break;
			/* ls leaves out a name with a dot first too */
			if (dp->d_ino == 0 || dp->d_name[0] == '.' ||
			    (c->aux[0] && strcmp(dp->d_name, c->aux) <= 0))
				continue;
			for (i = n; i > 0; i--) {
				if (strcmp(dp->d_name, names[i - 1]) >= 0)
					break;
				if (i < LIST_NAMES)
					strcpy(names[i], names[i - 1]);
			}
			if (i < LIST_NAMES) {
				strcpy(names[i], dp->d_name);
				if (n < LIST_NAMES)
					n++;
			}
		}
	if (g < 0) {
		syslog(LOG_ERR, "read: %m");
		client_destroy(c);
		return;
	}
	if (n == 0) {
		c->state_2 = O1_STOP;
		client_wdone(c);
		client_write_done(c);
		return;
	}

	/* clean_path accepted this path before */
	p = clean_path(c, path);
	file = p + strlen(p);
	for (i = 0; i < n && used < size; i++) {
		strcpy(file, names[i]);
		g = list_row(row, p, names[i]);
		/* The line may be shorter than when part of it was sent */
		skip = i ? 0 : c->out_fmt;
		if (skip > g)
			skip = g;
		g -= skip;
		end[i] = used + g;
		if (g > size - used)
			g = size - used;
		bcopy(row + skip, buf + used, g);
		used += g;
	}
	n = i;

	w = 0;
	if (used > 0) {
		w = client_write_helper(c, buf, used);
		if (w == -1)
			return;
	}
	for (i = 0; i < n && end[i] <= w; i++)
		;
	if (i > 0) {
		strcpy(c->aux, names[i - 1]);
		c->out_fmt = w - end[i - 1];
	} else
		c->out_fmt += w;
}

/* Return a suitable string for the formatting. This isn't stored so can
   be static. We use the file buffer passed in because it's there */
static char *client_format(c, buf)
struct client *c;
char *buf;
{
	char name[LINESZ + sizeof(WEBINDEX)];
	long v = c->out_param[0];
	if (c->out_buf[1] == '2')
		v = c->out_param[1];

	switch(c->out_buf[2]) {
	case 's':	/* 80286: for the errors */
		if (c->out_buf[1] == '1')
			return errors[c->error].status;
		if (c->out_buf[1] == '2')
			return errors[c->error].text;
		return c->path;
	case 'd':
		sprintf(buf, "%ld", v);
		return buf;
	case 't':
		return http_date(v, buf);
	case 'n':	/* 80286: the name of a directory, for its list */
		buf[0] = '/';
		html_text(buf + 1, buf + 1024, clean_path(c, name));
		return buf;
	default:
		return "BAD FORMAT";
	}
}

	
/* Handle a write event for the client - this is an invite
   to push data */
static void client_write_event(c)
struct client *c;
{
	int l,g,w;
	/* This must be at least about 512 bytes, if you use less then the
	   2.11 BSD TCP stack reports an error of -1, ENOBUFS but actually
	   commits some of the data) */
	/* 80286: 1024, the size of a block of the file system */
	char buf[1024];
	char *tp;
	ctrace(c, "write_event");
	client_active(c);
	switch(c->state_2) {
		case O1_STOP:
			client_wdone(c);
			break;
		case O1_FILE:
			l = sizeof(buf);
			if (l > c->out_len)
				l = c->out_len;
			g = read(c->out_fd, buf, l);
			if (g < 0) {	/* 80286: this was not checked */
				syslog(LOG_ERR, "read: %m");
				client_destroy(c);
				return;
			}
			if (g) {
				w = client_write_helper(c, buf, g);
				if (w == -1)
					return;
				if (w < g)
					if (lseek(c->out_fd, c->out_pos, L_SET) < 0) {
						syslog(LOG_ERR, "lseek: %m");
						client_destroy(c);
					}
			} else {
				close(c->out_fd);
				c->out_fd = -1;
				c->state_2 = O1_STOP;
				client_wdone(c);
				client_write_done(c);
			}
			break;
		case O1_TEXTFMT:
			/* We do some gymnastics here to avoid having
			   a formatting buffer for each client. There
			   isn't a good reason for this except that it's
			   fun */
			g = c->out_len;
			tp = strchr(c->out_buf, '%');
			/* We are finishing the buffer off */
			if (tp == NULL)
				goto twrite;
			/* Write up to the '%' */
			g = tp-c->out_buf;
			if (g)
				goto twrite;
			/* We are on the format mark */
			tp = client_format(c, buf);
			/* We may have sent bits already c->out_fmt */
			g = strlen(tp) - c->out_fmt;
			/* Write the rest of the formatted block */
			w = write(c->fd, tp + c->out_fmt, g);
			if (w <= 0) {
				/* 80286: wait here too */
				if (w == -1 && errno == EWOULDBLOCK)
					break;
				client_destroy(c);
				return;
			}
			c->out_fmt += w;
			/* Incomplet - wait for a wakeup */
			/* 80286: this compared out_fmt, which counts from
			   the start of the text, with g, which does not */
			if (w != g)
				break;
			c->out_fmt = 0;
			c->out_buf += 3;	/* Skip %nx */
			c->out_len -= 3;
			/* We can try and stuff the rest in */
			break;
		case O1_TEXT:
			g = c->out_len;
twrite:
			/* We are not mid parameter - not really relevant
			   here but it's the handy place to set it back */
			c->out_fmt = 0;	
			w = client_write_helper(c, c->out_buf, g);
			if (w == -1) {
				return;
			}
			if (c->out_len == 0) {
				client_wdone(c);
				c->state_2 = O1_STOP;
				client_write_done(c);
			}
			break;
		case O1_LIST:
			client_send_names(c, buf, sizeof(buf));
			break;
		default:
			syslog(LOG_ERR, "s2botch");
			exit(1);
	}
}

static int dequote(c, l)
unsigned char *c;
char l;
{
	
	if (l >= '0' && l <= '9') {
		*c = l - '0';
		return 0;
	}
	if (l >= 'a' && l <= 'f') {
		*c = l - 'a' + 10;
		return 0;
	}
	if (l >= 'A' && l <= 'F') {
		*c = l - 'A' + 10;
		return 0;
	}
	return -1;
}

/* 80286: this was the first part of open_with_care.  Write into name the
   file that c->path asks for, and return where it starts there, or NULL if
   it may not be asked for.  This took "//etc/passwd" for the file
   /etc/passwd: only the first slash was removed.  It now removes them all,
   and refuses any "..", also one at the end.  What follows a "?" is
   ignored. */
static char *clean_path(c, name)
struct client *c;
char *name;
{
	char *ep = c->path;
	char *wp = name;
	char *p;
	unsigned char ch;
	int fd;

	/* URI should start with a / */
	if (*ep != '/')
		return NULL;	/* Invalid */
	/* De-quote */
	while(*ep && *ep != '?') {
		ch = *ep++;
		if (ch == '%') {
			/* Quoting */
			ch = 0;
			if (dequote(&ch, *ep++))
				return NULL;
			fd = ch << 4;
			if (dequote(&ch, *ep++))
				return NULL;
			ch |= fd;
			if (ch == 0)
				return NULL;
		}
		*wp++ = ch;
	}
	*wp = 0;
	/* Open it relative to our cwd */
	p = name;
	while (*p == '/')
		p++;
	/* Check for .. path escapes */
	for (ep = p; (ep = strstr(ep, "..")) != NULL; ep += 2)
		if ((ep == p || ep[-1] == '/') &&
		    (ep[2] == 0 || ep[2] == '/'))
			return NULL;
	return p;
}

/* 80286: open the file that c->path names, and set its type, size and
   date.  Otherwise return -1, with c->error set.  A directory is its
   index.html, not only the top one.  With -X, one that has none is opened
   itself, to be listed. */
static int open_with_care(c)
struct client *c;
{
	char name[LINESZ + sizeof(WEBINDEX)];
	char *wp;
	char *p;
	int fd;
	int index = 0;
	struct stat st;

	c->error = ERR_NOTFOUND;
	p = clean_path(c, name);
	if (p == NULL)
		return -1;
	wp = p + strlen(p);
	if (*p == 0 || wp[-1] == '/') {
		strcpy(wp, WEBINDEX);
		index = 1;
	}
	/* Check it is regular */
	if (stat(p, &st) < 0) {
		if (errno == EACCES)
			c->error = ERR_FORBIDDEN;
		if (errno != ENOENT || !index || !list_dirs)
			return -1;
		*wp = 0;
		if (*p == 0)
			p = ".";
		if (stat(p, &st) < 0 || (st.st_mode & S_IFMT) != S_IFDIR)
			return -1;
		c->list = 1;
	}
	if ((st.st_mode & S_IFMT) == S_IFDIR && !index) {
		/* The links in its index.html need the slash */
		c->error = ERR_MOVED;
		return -1;
	}
	if ((st.st_mode & S_IFMT) != S_IFREG && !c->list)
		return -1;
	fd = open(p, O_RDONLY);
	if (fd == -1) {
		if (errno == EACCES)
			c->error = ERR_FORBIDDEN;
		else if (errno == EMFILE || errno == ENFILE)
			c->error = ERR_BUSY;
		return -1;
	}
	if (c->list) {
		c->size = 0;	/* not known until it is sent */
		c->file_type = FILE_TYPE_HTML;
		return fd;
	}
	c->size = st.st_size;
	c->mtime = st.st_mtime;
	c->file_type = decide_file_type(p);
	return fd;
}

/* 80286: record a request.  syslogd puts it in /usr/adm/daemonlog. */
static void client_log(c, cmd, status, size)
struct client *c;
char *cmd;
char *status;
long size;
{
	if (!quiet)
		syslog(LOG_INFO, "%s \"%s %s\" %.3s %ld", inet_ntoa(c->addr),
		    cmd ? cmd : "", c->path ? c->path : "", status, size);
}

/* 80286: this called client_throttle, with no argument.  The rest of the
   request has to be read before the error is sent, so if that was not in
   the same packet as the command, the client was never answered. */
static void http_bad(c, cmd, error)
struct client *c;
char *cmd;
int error;
{
	char *p;

	c->error = error;
	client_log(c, cmd, errors[error].status, 0L);
	if (error == ERR_MOVED) {
		/* The new address is this one with a slash.  Two slashes
		   at the start would make the path a machine's name. */
		if ((p = strchr(c->path, '?')) != NULL)
			*p = 0;
		while (c->path[1] == '/')
			c->path++;
	}
	client_unthrottle(c);
	c->state_3 = HTTP_ERROR_IN;
}

/* 80286: send an error, then its page unless only the head is wanted */
static void client_error(c)
struct client *c;
{
	c->state_3 = HTTP_ERROR;
	if (c->error == ERR_MOVED)
		client_sendtextfmt(c, "HTTP/1.1 %1s\r\nConnection: close\r\nLocation: %3s/\r\nContent-type: text/html\r\n\r\n", 0L, 0L);
	else
		client_sendtextfmt(c, "HTTP/1.1 %1s\r\nConnection: close\r\nContent-type: text/html\r\n\r\n", 0L, 0L);
}

static void client_error_body(c)
struct client *c;
{
	if (c->command == CMD_HEAD) {
		client_destroy(c);
		return;
	}
	c->state_3 = HTTP_ERROR_BODY;
	client_sendtextfmt(c, "<html>\n<head><title>%1s</title></head>\n<body>\n<h1>%1s</h1>\n<p>\n%2s\n</p>\n</body>\n</html>\n", 0L, 0L);
}

/* Begin the reply, we will work through a few states sending the lines out */
static void client_reply(c)
struct client *c;
{
	time_t t = time(NULL);
	/* Work through the reply states */
	if (c->same) {
		c->state_3 = HTTP_REPLY_SAME;
		client_sendtextfmt(c, "HTTP/1.1 304 Not Modified\r\nConnection: close\r\nDate: %1t\r\nLast-Modified: %2t\r\n\r\n", (long)t, (long)c->mtime);
		return;
	}
	c->state_3 = HTTP_REPLY;
	client_sendtextfmt(c, "HTTP/1.1 200 OK\r\nConnection: close\r\nDate: %1t\r\nContent-type: ",(long)t, 0L);
}

static void client_reply_type(c)
struct client *c;
{
	c->state_3 = HTTP_REPLY_TYPE;
	client_sendtext(c, file_type[c->file_type]);
}

/* Now send the file information */
static void client_reply_stat(c)
struct client *c;
{
	/* 80286: the date is from open_with_care, which has looked already */
	c->state_3 = HTTP_REPLY_STAT;
	if (c->list)
		client_sendtext(c, "\r\n\r\n");
	else
		client_sendtextfmt(c, "\r\nLast-Modified: %1t\r\nContent-Length: %2d\r\n\r\n", (long)c->mtime, c->size);
}


/* The reply text is sent, send the file - or finish in HEAD mode */
static void client_reply_file(c)
struct client *c;
{
	if (c->command == CMD_HEAD) {
		client_destroy(c);
		return;
	}
	if (c->list) {
		char name[LINESZ + sizeof(WEBINDEX)];

		c->state_3 = HTTP_LIST_HEAD;
		if (*clean_path(c, name) == 0)
			client_sendtextfmt(c, "<html>\n<head><title>Index of %1n</title></head>\n<body>\n<h1>Index of %1n</h1>\n<pre>\n", 0L, 0L);
		else
			client_sendtextfmt(c, "<html>\n<head><title>Index of %1n</title></head>\n<body>\n<h1>Index of %1n</h1>\n<pre>\n<a href=\"../\">../</a>\n", 0L, 0L);
		return;
	}
	c->state_3 = HTTP_REPLY_FILE;
	client_sendfile(c, c->out_fd);
}

/* 80286: begin sending the names in a directory */
static void client_list(c)
struct client *c;
{
	c->state_3 = HTTP_LIST;
	c->aux[0] = 0;
	c->out_fmt = 0;
	c->state_2 = O1_LIST;
	client_waitw(c);
}

static void client_list_end(c)
struct client *c;
{
	c->state_3 = HTTP_LIST_END;
	client_sendtext(c, "</pre>\n</body>\n</html>\n");
}

/* 80286: a client that has a copy of the file sends back the date that
   came with it.  If the file still has that date, the copy will do.  Any
   other date, or the same one written another way, gets the file. */
static void http_param(c)
struct client *c;
{
	static char since[] = "If-Modified-Since:";
	char date[512];
	char *p;

	if (c->list || strncasecmp(c->aux, since, sizeof(since) - 1))
		return;
	p = c->aux + sizeof(since) - 1;
	while (*p == ' ' || *p == '\t')
		p++;
	http_date((long)c->mtime, date);
	if (strncmp(p, date, strlen(date)) == 0)
		c->same = 1;
}

/* A line of ascii has been accumulated and the client is throttled */
static void client_s1_line(c)
struct client *c;
{
	char *np;
	char *cmd;
	char *ver;
	int blank = (c->lbp == 0);

	ctrace(c, "s1_line");
	c->lbp = 0;

	/* We have a line of something. Decide what we do next */
	switch (c->state_3) {
	case HTTP_CMD:
		np = strchr(c->linebuf, '\r');
		if (np)
			*np = 0;
		c->path = NULL;
		cmd = strtok(c->linebuf, whitespace);
		if (cmd == NULL)
			goto bad400;
		c->path = strtok(NULL, whitespace);
		if (c->path == NULL)
			goto bad400;
		if (c->badline) {
			http_bad(c, cmd, c->badline);
			return;
		}
		ver = strtok(NULL, whitespace);
		if (ver == NULL)
			goto bad400;
		/* FIXME: should check for 0.9 and skip waiting stuff */
		if (strncmp(ver, "HTTP/",5))
			goto bad400;
		if (strcmp(cmd, "GET") == 0)
			c->command = CMD_GET;
		else if (strcmp(cmd, "HEAD") == 0)
			c->command = CMD_HEAD;
		else {
			http_bad(c, cmd, ERR_METHOD);
			return;
		}
		/* So far so good */
		c->out_fd = open_with_care(c);
		if (c->out_fd == -1) {
			http_bad(c, cmd, c->error);
			return;
		}
		/* Ready to parse the parameters */
		c->state_3 = HTTP_PARAM;
		ctrace(c, "move to param");
		client_unthrottle(c);
		return;
	case HTTP_PARAM:
		if (blank) {
			ctrace(c, "move to reply");
			/* Blank line - commence reply */
			c->state_3 = HTTP_REPLY;
			client_log(c, c->command == CMD_HEAD ? "HEAD" : "GET",
			    c->same ? "304" : "200", c->same ? 0L : c->size);
			client_reply(c);
			/* Keep throttled */
			return;
		}
		/* Cookies, accept and other crap */
		/* Fingers in ears, sing loudly */
		http_param(c);	/* 80286: but for one of them */
		client_unthrottle(c);
		return;
	case HTTP_ERROR_IN:
		if (blank) {
			ctrace(c, "move to reply");
			/* Blank line - commence reply */
			/* Keep throttled */
			client_error(c);
			return;
		}
		/* Cookies, accept and other crap */
		/* Fingers in ears, sing loudly */
		client_unthrottle(c);
		return;
	case HTTP_REPLY:
	case HTTP_ERROR:
		/* Throttled in this state so a reply is not wanted but
		   could arrive before we throttle. If so we can happily
		   discard it as we don't do keepalive */
		return;
	default:
		syslog(LOG_ERR, "s3botch %d", c->state_3);
		exit(1);
	}
bad400:
	http_bad(c, cmd, ERR_BAD);
}

static void client_read_event(c)
struct client *c;
{
	char buf[512];		/* 80286: was 80 */
	int l;
	int p;

	ctrace(c, "read_event");

	client_active(c);

	l = read(c->fd, buf, sizeof(buf));

	if (l == 0 || (l < 0 && errno != EWOULDBLOCK)) {
		client_destroy(c);
		return;
	}

	p = 0;
	while(p < l) {
		switch(c->state_1) {
		case S1_LINE:
			if (buf[p] == '\n') {
				if (c->state_3 == HTTP_CMD)
					c->linebuf[c->lbp] = 0;
				else
					c->aux[c->lbp] = 0;
				client_throttle(c);
				client_s1_line(c);
			}
			else if (c->state_3 != HTTP_CMD) {
				/* 80286: the start of the line will do */
				if (buf[p] != '\r' &&
				    c->lbp < sizeof(c->aux) - 1)
					c->aux[c->lbp++] = buf[p];
			}
			else {
				/* 80286: leave room for the 0, and keep
				   control characters out of the log */
				if ((buf[p] < ' ' && buf[p] != '\r' &&
				    buf[p] != '\t') || buf[p] == 0177 ||
				    (buf[p] & 0200))
					c->badline = ERR_BAD;
				if (c->lbp < sizeof(c->linebuf) - 1)
					c->linebuf[c->lbp++] = buf[p];
				else if (c->badline == 0)
					c->badline = ERR_TOOLONG;
			}
			p++;
			break;
		case S1_DISCARD:
			p = l;
			break;
		default:
			syslog(LOG_ERR, "s1 botch");
			exit(1);
		}
	}
}

static void client_except_event(c)
struct client *c;
{
	ctrace(c, "exception");
	client_destroy(c);
}

static void client_tick(now)
time_t now;
{
	struct client *c;
	struct linger ling;
	int i;
	accept_wait = 0;
	for (i = 0; i < MAX_CLIENT; i++) {
		c = &client[i];
		if (c->fd == -1)
			continue;
		/* 80286: a client that has stopped reading would leave
		   what is queued for it in the kernel for good, so throw
		   that away */
		if ((now - c->tick) > MAX_IDLE) {
			ling.l_onoff = 1;
			ling.l_linger = 0;
			(void)setsockopt(c->fd, SOL_SOCKET, SO_LINGER,
			    (char *)&ling, sizeof(ling));
			client_destroy(c);
		}
		/* 80286: a slow client, whose file is being sent, is not
		   idle.  This dropped it too. */
		if (client_idle == 0 && (now - c->tick) > BUSY_IDLE &&
		    (c->state_3 == HTTP_CMD || c->state_3 == HTTP_PARAM ||
		    c->state_3 == HTTP_ERROR_IN))
			client_destroy(c);
	}
}

static void usage()
{
	fprintf(stderr, "usage: uweb [-Xdq] [-p port] [-u user] [directory]\n");
	exit(1);
}

/* 80286: write our process number where kill can find it */
static void write_pid()
{
	FILE *fp = fopen(WEBPID, "w");

	if (fp == NULL)
		return;
	fprintf(fp, "%d\n", getpid());
	fclose(fp);
}

int main(argc, argv)
int argc;
char *argv[];
{
	fd_set rv,wv,ev;
	struct timeval tv;
	char *root = WEBROOT;
	char *user = WEBUSER;
	long port = WEBPORT;
	int debug = 0;
	struct passwd *pw = NULL;
	extern char *optarg;
	extern int optind;
	int i;
	int fd;
	struct client *c;
	time_t last_tick = time(NULL);
	time_t this_tick;
	
	/* 80286: the arguments, the log and running as a daemon are new */
	while ((i = getopt(argc, argv, "Xdp:qu:")) != EOF)
		switch (i) {
		case 'X':
			list_dirs = 1;
			break;
		case 'd':
			debug = 1;
			break;
		case 'p':
			port = atol(optarg);
			if (port < 1 || port > 65535L) {
				fprintf(stderr, "uweb: %s: bad port\n", optarg);
				exit(1);
			}
			break;
		case 'q':
			quiet = 1;
			break;
		case 'u':
			user = optarg;
			break;
		default:
			usage();
		}
	if (argc - optind > 1)
		usage();
	if (argc - optind == 1)
		root = argv[optind];

	for (i = getdtablesize(); --i > 2; )
		close(i);
	if (geteuid() == 0) {
		pw = getpwnam(user);
		if (pw == NULL) {
			fprintf(stderr, "uweb: %s: unknown user\n", user);
			exit(1);
		}
		endpwent();
	}
	if (chdir(root)) {
		fprintf(stderr, "uweb: %s: %s\n", root, strerror(errno));
		exit(1);
	}

	signal(SIGPIPE, SIG_IGN);

	server_fd = tcp_listener((unsigned int)port);

	openlog("uweb", LOG_PID | LOG_NDELAY | (debug ? LOG_PERROR : 0),
	    LOG_DAEMON);
	if (!debug && daemon(1, 0) < 0) {
		perror("uweb: fork");
		exit(1);
	}
	/* This also reads the time zone, which is out of reach later */
	syslog(LOG_INFO, "serving %s on port %u", root, (unsigned int)port);
	if (pw) {
		/* Only root can open port 80.  From here on nothing outside
		   the directory can be reached, and nothing in it changed. */
		write_pid();
		if (initgroups(pw->pw_name, pw->pw_gid) || setgid(pw->pw_gid) ||
		    chroot(".") || setuid(pw->pw_uid)) {
			syslog(LOG_ERR, "%s: %m", user);
			exit(1);
		}
	}

	/* A client needs two files, its connection and what it is sent.
	   Take only as many as there are files for: the others wait in the
	   queue.  Any more were told that their file did not exist. */
	i = dup(0);
	close(i);
	client_max = (getdtablesize() - i) / 2;
	if (client_max > MAX_CLIENT)
		client_max = MAX_CLIENT;
	client_idle = client_max;

	FD_ZERO(&rx_set);
	FD_ZERO(&tx_set);
	FD_ZERO(&ex_set);

	client_init();
	client_set_maxfd();

	while(1) {
		rv = rx_set;
		wv = tx_set;
		ev = ex_set;

		tv.tv_sec = 5;
		tv.tv_usec = 0;

		/* Don't bother with taking new connections if
		   we are busy */
		if (client_idle && !accept_wait) {
			FD_SET(server_fd, &rv);
			FD_SET(server_fd, &ev);
		}

		/* 80286: with no clients there is nothing to time, so sleep
		   until one comes and let the memory be used */
		if (select(client_max_fd, &rv, &wv, &ev,
		    client_idle == client_max && !accept_wait ?
		    (struct timeval *)NULL : &tv) < 0) {
			if (errno == EINTR)
				continue;
			syslog(LOG_ERR, "select: %m");
			exit(1);
		}
		if (FD_ISSET(server_fd, &rv))
			client_new(server_fd);

		for(i = 0; i < MAX_CLIENT; i++) {
			c = &client[i];
			fd = c->fd;
			if (fd == -1)
				continue;
			if (FD_ISSET(fd, &rv))
				client_read_event(c);
			if (FD_ISSET(fd, &wv))
				client_write_event(c);
			if (FD_ISSET(fd, &ev))
				client_except_event(c);
		}
		this_tick = time(NULL);
		if (this_tick > last_tick + TICK_GRAN) {
			last_tick = this_tick;
			client_tick(this_tick);
		}
		/* Throw out anything that finished this cycle */
		client_reaper();
	}
}

#undef AUTOJOIN	 /* "JOIN :#channel\n" */
#define COMMANDCHAR	'/'
#define ASCIIHEXCHAR	'@'
#define HEXASCIICHAR	'#'
#define DEFAULT_LINES	24
#define DEFAULT_COLUMNS	78
#define USE_ANSICOLOR
/* each line of hist adds 512 bytes to resident size */
#define HISTLEN		9	/* 80286: 8, and the one being typed */
#define RELEASE		"TinyIRC 1.1.1"
/* most bytes to try to read from server at one time */
#define IB_SIZE		4096
/* TinyIRC 1.1.1
   $Id$
   Copyright (C) 1991-2007 Nathan I. Laredo

   This program is modifiable/redistributable under the terms
   of the GNU General Public Licence version 2

   You should have received a copy of the GNU General Public License
   along with this program; if not, write to the Free Software
   Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.
   Send your comments to laredo@gnu.org (Nathan Laredo)
 */
#include <stdio.h>
#ifndef POSIX
#include <sgtty.h>
#define	USE_OLD_TTY
#include <sys/ioctl.h>
#if !defined(sun) && !defined(sequent) && !defined(__hpux) && \
	!defined(_AIX_)
#include <strings.h>
#define strchr index
#else
#include <string.h>
#endif
#else
#include <string.h>
#include <termios.h>
#endif
#include <pwd.h>
#include <ctype.h>
#include <unistd.h>
#include <sys/time.h>
#include <sys/file.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netdb.h>
#include <signal.h>
#include <errno.h>
#include <stdlib.h>
#include <time.h>
#include <arpa/inet.h>
struct dlist {
    char name[64];
    char mode[64];
    struct dlist *next;
};

/* 80286: isalpha has a table of only 128 characters */
#define letter(c) (isascii(c) && isalpha(c))
#define ischan(x) (x && (*x == '#' || *x == '&' || *x == '+'))
#define OBJ obj->name
#define raise_sig(x) kill(getpid(), x)
struct dlist *obj = NULL, *olist = NULL, *newobj;
unsigned short IRCPORT = DEFAULTPORT;
int my_tcp, sok = 1, my_tty, hline, dumb = 0, CO, LI, column;
char *tmp, *linein, *CM, *CS, *CE, *SO, *SE, *DC, *ptr, *term, *fromhost,
*TOK[20], IRCNAME[32], IRCLOGIN[64], IRCGECOS[64], inputbuf[512], ib[IB_SIZE],
 serverdata[512], ch, bp[1024], *hist[HISTLEN], termcap[1024];
/* 80286: 1024, since a command or a name goes before a line of 499 */
char lineout[1024];
char *MD = "", *ME = "";	/* 80286: bold, from termcap */
int welcome = 0;		/* 80286: the server has accepted the nick */
int ateof = 0;			/* 80286: -dumb has read all its input */
int nostop;			/* 80286: the shell has no job control */
int esc = 0;			/* 80286: how much of a key's sequence is read */
int hnew = 0;			/* 80286: the line of hist being typed */
char *envli, *envco;
int cursd = 0, curli = 0, curx = 0, noinput = 0, reconnect = 1;
fd_set readfs;
struct timeval timeout;
struct tm *timenow;
static time_t idletimer, datenow, wasdate, tmptime;
struct passwd *userinfo;
#ifdef  CURSES
#include <curses.h>
#else
#ifdef	POSIX
struct termios _tty;
tcflag_t _res_oflg, _res_lflg;
#define raw() (_tty.c_lflag &= ~(ICANON | ECHO | ICRNL | ISIG), \
	_tty.c_oflag &= ~ONLCR, tcsetattr(my_tty, TCSANOW, &_tty))
#define savetty() ((void) tcgetattr(my_tty, &_tty), \
	_res_oflg = _tty.c_oflag, _res_lflg = _tty.c_lflag)
#define resetty() (_tty.c_oflag = _res_oflg, _tty.c_lflag = _res_lflg,\
	(void) tcsetattr(my_tty, TCSADRAIN, &_tty))
#else
/* 80286: CBREAK and not RAW, so that a slow terminal can still stop the
   output with ^S.  No key makes a signal, and all 8 bits pass both ways. */
extern short ospeed;
struct sgttyb _tty, _otty;
struct tchars _tchars, _otchars;
struct ltchars _ltchars, _oltchars;
int _local, _olocal;
void savetty()
{
    ioctl(my_tty, TIOCGETP, &_otty);
    ioctl(my_tty, TIOCGETC, &_otchars);
    ioctl(my_tty, TIOCGLTC, &_oltchars);
    ioctl(my_tty, TIOCLGET, &_olocal);
    ospeed = _otty.sg_ospeed;
}
void raw()
{
    _tty = _otty;
    _tty.sg_flags |= CBREAK;
    _tty.sg_flags &= ~(ECHO | CRMOD);
    _tchars = _otchars;
    _tchars.t_intrc = _tchars.t_quitc = _tchars.t_eofc = _tchars.t_brkc = -1;
    _ltchars.t_suspc = _ltchars.t_dsuspc = _ltchars.t_rprntc =
	_ltchars.t_flushc = _ltchars.t_werasc = _ltchars.t_lnextc = -1;
    _local = _olocal | LLITOUT | LPASS8;
    ioctl(my_tty, TIOCSETN, &_tty);
    ioctl(my_tty, TIOCSETC, &_tchars);
    ioctl(my_tty, TIOCSLTC, &_ltchars);
    ioctl(my_tty, TIOCLSET, &_local);
}
void resetty()
{
    ioctl(my_tty, TIOCSETN, &_otty);
    ioctl(my_tty, TIOCSETC, &_otchars);
    ioctl(my_tty, TIOCSLTC, &_oltchars);
    ioctl(my_tty, TIOCLSET, &_olocal);
}
#endif
#endif
int putchar_x(c)
int c;
{
    return putchar(c);
}
#define	tputs_x(s) (tputs(s,0,putchar_x))
/* 80286: put the terminal back as it was, and exit */
void finish(status)
int status;
{
    if (!dumb) {
	resetty();
	tputs_x(tgoto(CS, -1, -1));
	tputs_x(tgoto(CM, 0, LI - 1));
    }
    exit(status);
}
/* 80286: whether input typed at the terminal is for this program */
int foreground()
{
    int pgrp;
    return dumb || ioctl(my_tty, TIOCGPGRP, &pgrp) < 0 ||
	pgrp == getpgrp(0);
}
int my_stricmp(str1, str2)
char *str1, *str2;
{
    int cmp;
    if (str1 == NULL || str2 == NULL) return 0;
    while (*str1 != 0 && str2 != 0) {
	if (letter(*str1) && letter(*str2)) {
	    cmp = *str1 ^ *str2;
	    if ((cmp != 32) && (cmp != 0))
		return (*str1 - *str2);
	} else {
	    if (*str1 != *str2)
		return (*str1 - *str2);
	}
	str1++;
	str2++;
    }
    return (*str1 - *str2);
}
struct dlist *additem(item, p)
char *item;
struct dlist *p;
{
    newobj = (struct dlist *) calloc(1, sizeof(struct dlist));
    if (newobj == NULL) {
	printf("*** Out of memory\n\r");
	finish(1);
    }
    /* 80286: calloc's zeros end a name that is cut short */
    strncpy(newobj->name, item, sizeof(newobj->name) - 1);
    newobj->next = p;
    return newobj;
}
struct dlist *finditem(item, p)
char *item;
struct dlist *p;
{
    while (p != NULL)
	if (my_stricmp(item, p->name) == 0)
	    break;
	else
	    p = p->next;
    return p;
}
struct dlist *delitem(item, p)
char *item;
struct dlist *p;
{
    struct dlist *prev = NULL, *start = p;
    while (p != NULL)
	if (my_stricmp(item, p->name) == 0) {
	    newobj = p->next;
	    if (obj == p)
		obj = NULL;
	    free(p);
	    if (prev == NULL)
		return newobj;
	    else {
		prev->next = newobj;
		return start;
	    }
	} else {
	    prev = p;
	    p = p->next;
	}
    return start;
}

void setnick(name)		/* 80286: a nick no longer than IRCNAME holds */
char *name;
{
    if (*name)
	strncpy(IRCNAME, name, sizeof(IRCNAME) - 1);
}
char encoded[512];
void hexascii(s)
char *s;
{
    int ch, i, j, k, l;

    j = k = l = 0;
    for (i = 0; i < strlen(s) && j < 400; i++) {
	ch = toupper(s[i]);
	if (ch >= '0' && ch <= '9')
	    (l = (l << 4) | (ch - '0'), k++);
	else if (ch >= 'A' && ch <= 'F')
	    (l = (l << 4) | (ch - 'A' + 10), k++);
	if (k == 2)
	    (encoded[j++] = l, k = 0);
    }
    encoded[j] = '\0';
}
void asciihex(s)
char *s;
{
    int i;

    *encoded = '\0';
    for (i = 0; i < strlen(s); i++)
	sprintf(&encoded[strlen(encoded)], "%02x", s[i]);
}
int sendline()
{
    if (write(my_tcp, lineout, strlen(lineout)) < 1)
	return 0;
    return 1;
}
void updatestatus()
{
    int n;
    char line[256];
    if (!dumb) {
	if (60 < (datenow = time(NULL)) - wasdate) {
	    wasdate = datenow;
	    timenow = localtime(&datenow);
	    tputs_x(tgoto(CM, 0, LI - 2));
	    tputs_x(SO);
	    if (obj != NULL)
		sprintf(line, "%02d:%02d %s %s (%s) %s", timenow->tm_hour,
			timenow->tm_min, IRCNAME, OBJ,
			obj->mode, RELEASE);
	    else
		sprintf(line, "%02d:%02d %s * * %s", timenow->tm_hour,
			timenow->tm_min, IRCNAME, RELEASE);
	    /* 80286: no more than the line holds */
	    n = printf("%.*s", CO, line);
	    for (; n < CO; n++)
		putchar(' ');
	    tputs_x(SE);
	}
    }
}
static int nop()
{
    return 1;
}
static int doerror()
{
    column = printf("*** ERROR:");
    return 2;
}
static int doinvite()
{
    printf("*** %s (%s) invites you to join %s.",
	   TOK[0], fromhost, TOK[3]);
    return 0;
}
static int dojoin()
{
    if (strcmp(TOK[0], IRCNAME) == 0) {
	/* 80286: a channel joined again after the connection was lost */
	if ((newobj = finditem(TOK[2], olist)) != NULL) {
	    newobj->mode[0] = '\0';
	    sprintf(lineout, "MODE :%s\n", newobj->name);
	    sendline();
	    printf("*** Joined %s again", newobj->name);
	    return 0;
	}
	obj = olist = additem(TOK[2], olist);
	sprintf(lineout, "MODE :%s\n", OBJ);
	sendline();
	printf("*** Now talking in %s", OBJ);
	wasdate = 0;
    } else
	printf("*** %s (%s) joined %s", TOK[0], fromhost, TOK[2]);
    return 0;
}
static int dokick()
{
    printf("*** %s was kicked from %s by %s (%s)",
	   TOK[3], TOK[2], TOK[0], TOK[4]);
    if (strcmp(TOK[3], IRCNAME) == 0) {
	olist = delitem(TOK[2], olist);
	if (obj == NULL)
	    obj = olist;
	if (obj != NULL)
	    printf("\n\r*** Now talking in %s", OBJ);
	wasdate = 0;
    }
    return 0;
}
static int dokill()
{
    printf("*** %s killed by %s: ", TOK[3], TOK[0]);
    if (strcmp(TOK[3], IRCNAME) == 0)
	reconnect = 0;		/* don't reconnect if killed */
    return 4;
}
static int domode()
{
    char *t = TOK[3], op = *TOK[3];
    printf("*** %s changed %s to:", TOK[0], TOK[2]);
    if ((newobj = finditem(TOK[2], olist)) != NULL) {
	while ((t = strpbrk(t, "-+psitnml")) != NULL) {
	    if (*t == '-' || *t == '+')
		op = *t;
	    else if (op == '-') {
		/* 80286: a mode may be cleared that was not set, or be
		   set again */
		if ((tmp = strchr(newobj->mode, *t)) != NULL)
		    for (; *tmp != '\0'; tmp++)
			*tmp = *(tmp + 1);
	    } else if (strchr(newobj->mode, *t) == NULL &&
		       strlen(newobj->mode) < sizeof(newobj->mode) - 1)
		strncat(newobj->mode, t, 1);
	    t++;
	}
	if (newobj == obj)
	    wasdate = 0;
    }
    return 3;
}
static int donick()
{
    if (strcmp(TOK[0], IRCNAME) == 0) {
	wasdate = 0;
	setnick(TOK[2]);
    }
    printf("*** %s is now known as %s", TOK[0], TOK[2]);
    return 0;
}
static int donotice()
{
    if (!ischan(TOK[2]))
	column = printf("-%s-", TOK[0]);
    else
	column = printf("-%s:%s-", TOK[0], TOK[2]);
    return 3;
}
static int dopart()
{
    printf("*** %s (%s) left %s", TOK[0], fromhost,
	   TOK[2]);
    if (strcmp(TOK[0], IRCNAME) == 0) {
	olist = delitem(TOK[2], olist);
	if (obj == NULL)
	    obj = olist;
	if (obj != NULL)
	    printf("\n\r*** Now talking in %s", OBJ);
	wasdate = 0;
    }
    return 0;
}
static int dopong()
{
    column = printf("*** Got PONG from %s:", TOK[0]);
    return 3;
}
static int doprivmsg()
{
#ifdef DO_CTCP
    if (strncmp(TOK[3], "\01PING", 5) == 0) {	/* lame ctcp ping hack */
	sprintf(lineout, "NOTICE %s :%s\n", TOK[0], TOK[3]);
	column = printf("*** CTCP PING from %s", TOK[0]);
	sendline();
	return 0;
    } else if (strncmp(TOK[3], "\01VERSION", 8) == 0) {		/* lame ctcp */
	sprintf(lineout, "NOTICE %s :\01VERSION " RELEASE " :*ix\01\n",
		TOK[0]);
	column = printf("*** CTCP VERSION from %s", TOK[0]);
	sendline();
	return 0;
    }
#endif
    /* 80286: what another client's /me sends */
    if (strncmp(TOK[3], "\01ACTION ", 8) == 0) {
	TOK[3] += 8;
	if ((tmp = strchr(TOK[3], '\01')) != NULL)
	    *tmp = '\0';
	if (ischan(TOK[2]) && obj != NULL && my_stricmp(OBJ, TOK[2]))
	    column = printf("* %s:%s", TOK[0], TOK[2]);
	else
	    column = printf("* %s", TOK[0]);
	return 3;
    }
    if (!ischan(TOK[2])) {
#ifdef USE_ANSICOLOR
	tputs_x(MD);
#endif
	column = printf("*%s*", TOK[0]);
    } else if (obj != NULL && my_stricmp(OBJ, TOK[2]))
	column = printf("<%s:%s>", TOK[0], TOK[2]);
    else
	column = printf("<%s>", TOK[0]);
    return 3;
}
static int doquit()
{
    printf("*** %s (%s) Quit (%s)", TOK[0], fromhost, TOK[2]);
    return 0;
}
static int dosquit()
{
    return 1;
}
static int dotime()
{
    return 1;
}
static int dotopic()
{
    printf("*** %s set %s topic to \"%s\"", TOK[0], TOK[2],
	   TOK[3]);
    return 0;
}
int donumeric(num)
int num;
{
    int i;
    struct dlist *p;
    switch (num) {
    case 1:
	/* 80286: The server says here which nick it gave, which may be
	   shorter than the one asked for.  It takes JOIN only from now on,
	   so channels are joined again here after a lost connection. */
	welcome = 1;
	setnick(TOK[2]);
	wasdate = 0;
	for (p = olist; p != NULL; p = p->next)
	    if (ischan(p->name)) {
		sprintf(lineout, "JOIN %s\n", p->name);
		sendline();
	    }
	break;
    case 352:
	column = printf("%-14s %-10s %-3s %s@%s :", TOK[3], TOK[7],
			TOK[8], TOK[4], TOK[5]);
	return 9;
    case 311:
	column = printf("*** %s is %s@%s", TOK[3], TOK[4], TOK[5]);
	return 6;
    case 324:
	if ((newobj = finditem(TOK[3], olist)) != NULL) {
	    strncpy(newobj->mode, TOK[4], sizeof(newobj->mode) - 1);
	    wasdate = 0;
	}
	break;
    case 329:
	tmptime = atol(TOK[4]);	/* 80286: a time is a long */
	strcpy(lineout, ctime(&tmptime));
	tmp = strchr(lineout, '\n');
	if (tmp != NULL)
	    *tmp = '\0';
	column = printf("*** %s formed %s", TOK[3], lineout);
	return 0;
    case 333:
	tmptime = atol(TOK[5]);
	strcpy(lineout, ctime(&tmptime));
	tmp = strchr(lineout, '\n');
	if (tmp != NULL)
	    *tmp = '\0';
	column = printf("*** %s topic set by %s on %s", TOK[3], TOK[4],
			lineout);
	return 0;
    case 317:
	tmptime = atol(TOK[5]);
	strcpy(lineout, ctime(&tmptime));
	tmp = strchr(lineout, '\n');
	if (tmp != NULL)
	    *tmp = '\0';
	column = printf("*** %s idle %s second(s), on since %s",
			TOK[3], TOK[4], lineout);
	return 0;
    case 432:
    case 433:
	/* 80286: once the server has accepted a nick, one that it refuses
	   changes nothing */
	if (welcome)
	    break;
	printf("*** You've chosen an invalid nick.  Choose again.");
	tmp = IRCNAME;
	if (!dumb) {
	    tputs_x(tgoto(CM, 0, LI - 1));
	    tputs_x(CE);
	    resetty();
	} else
	    putchar('\n');
	printf("New Nick? ");
	fflush(stdout);
	/* 80286: the old nick's length has nothing to do with the new one's,
	   and the input may end here */
	while ((i = getchar()) != '\n' && i != EOF)
	    if (i > ' ' && tmp < &IRCNAME[sizeof(IRCNAME) - 1])
		*(tmp++) = i;
	if (i == EOF)
	    finish(1);
	if (tmp != IRCNAME)
	    *tmp = '\0';
	if (!dumb) {
	    raw();
#ifdef CURSES
	    nonl();
	    noecho();
#endif
	    tputs_x(tgoto(CM, 0, LI - 1));
	    tputs_x(CE);
	}
	sprintf(lineout, "NICK :%s\n", IRCNAME);
	sendline();
#ifdef AUTOJOIN
	sprintf(lineout, AUTOJOIN);
	sendline();
#endif
	return wasdate = 0;
    default:
	break;
    }
    column = printf("%s", TOK[1]);
    return 3;
}
#define LISTSIZE 49
static char *clist[LISTSIZE] =
{"ADMIN", "AWAY", "CLOSE", "CONNECT", "DIE", "DNS", "ERROR", "HASH",
"HELP", "INFO", "INVITE", "ISON", "JOIN", "KICK", "KILL", "LINKS", "LIST",
 "LUSERS", "MODE", "MOTD", "MSG", "NAMES", "NICK", "NOTE", "NOTICE", "OPER",
 "PART", "PASS", "PING", "PONG", "PRIVMSG", "QUIT", "REHASH", "RESTART",
 "SERVER", "SQUIT", "STATS", "SUMMON", "TIME", "TOPIC", "TRACE", "USER",
 "USERHOST", "USERS", "VERSION", "WALLOPS", "WHO", "WHOIS", "WHOWAS"};
#define DO_JOIN 12
#define DO_MSG 20
#define DO_PART 26
#define DO_PRIVMSG 30
#define DO_QUIT 31
static int numargs[LISTSIZE] =
{
    15, 1, 15, 3, 15, 15, 15, 1, 15, 15, 15, 15, 15, 3, 2, 15, 15, 15,
    15, 15, 2, 1, 1, 2, 2, 15, 15, 1, 1, 1, 2, 1, 15, 15, 15, 2, 15,
    15, 15, 2, 15, 4, 15, 15, 15, 1, 15, 15, 15
};
static int (*docommand[LISTSIZE]) () =
{
    nop, nop, nop, nop, nop, nop, doerror, nop, nop, nop, doinvite,
	nop, dojoin, dokick, dokill, nop, nop, nop, domode, nop, nop, nop,
	donick, nop, donotice, nop, dopart, nop, nop, dopong, doprivmsg,
	doquit, nop, nop, nop, dosquit, nop, nop, dotime, dotopic, nop, nop,
	nop, nop, nop, nop, nop, nop, nop
};
int wordwrapout(p, count)
char *p;
int count;
{
    while (p != NULL) {
	if ((tmp = strchr(p, ' ')))
	    *(tmp++) = '\0';
	if ((int) strlen(p) < CO - count)	/* 80286: count may pass CO */
	    count += printf(" %s", p);
	else
	    count = printf("\n\r   %s", p);
	p = tmp;
    }
    return count;
}
int parsedata()
{
    int i, n, found = 0;

    if (serverdata[0] == '\0')
	return 1;
    TOK[i = 0] = serverdata;
    TOK[i]++;
    while (TOK[i] != NULL && i < 15)
	if (*TOK[i] == ':')
	    break;
	else {
	    if ((tmp = strchr(TOK[i], ' '))) {
		TOK[++i] = &tmp[1];
		*tmp = '\0';
	    } else
		TOK[++i] = NULL;
	}
    if (TOK[i] != NULL && *TOK[i] == ':')
	TOK[i]++;
    TOK[++i] = NULL;
    /* 80286: a word that the server leaves out is empty, not NULL */
    for (n = 0; TOK[n] != NULL; n++);
    for (i = n; i < 20; i++)
	TOK[i] = "";
    if ((tmp = strchr(TOK[0], '!'))) {
	fromhost = &tmp[1];
	*tmp = '\0';
    } else
	fromhost = "";
    if (serverdata[0] == 'P') {
	sprintf(lineout, "PONG :%s\n", TOK[1]);
	return sendline();
    }
    /* 80286: move up a line only when there is something to show */
    if (!dumb) {
	tputs_x(tgoto(CM, 0, LI - 3));
	putchar('\n');
    }
    column = 0;
    if ((i = atoi(TOK[1])))
	i = donumeric(i);
    else {
	for (i = 0; i < LISTSIZE && !found; i++)
	    found = (strcmp(clist[i], TOK[1]) == 0);
	if (found)
	    i = (*docommand[i - 1]) ();
	else
	    i = nop();
    }
    if (i) {
#ifdef HEXTEXT			/* 80286: "@name" is not hexadecimal now */
	if (*TOK[i] == ASCIIHEXCHAR && TOK[i + 1] == NULL) {
	    hexascii(&TOK[i][1]);
#ifdef USE_ANSICOLOR
	    tputs_x(MD);
#endif
	    wordwrapout(encoded);
#ifdef USE_ANSICOLOR
	    tputs_x(ME);
#endif
	} else
#endif
	{
	    while (i < n)
		column = wordwrapout(TOK[i++], column);
#ifdef USE_ANSICOLOR
	    tputs_x(ME);
#endif
	}
    }
    if (dumb)
	putchar('\n');
    if (strncmp(TOK[1], "Closing", 7) == 0)
	return (reconnect = 0);
    return 1;
}
int serverinput()
{
    int count, i;
    /* 80286: a signal, or nothing there to read, is not the end */
    if ((count = read(my_tcp, ib, IB_SIZE)) < 1)
	return count < 0 && (errno == EINTR || errno == EWOULDBLOCK);
    for (i = 0; i < count; i++)
	if (ib[i] == '\n') {
	    serverdata[cursd] = '\0';
	    cursd = 0;
	    if (!parsedata())
		return 0;
	} else {
	    /* 80286: Drop the end of a line that is too long.  Drop control
	       characters, which could be another user's commands to this
	       terminal, but not the ^A that marks CTCP. */
	    if (ib[i] == '\t')
		ib[i] = ' ';
	    if (cursd < sizeof(serverdata) - 1 && ib[i] != '\177' &&
		((ib[i] & 0340) != 0 || ib[i] == '\01'))
		serverdata[cursd++] = ib[i];
	}
    return 1;
}
void parseinput()
{
    int i, j, outcol, c, found = 0;
    if (*linein == '\0')
	return;
    strcpy(inputbuf, linein);
    TOK[i = 0] = inputbuf;
    while (TOK[i] != NULL && i < 5)
	if ((tmp = strchr(TOK[i], ' '))) {
	    TOK[++i] = &tmp[1];
	    *tmp = '\0';
	} else
	    TOK[++i] = NULL;
    TOK[++i] = NULL;
    if (!dumb) {
	tputs_x(tgoto(CM, 0, LI - 3));
	putchar('\n');
    }
    if (*TOK[0] == COMMANDCHAR) {
	TOK[0]++;
	for (i = 0; i < strlen(TOK[0]) && letter(TOK[0][i]); i++)
	    TOK[0][i] = toupper(TOK[0][i]);
	for (i = 0; i < LISTSIZE && !found; i++)
	    found = (strncmp(clist[i], TOK[0], strlen(TOK[0])) == 0);
	i--;
	/* 80286: IRC has no command for /me.  It is a message that other
	   clients show as something that you do. */
	if (strcmp(TOK[0], "ME") == 0) {
	    for (tmp = &linein[3]; *tmp == ' '; tmp++)
		;
	    if (*tmp == '\0') {
		printf("*** Unable to parse message");
		return;
	    }
	    if (obj == NULL) {
		printf("*** Nowhere to send");
		return;
	    }
	    sprintf(lineout, "PRIVMSG %s :\01ACTION %s\01\n", OBJ, tmp);
	    outcol = printf("* %s", IRCNAME);
	    for (j = 1; TOK[j] != NULL; j++)
		outcol = wordwrapout(TOK[j], outcol);
	    sendline();
	    idletimer = time(NULL);
	    return;
	}
#ifdef AUTOJOIN
	if (!found || i == DO_JOIN || i == DO_PART) {
#else
	if (!found) {
#endif
	    printf("*** Invalid command");
	    return;
	}
	/* 80286: these need a channel or a name */
	if ((i == DO_JOIN || i == DO_PART) && TOK[1] == NULL) {
	    printf("*** Unable to parse message");
	    return;
	}
#ifndef AUTOJOIN
	if (i == DO_JOIN) {
	    if ((newobj = finditem(TOK[1], olist)) != NULL) {
		wasdate = 0;
		obj = newobj;
		printf("*** Now talking in %s", OBJ);
		return;
	    } else if (!ischan(TOK[1])) {
		obj = olist = additem(TOK[1], olist);
		printf("*** Now talking to %s", OBJ);
		wasdate = 0;
		return;
	    }
	}
	if (i == DO_PART && !ischan(TOK[1]))
	    if ((newobj = finditem(TOK[1], olist)) != NULL) {
		wasdate = 0;
		olist = delitem(TOK[1], olist);
		if (obj == NULL)
		    obj = olist;
		printf("*** No longer talking to %s", TOK[1]);
		if (obj != NULL)
		    printf(", now %s", OBJ);
		wasdate = 0;
		return;
	    }
#endif
	if (i == DO_MSG)
	    i = DO_PRIVMSG;
	if (i == DO_PRIVMSG && (TOK[1] == NULL || TOK[2] == NULL)) {
	    printf("*** Unable to parse message");
	    return;
	}
	strcpy(lineout, clist[i]);
	if (i == DO_QUIT)
	    reconnect = 0;
	if (i == DO_QUIT && TOK[1] == NULL)
	    strcat(lineout, " :" RELEASE);
	j = 0;
	if (i != DO_PRIVMSG || TOK[1] == NULL)
	    outcol = printf("= %s", lineout);
	else if (ischan(TOK[1]))
	    outcol = printf(">%s>", TOK[1]);
	else {
#ifdef USE_ANSICOLOR
	    tputs_x(MD);
#endif
	    outcol = printf("-> *%s*", TOK[1]);
	}
	while (TOK[++j]) {
	    c = strlen(lineout);
	    sprintf(&lineout[c], "%s%s", ((j == numargs[i] &&
			      TOK[j + 1] != NULL) ? " :" : " "), TOK[j]);
	    if (j > 1 || i != DO_PRIVMSG)
		outcol = wordwrapout(TOK[j], outcol);
#ifdef USE_ANSICOLOR
	    tputs_x(ME);
#endif
	}
	strcat(lineout, "\n");
    } else {
	if (obj == NULL) {
	    printf("*** Nowhere to send");
	    return;
	}
#ifdef HEXTEXT
	if (*TOK[0] == ASCIIHEXCHAR) {
	    asciihex(&linein[1]);
	    strcpy(&linein[1], encoded);
	} else if (*TOK[0] == HEXASCIICHAR) {
	    /* display decoded line */
	    hexascii(&linein[1]);
	    outcol = wordwrapout(encoded);
	    return;
	}
#endif
	sprintf(lineout, "PRIVMSG %s :%s\n", OBJ, linein);
	outcol = printf("> %s", TOK[j = 0]);
	while (TOK[++j])
	    outcol = wordwrapout(TOK[j], outcol);
    }
    sendline();
    idletimer = time(NULL);
}
void mypchar(c)
char c;
{
    if (c >= ' ' || !isascii(c))	/* 80286: a char is signed */
	putchar(c);
    else {
	tputs_x(SO);
	putchar(c + 64);
	tputs_x(SE);
    }
}
void ppart()
{
    int i, x = (curx / CO) * CO;
    tputs_x(tgoto(CM, 0, LI - 1));
    /* 80286: before the text, since after a full line the cursor is still
       on the last character */
    tputs_x(CE);
    for (i = x; i < x + CO && i < curli; i++)
	mypchar(linein[i]);
    tputs_x(tgoto(CM, curx % CO, LI - 1));
}
void histupdate()
{
    strcpy(linein, hist[hline]);	/* 80286: a copy, to edit */
    curx = curli = strlen(linein);
    ppart();
}

void userinput()
{
    int i, z;
    if (dumb) {
	if (fgets(linein, 500, stdin) == NULL) {	/* 80286 */
	    ateof = 1;
	    strcpy(linein, "/quit");
	}
	tmp = strchr(linein, '\n');
	if (tmp != NULL)
	    *tmp = '\0';
	parseinput();
	putchar('\n');
    } else {
	if ((i = read(my_tty, &ch, 1)) < 1) {
	    if (i == 0)		/* 80286: the terminal has gone */
		finish(1);
	    return;
	}
	if (ch == '\177')
	    ch = '\10';
	/* 80286: an arrow key sends ESC, "[" or "O" as the terminal's mode
	   is, and A to D.  Other keys send ESC, "[" or "O", perhaps some
	   numbers, and one more character.  They do nothing. */
	if (ch == '\33') {
	    esc = 1;
	    return;
	}
	if (esc == 1) {
	    esc = 0;
	    if (ch == '[' || ch == 'O') {
		esc = 2;
		return;
	    }
	} else if (esc == 2 && ch >= ' ') {
	    if (ch < '@')
		return;
	    esc = 0;
	    if (ch == 'A')
		ch = '\20';
	    else if (ch == 'B')
		ch = '\16';
	    else if (ch == 'C')
		ch = '\6';
	    else if (ch == 'D')
		ch = '\2';
	    else
		return;
	} else
	    esc = 0;
	switch (ch) {
	case '\3':
	    raise_sig(SIGINT);
	    break;
	case '\0':
	    if (curx >= CO) {
		curx = 0;
		ppart();
	    } else
		tputs_x(tgoto(CM, curx = 0, LI - 1));
	    break;
	case '\4':
	case '\10':
	    if (curx || (ch == '\4' && curli)) {	/* 80286: ^D there too */
		if (ch == '\4' && curx < curli)
		    curx++;
		if (curli == curx)
		    linein[(--curx)] = '\0';
		else
		    for (i = (--curx); i < curli; i++)
			linein[i] = linein[i + 1];
		curli--;
		/* 80286: a longer line has a character to bring in */
		if (DC != NULL && curx % CO != CO - 1 &&
		    curli < (curx / CO + 1) * CO) {
		    tputs_x(tgoto(CM, curx % CO, LI - 1));
		    tputs_x(DC);
		} else
		    ppart();
	    }
	    break;
	case '\2':
	    if (curx > 0)
		curx--;
	    if (curx % CO == CO - 1)
		ppart();
	    else
		tputs_x(tgoto(CM, curx % CO, LI - 1));
	    break;
	case '\5':
	    curx = curli;
	case '\14':
	    ppart();
	    break;
	case '\6':
	    if (curx < curli)
		curx++;
	    if (curx % CO == 0)		/* 80286: the next part of the line */
		ppart();
	    else
		tputs_x(tgoto(CM, curx % CO, LI - 1));
	    break;
	case '\16':
	    /* 80286: from the oldest line to the one being typed, and no
	       further */
	    if (hline == hnew)
		break;
	    if ((++hline) >= HISTLEN)
		hline = 0;
	    histupdate();
	    break;
	case '\20':
	    i = (hline == 0 ? HISTLEN : hline) - 1;
	    if (i == hnew || *hist[i] == '\0')
		break;
	    if (hline == hnew)
		strcpy(hist[hnew], linein);
	    hline = i;
	    histupdate();
	    break;
	case '\r':
	case '\n':
	    if (!curli)
		return;
	    tputs_x(tgoto(CM, 0, LI - 1));
	    tputs_x(CE);
	    parseinput();
	    /* 80286: an older line that is sent again is now the newest */
	    strcpy(hist[hnew], linein);
	    if ((++hnew) >= HISTLEN)
		hnew = 0;
	    hline = hnew;
	    curx = curli = 0;
	    *linein = '\0';
	    break;
	case '\27':
	    if (obj == NULL)
		break;
	    obj = obj->next;
	    if (obj == NULL)
		obj = olist;
	    wasdate = 0;
	    break;
	case '\32':
	    raise_sig(SIGTSTP);
	    break;
	default:
	    if (curli < 499) {
		if (curli == curx) {
		    linein[++curli] = '\0';
		    linein[curx++] = ch;
		    mypchar(ch);
		} else {
		    for (i = (++curli); i >= curx; i--)
			linein[i + 1] = linein[i];
		    linein[curx] = ch;
		    for (i = (curx % CO); i < CO &&
			 (z = (curx / CO) * CO + i) < curli; i++)
			mypchar(linein[z]);
		    curx++;
		}
		/* 80286: the line only grew, so CE is not needed, and on a
		   full line it would clear the last character */
		if (curx % CO == 0)
		    ppart();
	    }
	    break;
	}
    }
}
void cleanup(sig)
int sig;
{
    if (!dumb) {
	resetty();
	tputs_x(tgoto(CS, -1, -1));
	tputs_x(tgoto(CM, 0, LI - 1));
	fflush(stdout);
    }
#if ! defined(__hpux) && ! defined(__CYGWIN__)
    psignal(sig, "tinyirc");
#endif
    if (sig != SIGTSTP)
	exit(128 + sig);
    raise_sig(SIGSTOP);
}
void stopin()
{
    signal(SIGTTIN, stopin);
    noinput = 1;
}

void redraw()
{
    signal(SIGCONT, redraw);
    if (!nostop)
	signal(SIGTSTP, cleanup);
    /* 80286: Take the terminal back only in the foreground.  main tries
       again while noinput is set. */
    noinput = !foreground();
    if (!dumb && !noinput) {
	raw();
#ifdef CURSES
	nonl();
	noecho();
#endif
	wasdate = 0;
	tputs_x(tgoto(CS, LI - 3, 0));
	updatestatus();
	tputs_x(tgoto(CM, LI - 3, 0));
    }
}
int makeconnect(hostname)
char *hostname;
{
    struct sockaddr_in sa;
    struct hostent *hp;
    int s, t;
    static struct hostent number;
    static struct in_addr addr;
    static char *addrs[2];
    cursd = welcome = 0;	/* 80286 */
    /* 80286: gethostbyname does not take an address in numbers */
    addr.s_addr = inet_addr(hostname);
    if (addr.s_addr != (unsigned long) -1) {
	addrs[0] = (char *) &addr;
	number.h_addr_list = addrs;
	number.h_addrtype = AF_INET;
	number.h_length = sizeof(addr);
	hp = &number;
    } else if ((hp = gethostbyname(hostname)) == NULL) {
	fprintf(stderr, "*** %s: unknown host\n", hostname);
	return -1;
    }
    for (t = 0, s = -1; s < 0 && hp->h_addr_list[t] != NULL; t++) {
	bzero(&sa, sizeof(sa));
	bcopy(hp->h_addr_list[t], (char *) &sa.sin_addr, hp->h_length);
	sa.sin_family = hp->h_addrtype;
	sa.sin_port = htons((unsigned short) IRCPORT);
	s = socket(hp->h_addrtype, SOCK_STREAM, 0);
	if (s > 0) {
	    if (connect(s, (struct sockaddr *) &sa, sizeof(sa)) < 0) {
		fprintf(stderr, "*** %s: %s\n", hostname, strerror(errno));
		close(s);
		s = -1;
	    } else {
		fcntl(s, F_SETFL, O_NDELAY);
		my_tcp = s;
		sprintf(lineout, "USER %s * * :%s\n", IRCLOGIN, IRCGECOS);
		sendline();
		sprintf(lineout, "NICK :%s\n", IRCNAME);
		sendline();
#ifdef AUTOJOIN
		sprintf(lineout, AUTOJOIN);
		sendline();
#endif
	    }
	}
    }
    return s;
}
int main(argc, argv)
int argc;
char **argv;
{
    struct winsize ws;
    char hostname[64];
    int i = 0;
    printf("%s Copyright (C) 1991-1996 Nathan Laredo\n\
This is free software with ABSOLUTELY NO WARRANTY.\n\
For details please see the file COPYING.\n", RELEASE);
    if (!(tmp = (char *) getenv("IRCSERVER")))
	strcpy(hostname, DEFAULTSERVER);
    else {
	while (*tmp && *tmp != ':' && i < sizeof(hostname) - 1)
	    hostname[i++] = *(tmp++);
	hostname[i] = '\0';
	if (*tmp == ':')
	    IRCPORT = (unsigned short) atol(++tmp);
    }
    if (argc > 1) {
	for (i = 1; i < argc; i++)
	    if (argv[i][0] == '-') {
		if (argv[i][1] == 'd')
		    dumb = 1;
		else {
		    fprintf(stderr, "usage: %s %s\n", argv[0],
			    "[nick] [server] [port] [-dumb]");
		    exit(1);
		}
	    } else if (strchr(argv[i], '.'))
		sprintf(hostname, "%.63s", argv[i]);
	    else if (atol(argv[i]) > 255)	/* 80286: a port may pass 32767 */
		IRCPORT = (unsigned short) atol(argv[i]);
	    else
		setnick(argv[i]);
    }
    if (dumb) {			/* 80286: read a line only when select sees it */
	my_tty = fileno(stdin);
	setbuf(stdin, NULL);
    } else if ((my_tty = open("/dev/tty", O_RDWR, 0)) == -1)
	my_tty = fileno(stdin);
    IRCGECOS[i = 63] = 0;
#ifdef USE_GET_PEERNAME
    if (!getpeername(my_tty, IRCGECOS, &i)) { /* inetd */
	strcpy(IRCNAME, IRCGECOS);
	strcpy(IRCLOGIN, "fromident");
	setenv("TERM", "vt102", 1);
    } else {
#endif
	if ((userinfo = getpwuid(getuid())) == NULL) {
	    fprintf(stderr, "tinyirc: who are you?\n");
	    exit(1);
	}
	/* 80286: a nick in the arguments comes before IRCNICK, then the
	   login name */
	if (IRCNAME[0] == '\0') {
	    if ((tmp = (char *) getenv("IRCNICK")) == NULL)
		tmp = userinfo->pw_name;
	    setnick(tmp);
	}
	strncpy(IRCLOGIN, userinfo->pw_name, sizeof(IRCLOGIN) - 1);
	/* 80286: The name that the server shows to others is IRCNAME's, or
	   else the full name.  This system's utmp has no address in it to
	   use in its place.  A server refuses a name that is empty. */
	if ((tmp = (char *) getenv("IRCNAME")) == NULL)
	    tmp = userinfo->pw_gecos;
	strncpy(IRCGECOS, tmp, sizeof(IRCGECOS) - 1);
	if ((tmp = strchr(IRCGECOS, ','))) *tmp = '\0';
	if (IRCGECOS[0] == '\0')
	    strcpy(IRCGECOS, IRCLOGIN);
#ifdef USE_GET_PEERNAME
    }
#endif
    fprintf(stderr, "*** User is %s\n", IRCGECOS);
    printf("*** trying port %u of %s\n\n", IRCPORT, hostname);
    fflush(stdout);
    if (makeconnect(hostname) < 0)
	exit(1);
    idletimer = time(NULL);
    ptr = termcap;
    term = getenv("TERM");
    envli = getenv("LINES");
    envco = getenv("COLUMNS");
    if (term == NULL) {
	fprintf(stderr, "tinyirc: TERM not set\n");
	exit(1);
    }
    if (tgetent(bp, term) < 1) {
	fprintf(stderr, "tinyirc: no termcap entry for %s\n", term);
	exit(1);
    }
    CO = tgetnum("co");
    LI = tgetnum("li");
    if (CO - 2 < 20)
	CO = DEFAULT_COLUMNS;
    if (LI == -1)
	LI = DEFAULT_LINES;
    /* 80286: a window's size, which telnet passes on, comes before termcap */
    if (ioctl(my_tty, TIOCGWINSZ, &ws) == 0 && ws.ws_row > 0 &&
	ws.ws_col > 0) {
	CO = ws.ws_col;
	LI = ws.ws_row;
    }
    if (envli != NULL && envco != NULL) {
	/* if both LINES and COLUMNS env variables set, use them instead */
	int rows = atoi(envli), cols = atoi(envco);
	if (rows > 0 && cols > 0) {
	    CO = cols;
	    LI = rows;
	}
    }
    printf("*** Term: %s %dx%d\n\n", term, CO, LI);

    if (!dumb) {
#define tgs(x) ((char *) tgetstr(x, &ptr))
	if ((CM = tgs("cm")) == NULL)
	    CM = tgs("CM");
	if ((SO = tgs("so")) == NULL)
	    SO = "";
	if ((SE = tgs("se")) == NULL)
	    SE = "";
	if (!CM || !(CS = tgs("cs")) ||
	    !(CE = tgs("ce"))) {
	    printf("tinyirc: sorry, no termcap cm,cs,ce: dumb mode set\n");
	    dumb = 1;
	}
	if (!dumb) {
	    DC = tgs("dc");
	    if ((MD = tgs("md")) == NULL || (ME = tgs("me")) == NULL)
		MD = ME = "";
	    savetty();
	    raw();
#ifdef CURSES
	    nonl();
	    noecho();
#endif
	}
    }
    /* 80286: sh leaves SIGTSTP ignored, and could not start us again */
    nostop = signal(SIGTSTP, SIG_IGN) == SIG_IGN;
    redraw();
    signal(SIGINT, cleanup);
    signal(SIGHUP, cleanup);
    signal(SIGTERM, cleanup);
    signal(SIGSEGV, cleanup);
    signal(SIGTTIN, stopin);
    for (i = 0; i < HISTLEN; i++)
	hist[i] = (char *) calloc(512, sizeof(char));
    linein = (char *) calloc(512, sizeof(char));
    while (sok) {
	if (noinput && foreground())
	    redraw();
	FD_ZERO(&readfs);
	FD_SET(my_tcp, &readfs);
	if (!noinput && !ateof)
	    FD_SET(my_tty, &readfs);
	if (!dumb) {
	    timeout.tv_sec = noinput || esc ? 1 : 61;
	    timeout.tv_usec = 0;
	}
	i = select(FD_SETSIZE, &readfs, NULL, NULL, (dumb ? NULL : &timeout));
	if (i < 0)		/* 80286: a signal: the sets say nothing */
	    continue;
	if (i) {
	    if (FD_ISSET(my_tty, &readfs))
		userinput();
	    if (FD_ISSET(my_tcp, &readfs))
		sok = serverinput();
	    if (!wasdate)
		updatestatus();
	} else {
	    esc = 0;		/* 80286: that was the Esc key by itself */
	    updatestatus();
	}
	if (!sok && reconnect) {
	    close(my_tcp);	/* dead socket */
	    if (!dumb) {
		tputs_x(tgoto(CM, 0, LI - 3));
		putchar('\n');
	    }
	    printf("*** trying port %u of %s", IRCPORT, hostname);
	    if (dumb)
		putchar('\n');
	    fflush(stdout);
	    if (makeconnect(hostname) < 0)
		finish(1);
	    sok++;
	}
	if (!dumb)
	    tputs_x(tgoto(CM, curx % CO, LI - 1));
	fflush(stdout);
    }
    finish(0);
}
/* EOF */

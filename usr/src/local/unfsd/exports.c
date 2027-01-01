/*
 * UNFS3 exports parser and export controls
 * (C) 2003, Pascal Schmidt
 * see file LICENSE for license details
 *
 * 80286: unfs3 has a yacc grammar and a lex scanner.  This reads the same
 * format by hand, which takes a tenth of the space, and says in which line
 * an error is.  A line with an error exports nothing, and the others count.
 */

#include "config.h"

#include <ctype.h>
#include <netdb.h>
#include <sys/socket.h>

#include "nfs.h"
#include "mount.h"
#include "daemon.h"
#include "exports.h"

/*
 * 80286: each begins with what the mount protocol sends of it, so that the
 * lists are also the ones for its EXPORT request.
 */
typedef struct e_host {
    struct groupnode	node;		/* name and next host */
    int			options;
    uint32		addr;		/* in host order */
    uint32		mask;
    uint32		anonuid;
    uint32		anongid;
} e_host;

typedef struct e_item {
    struct exportnode	node;		/* name, hosts and next item */
    char		*path;		/* the name without symbolic links */
} e_item;

#define next_host(h) ((e_host *) (h)->node.gr_next)
#define next_item(i) ((e_item *) (i)->node.ex_next)

/* effective export list */
static e_item *export_list = NULL;

/* mount protocol compatible exports list */
exports exports_nfslist = NULL;

/* last looked-up anonuid and anongid */
static uint32 last_anonuid = ANON_NOTSPECIAL;
static uint32 last_anongid = ANON_NOTSPECIAL;

/* the file, the line in it, and whether there was an error */
static FILE *efile;
static int e_line;
static int e_error;

/*
 * 80286: the path of a directory without symbolic links.  There is no
 * realpath, so go there and ask.
 */
int real_path(const char *path, char *result)
{
    char buf[MAXPATHLEN];
    int res = -1;

    if (chdir(path) == 0 && getwd(buf) != NULL) {
        strcpy(result, buf);
        res = 0;
    }
    chdir("/");
    return res;
}

/*
 * 80286: memory for the lists
 */
static char *e_alloc(u_int size)
{
    char *new = calloc(1, size);

    if (!new) {
        logmsg(LOG_EMERG, "out of memory");
        daemon_exit(CRISIS);
    }
    return new;
}

static char *e_strdup(const char *str)
{
    return strcpy(e_alloc(strlen(str) + 1), str);
}

/*
 * free list of host structures
 */
static void free_hosts(e_item *item)
{
    e_host *host, *cur;

    host = (e_host *) item->node.ex_groups;
    while (host) {
        cur = host;
        host = next_host(host);
        free(cur->node.gr_name);
        free(cur);
    }
}

/*
 * free list of export items
 */
static void free_list(e_item *item)
{
    e_item *cur;

    while (item) {
        free_hosts(item);
        cur = item;
        item = next_item(item);
        free(cur->node.ex_dir);
        free(cur->path);
        free(cur);
    }
}

/*
 * 80286: say what is wrong in the current line
 */
static void e_complain(const char *what, const char *arg)
{
    logmsg(LOG_ERR, "%s: line %d: %s%s", opt_exports, e_line, what, arg);
    e_error = TRUE;
}

/*
 * 80286: the next character.  A newline after a backslash does not count.
 */
static int e_getc(void)
{
    int c;

    while ((c = getc(efile)) == '\\') {
        if ((c = getc(efile)) != '\n') {
            ungetc(c, efile);
            return '\\';
        }
        e_line++;
    }
    return c;
}

static int is_blank(int c)
{
    return c == ' ' || c == '\t' || c == '\r';
}

/*
 * 80286: read up to one of the characters in stop, or the end of the line,
 * and return it.  Returns 0 if the word does not fit.
 */
static int e_word(int c, char *word, int size, const char *stop)
{
    while (c != EOF && c != '\n' && strchr(stop, c) == NULL) {
        if (--size == 0)
            return 0;
        *word++ = c;
        c = e_getc();
    }
    *word = 0;
    return c;
}

/*
 * 80286: a user or group id, which must be one that a file can have
 */
static void get_id(const char *val, uint32 *id)
{
    char *end;
    uint32 num;

    num = strtoul(val, &end, 10);
    if (*val == 0 || *end != 0 || num > 65534L)
        e_complain("bad id: ", val);
    else
        *id = num;
}

/*
 * add an option to the current host
 */
static void add_option(e_host *host, char *opt)
{
    if (strcmp(opt,"no_root_squash") == 0)
        host->options |= OPT_NO_ROOT_SQUASH;
    else if (strcmp(opt,"root_squash") == 0)
        host->options &= ~OPT_NO_ROOT_SQUASH;
    else if (strcmp(opt,"all_squash") == 0)
        host->options |= OPT_ALL_SQUASH;
    else if (strcmp(opt,"no_all_squash") == 0)
        host->options &= ~OPT_ALL_SQUASH;
    else if (strcmp(opt,"rw") == 0)
        host->options |= OPT_RW;
    else if (strcmp(opt,"ro") == 0)
        host->options &= ~OPT_RW;
    else if (strcmp(opt,"insecure") == 0)
        host->options |= OPT_INSECURE;
    else if (strcmp(opt,"secure") == 0)
        host->options &= ~OPT_INSECURE;
    else if (strncmp(opt,"anonuid=", 8) == 0)
        get_id(opt + 8, &host->anonuid);
    else if (strncmp(opt,"anongid=", 8) == 0)
        get_id(opt + 8, &host->anongid);
    else
        logmsg(LOG_WARNING, "%s: line %d: option ignored: %s", opt_exports,
               e_line, opt);
}

/*
 * 80286: an IP address in its four parts.  inet_addr also takes fewer, and
 * parts that are too large, and makes another address of them.
 */
static int get_addr(const char *str, uint32 *addr)
{
    uint32 val = 0;
    u_int part;
    int i;

    for (i = 0; i < 4; i++) {
        if (i > 0 && *str++ != '.')
            return FALSE;
        if (!isdigit(*str))
            return FALSE;
        part = 0;
        do
            part = part * 10 + *str++ - '0';
        while (isdigit(*str) && part < 256);
        if (part > 255)
            return FALSE;
        val = (val << 8) | part;
    }
    *addr = val;
    return *str == 0;
}

/*
 * compute network mask, from the mask or the number of ones in it
 */
static int get_mask(const char *str, uint32 *mask)
{
    char *end;
    u_long bits;

    if (get_addr(str, mask))
        return (~*mask & (~*mask + 1)) == 0;	/* the ones come first */
    bits = strtoul(str, &end, 10);
    if (!isdigit(*str) || *end != 0 || bits > 32)
        return FALSE;
    *mask = bits == 0 ? 0 : 0xffffffffL << (32 - (int) bits);
    return TRUE;
}

/*
 * 80286: fill current host's address, given the name of a host, an IP
 * address, or a network with the number of bits or the mask after a slash.
 * No name, or a star as on Linux, is every host.
 */
static int set_address(e_host *host, char *name)
{
    struct hostent *ent;
    char *pos;
    uint32 addr;
    int ok;

    host->addr = host->mask = 0;
    if (*name == 0 || strcmp(name, "*") == 0)
        return TRUE;

    for (pos = name; isdigit(*pos) || *pos == '.'; pos++)
        ;
    if (*pos == 0 || *pos == '/') {
        host->mask = 0xffffffffL;
        if (*pos == '/') {
            *pos = 0;
            ok = get_addr(name, &host->addr) && get_mask(pos + 1, &host->mask);
            *pos = '/';
        } else
            ok = get_addr(name, &host->addr);
        if (!ok)
            e_complain("bad address: ", name);
        host->addr &= host->mask;
        return ok;
    }

    ent = gethostbyname(name);
    if (ent == NULL || ent->h_addrtype != AF_INET) {
        e_complain("unknown host: ", name);
        return FALSE;
    }
    memcpy(&addr, ent->h_addr, sizeof(addr));
    host->addr = ntohl(addr);
    host->mask = 0xffffffffL;
    return TRUE;
}

/*
 * 80286: read the hosts of an item.  Returns the character after them, or 0
 * for an error.
 */
static int get_hosts(int c, e_item *item)
{
    char word[MNTNAMLEN + 1];
    e_host *host;
    groups *last = &item->node.ex_groups;
    int known, any = FALSE;

    for (;;) {
        while (is_blank(c))
            c = e_getc();
        if ((c == EOF || c == '\n' || c == '#') && any)
            return c;
        any = TRUE;

        host = (e_host *) e_alloc(sizeof(e_host));
        host->anonuid = host->anongid = ANON_NOTSPECIAL;
        host->node.gr_name = e_strdup("");

        /* if no hosts listed, list default host */
        if (c == EOF || c == '\n' || c == '#') {
            *last = &host->node;
            return c;
        }

        c = e_word(c, word, sizeof(word), " \t\r(),#");
        if (c == 0 || c == ')' || c == ',') {
            e_complain(c == 0 ? "name too long" : "syntax error", "");
            free(host->node.gr_name);
            free(host);
            return 0;
        }
        known = set_address(host, word);
        free(host->node.gr_name);
        host->node.gr_name = e_strdup(*word ? word : "*");

        if (c == '(')
            do {
                do
                    c = e_getc();
                while (is_blank(c));
                c = e_word(c, word, sizeof(word), " \t\r(),#");
                while (is_blank(c))
                    c = e_getc();
                if (c != ',' && c != ')') {
                    e_complain("no ) after options", "");
                    ungetc(c, efile);
                    free(host->node.gr_name);
                    free(host);
                    return 0;
                }
                if (*word)
                    add_option(host, word);
                if (c == ')')
                    c = e_getc();
                else
                    c = '(';
            } while (c == '(');

        /* 80286: a host that is not known gets nothing, and the item is then
           not one without hosts, which everybody may mount */
        if (known) {
            *last = &host->node;
            last = &host->node.gr_next;
        } else {
            free(host->node.gr_name);
            free(host);
        }
    }
}

/*
 * 80286: read one line, and return the item in it, if any
 */
static e_item *get_item(void)
{
    char path[MAXPATHLEN], real[MAXPATHLEN];
    e_item *item = NULL;
    int c;

    do
        c = e_getc();
    while (is_blank(c));

    if (c != EOF && c != '\n' && c != '#') {
        if (c == '"') {
            c = e_word(e_getc(), path, sizeof(path), "\"");
            if (c == '"')
                c = e_getc();
            else
                c = 0;
        } else
            c = e_word(c, path, sizeof(path), " \t\r");

        if (c == 0)
            e_complain("bad path", "");
        else if (path[0] != '/') {
            e_complain("not an absolute path: ", path);
            c = 0;
        } else {
            item = (e_item *) e_alloc(sizeof(e_item));
            item->node.ex_dir = e_strdup(path);
            c = get_hosts(c, item);
            if (c != 0 && real_path(path, real) == -1)
                e_complain("not a directory: ", path);
            else if (c != 0 && item->node.ex_groups != NULL)
                item->path = e_strdup(real);
            if (item->path == NULL) {
                free_list(item);
                item = NULL;
            }
        }
        if (c == 0)
            c = ' ';
    }

    while (c != '\n' && c != EOF)
        c = e_getc();
    if (c == '\n')
        e_line++;
    return item;
}

/*
 * parse an exports file
 *
 * 80286: returns FALSE if there was an error, but the lines without one are
 * in effect
 */
int exports_parse(void)
{
    e_item *list = NULL, *item, **last = &list;

    e_error = FALSE;
    e_line = 1;
    efile = fopen(opt_exports, "r");
    if (!efile) {
        logmsg(LOG_ERR, "%s: %m", opt_exports);
        e_error = TRUE;
    } else {
        while (!feof(efile))
            if ((item = get_item()) != NULL) {
                *last = item;
                last = (e_item **) &item->node.ex_next;
            }
        fclose(efile);
    }
    endhostent();

    free_list(export_list);
    export_list = list;
    exports_nfslist = (exports) list;
    /* it was in the old list */
    export_path = NULL;
    return !e_error;
}

/*
 * find a given host inside a host list, return options
 */
static e_host* find_host(uint32 remote, e_item *item)
{
    e_host *host;

    for (host = (e_host *) item->node.ex_groups; host; host = next_host(host))
        if ((remote & host->mask) == host->addr)
            return host;
    return NULL;
}

/* options cache */
int exports_opts = -1;
const char *export_path = NULL;

/* 80286: whether the last answer was no only because of the client's port */
int export_bad_port = FALSE;

/*
 * given a path, return client's effective options
 */
int exports_options(const char *path, struct svc_req *rqstp)
{
    e_item *list;
    e_host *host;
    uint32 remote;
    u_int len, last_len = 0;

    exports_opts = -1;
    export_path = NULL;
    export_bad_port = FALSE;
    last_anonuid = ANON_NOTSPECIAL;
    last_anongid = ANON_NOTSPECIAL;

    remote = get_remote(rqstp);

    for (list = export_list; list; list = next_item(list)) {
        /* longest matching prefix wins */
        len = strlen(list->path);
        if (len <= last_len || strncmp(path, list->path, len) != 0)
            continue;
        /* 80286: /home is not a prefix of /home2 */
        if (path[len] != 0 && path[len] != '/' && len != 1)
            continue;
        host = find_host(remote, list);
        if (host) {
            exports_opts = host->options;
            export_path = list->path;
            last_len = len;
            last_anonuid = host->anonuid;
            last_anongid = host->anongid;
        }
    }

    /*
     * 80286: only root on the client can use a port below 1024.  Without
     * this check, any user there can send requests in anyone's name, so it
     * is made for every request and not only for a mount.
     */
    if (exports_opts != -1 && !(exports_opts & OPT_INSECURE) &&
        get_port(rqstp) >= IPPORT_RESERVED) {
        exports_opts = -1;
        export_bad_port = TRUE;
    }
    return exports_opts;
}

/*
 * check whether export options of a path match with last set of options
 */
nfsstat3 exports_compat(const char *path, struct svc_req *rqstp)
{
    int prev;
    uint32 prev_anonuid, prev_anongid;

    prev = exports_opts;
    prev_anonuid = last_anonuid;
    prev_anongid = last_anongid;

    if (exports_options(path, rqstp) == prev &&
        last_anonuid == prev_anonuid &&
        last_anongid == prev_anongid)
        return NFS3_OK;
    else if (exports_opts == -1)
        return NFS3ERR_ACCES;
    else
        return NFS3ERR_XDEV;
}

/*
 * check whether options indicate rw mount
 */
nfsstat3 exports_rw(void)
{
    if (exports_opts != -1 && (exports_opts & OPT_RW))
        return NFS3_OK;
    else
        return NFS3ERR_ROFS;
}

/*
 * returns the last looked-up anonuid for a mount (ANON_NOTSPECIAL means no
 * special one is set)
 */
uint32 exports_anonuid(void)
{
    return last_anonuid;
}

/*
 * returns the last looked-up anongid for a mount (ANON_NOTSPECIAL means no
 * special one is set)
 */
uint32 exports_anongid(void)
{
    return last_anongid;
}

/*
 * wget, as it is run: it runs wget 1.6 (WGET, /usr/local/lib/wget/wget)
 * with the same arguments.  wget 1.6 has no https, so when a proxy is
 * set, an argument that is an https URL is passed as the same URL with
 * http, for the proxy to fetch over https.  A proxy is set by
 * http_proxy in the environment or in a wgetrc (/etc/wgetrc, then
 * WGETRC or ~/.wgetrc), unless one of them, or -Y off, turns it off.
 * Without a proxy, the arguments are passed unchanged.
 */
#include <sys/types.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifndef WGET
#define WGET	"/usr/local/lib/wget/wget"
#endif
#define SYSRC	"/etc/wgetrc"

static int	proxy;		/* an http_proxy is set */
static int	useproxy = 1;	/* use_proxy, -Y */

/* wgetrc's names: case and '_' and '-' do not matter */
static int
named(const char *s, const char *e, const char *name)
{
	for (; s < e; s++) {
		if (*s == '_' || *s == '-')
			continue;
		if (tolower(*s) != *name++)
			return 0;
	}
	return *name == '\0';
}

/* what wget takes as off */
static int
off(const char *v)
{
	return !strcmp(v, "off") || !strcmp(v, "no") || !strcmp(v, "0");
}

/* one wgetrc's http_proxy and use_proxy lines, as wget reads them */
static void
readrc(const char *file)
{
	FILE *f;
	char line[256], *s, *e, *v, *t;

	if ((f = fopen(file, "r")) == NULL)
		return;
	while (fgets(line, sizeof(line), f) != NULL) {
		for (s = line; isspace(*s); s++)
			;
		if (*s == '#' || (v = strchr(s, '=')) == NULL)
			continue;
		for (e = v; e > s && isspace(e[-1]); e--)
			;
		for (v++; isspace(*v); v++)
			;
		for (t = v + strlen(v); t > v && isspace(t[-1]); t--)
			;
		*t = '\0';
		if (named(s, e, "httpproxy"))
			proxy = *v != '\0';
		else if (named(s, e, "useproxy"))
			useproxy = !off(v);
	}
	fclose(f);
}

/* an https URL as the same URL with http, without a port of 443 */
static char *
plain(const char *url)
{
	const char *host = url + 8, *end;
	char *p;

	end = host + strcspn(host, "/");
	p = malloc(strlen(url));
	if (p == NULL)
		return (char *)url;
	strcpy(p, "http://");
	if (end - host > 4 && !strncmp(end - 4, ":443", 4)) {
		strncat(p, host, end - host - 4);
		strcat(p, end);
	} else
		strcat(p, host);
	return p;
}

int
main(int argc, char **argv)
{
	char *s, *home, path[256];
	int i;

	if ((s = getenv("http_proxy")) != NULL && *s != '\0')
		proxy = 1;
	readrc(SYSRC);
	if ((s = getenv("WGETRC")) != NULL)
		readrc(s);
	else if ((home = getenv("HOME")) != NULL &&
	    strlen(home) < sizeof(path) - 8) {
		strcpy(path, home);
		strcat(path, "/.wgetrc");
		readrc(path);
	}
	for (i = 1; i < argc; i++)
		if (!strcmp(argv[i], "-Yoff") || !strcmp(argv[i], "--proxy=off") ||
		    (!strcmp(argv[i], "-Y") && i + 1 < argc && off(argv[i + 1])))
			useproxy = 0;
	if (proxy && useproxy)
		for (i = 1; i < argc; i++)
			if (!strncasecmp(argv[i], "https://", 8))
				argv[i] = plain(argv[i]);
	execv(WGET, argv);
	perror(WGET);
	return 1;
}

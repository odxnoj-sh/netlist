#include "talk.h"

char reply[REPLY + 1];
long replied;
static char key[24], request[2 * ADDRESS];
static int asks, answers;

static long add(char *to, const char *s)
{
	memcpy(to, s, strlen(s) + 1);
	return strlen(s);
}

char lower(char c)
{
	return c >= 'A' && c <= 'Z' ? c + 'a' - 'A' : c;
}

int starts(const char *s, const char *with)
{
	while (*with && lower(*s) == *with)
		s++, with++;
	return !*with;
}

char *site_read(char *address, struct site *site)
{
	long n = 0;
	char *path;

	memset(site, 0, sizeof *site);
	while (*address == ' ')
		address++;
	if (starts(address, "https://"))
		return "https is not supported";
	site->gopher = starts(address, "gopher://");
	site->port = site->gopher ? 70 : 80;
	address += site->gopher ? 9 : starts(address, "http://") ? 7 : 0;
	while (*address > ' ' && !member(*address, "/:?#") && n < (long)sizeof site->host - 1)
		site->host[n++] = *address++;
	if (*address == ':') {
		address++;
		site->port = parse(&address);
	}
	if (!n || (*address && !member(*address, "/?# \n")) || strlen(address) >= ADDRESS - 1)
		return "bad address";
	path = site->path;
	if (site->gopher) {
		address += *address == '/';
		site->kind = *address > ' ' ? *address++ : '1';
	} else if (*address != '/') {
		*path++ = '/';
	}
	for (; *address && *address != '\n' && *address != '#' && path < site->path + ADDRESS - 4; address++)
		if (*address != ' ' || site->gopher)
			*path++ = site->kind == '7' && *address == '?' ? '\t' : *address;
		else if (address[1] > ' ')
			path += add(path, "%20");
	return 0;
}

void site_join(struct site *site, char *to, const char *from)
{
	char number[24];
	long n = 0, floor;
	const char *path = site->path, *end, *colon = from;

	while (*colon && !member(*colon, ":/?#"))
		colon++;
	if (*colon == ':' || !*site->host) {
		memcpy(to, from, strlen(from) + 1);
		return;
	}
	if (starts(from, "//")) {
		memcpy(to, "http:", 5);
		memcpy(to + 5, from, strlen(from) + 1);
		return;
	}
	memcpy(to, "http://", 7);
	memcpy(to + 7, site->host, strlen(site->host));
	n = 7 + strlen(site->host);
	if (site->port != 80) {
		char *s = decimal(number + sizeof number, site->port);

		to[n++] = ':';
		memcpy(to + n, s, strlen(s));
		n += strlen(s);
	}
	floor = n;
	if (*from != '/') {
		for (end = path; *end && *end != '?'; end++)
			;
		while (*from != '?' && *from && end > path && end[-1] != '/')
			end--;
		memcpy(to + n, path, end - path);
		n += end - path;
	}
	while (*from && n < ADDRESS - 1) {
		if (to[n - 1] == '/' && (starts(from, "./") || !strcmp(from, "."))) {
			from += 1 + (from[1] == '/');
		} else if (to[n - 1] == '/' && (starts(from, "../") || !strcmp(from, ".."))) {
			from += 2 + (from[2] == '/');
			for (n -= n > floor + 1; n > floor + 1 && to[n - 1] != '/'; n--)
				;
		} else {
			do
				to[n++] = *from++;
			while (*from && to[n - 1] != '/' && n < ADDRESS - 1);
		}
	}
	to[n] = 0;
}

int talk_start(struct site *site)
{
	char number[24];
	u32 low, high;
	long n;

	asks = wire("net.ask", OUT | TEXT | EVENT | GLOBAL);
	answers = wire("net.answer", IN | TEXT | EVENT | GLOBAL);
	if (answers < 0)
		return 0;
	__asm__ volatile("rdtsc" : "=a"(low), "=d"(high));
	add(key, decimal(number + sizeof number, (long)((u64)high << 32 | low)));
	replied = 0;
	n = add(request, key);
	n += add(request + n, " ");
	n += add(request + n, site->host);
	n += add(request + n, " ");
	n += add(request + n, decimal(number + sizeof number, site->port));
	n += add(request + n, "\n");
	if (site->gopher) {
		n += add(request + n, site->path);
		n += add(request + n, "\r\n");
	} else {
		n += add(request + n, "GET ");
		n += add(request + n, site->path);
		n += add(request + n, " HTTP/1.0\r\nHost: ");
		n += add(request + n, site->host);
		n += add(request + n, "\r\nUser-Agent: fetch/1.0\r\nAccept: text/html, text/plain, */*\r\n\r\n");
	}
	put(asks, request, n);
	return 1;
}

static void tell(char *what)
{
	long n = add(request, key);

	n += add(request + n, " ");
	n += add(request + n, what);
	put(asks, request, n);
}

void talk_stop(void)
{
	if (*key)
		tell("stop");
	*key = 0;
}

int talk_hear(int ticked, char **why)
{
	static char piece[LONGEST + 1];
	char *at = piece + strlen(key), *data;
	long n;

	if (ticked != answers || !*key)
		return HEARING;
	n = read(answers, piece, LONGEST);
	piece[n] = 0;
	if (!starts(piece, key) || *at++ != ' ')
		return HEARING;
	data = at;
	while (*data && *data++ != '\n')
		;
	n -= data - piece;
	if (starts(at, "end")) {
		*key = 0;
		*why = data;
		return *data && !replied ? LOST : HEARD;
	}
	if (n > REPLY - replied) {
		talk_stop();
		*why = "";
		return HEARD;
	}
	memcpy(reply + replied, data, n);
	replied += n;
	reply[replied] = 0;
	tell("more");
	return HEARING;
}

char *talk_body(void)
{
	if (!starts(reply, "http/"))
		return reply;
	for (char *at = reply; at < reply + replied; at++)
		if (*at == '\n' && (at[1] == '\n' || starts(at + 1, "\r\n")))
			return at + (at[1] == '\n' ? 2 : 3);
	return reply + replied;
}

char *talk_field(char *name, char *to, long room)
{
	char *end = talk_body();

	*to = 0;
	for (char *at = reply; at < end; at++) {
		long n = 0;

		while (name[n] && lower(at[n + 1]) == name[n])
			n++;
		if (*at != '\n' || name[n] || at[n + 1] != ':')
			continue;
		for (at += n + 2; *at == ' '; at++)
			;
		for (n = 0; *at > ' ' && n < room - 1; n++)
			to[n] = *at++;
		to[n] = 0;
		return to;
	}
	return to;
}

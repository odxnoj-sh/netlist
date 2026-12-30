#include "net.h"

enum { MOST = 1000, CLOSED_COLUMNS = 80, CLOSED_ROWS = 25, WHEEL = 3, RIGHT = 2, SIDE = 13 };

long read(int wire, void *to, long n)
{
	long length = 0, more;

	while ((more = get(wire, (u8 *)to + length, n - length)) > 0)
		length += more;
	return length;
}

char *mine(char *message, char *me)
{
	u64 n = strlen(me);

	return !memcmp(message, me, n) && message[n] == '\n' ? message + n + 1 : 0;
}

long title(char *to, char *me)
{
	u64 n = strlen(me);

	memcpy(to, me, n);
	to[n] = '\n';
	return n + 1;
}

int listed(char *name, char *names)
{
	u64 n = strlen(name);

	for (char *at = names; *at; at++)
		if ((at == names || at[-1] == ' ') && !memcmp(at, name, n) && (u8)at[n] <= ' ')
			return 1;
	return 0;
}

long scrolled(char *typed, long top, long lines, long rows)
{
	int key = typed && typed[0] == '\033' && typed[1] ? typed[2] : 0;

	switch (key) {
	case 'A': top--; break;
	case 'B': top++; break;
	case 'S': top += WHEEL; break;
	case 'T': top -= WHEEL; break;
	case '5': top -= rows - 1; break;
	case '6': top += rows - 1; break;
	case 'H': top = 0; break;
	case 'F': top = lines; break;
	}
	top = top > lines - rows ? lines - rows : top;
	return top < 0 ? 0 : top;
}

void visit(int wire, char *clicked)
{
	if (parse(&clicked) != RIGHT)
		return;
	while (*clicked && *clicked++ != '\n')
		;
	put(wire, clicked, strlen(clicked));
}

int holds(char *text, long length, char *what)
{
	long n = strlen(what);

	for (long i = 0; i + n <= length; i++)
		if (!memcmp(text + i, what, n))
			return 1;
	return 0;
}

int is_code(char *text, long length)
{
	return holds(text, length, "{") && (holds(text, length, "main(") || holds(text, length, "main ("));
}

long days(long year, long month, long day)
{
	year -= month < 3;
	month += month < 3 ? 9 : -3;
	return year * 365 + year / 4 - year / 100 + year / 400 + (month * 153 + 2) / 5 + day - 719469;
}

static long next(char **at)
{
	long n = parse(at);

	*at += **at != 0;
	return n < 1 ? 1 : n < MOST ? n : MOST;
}

static char *find_place(int windows, char *me, char *text)
{
	u64 n = strlen(me);
	char *at = text;

	text[read(windows, text, PAGE - 1)] = 0;
	while (*at && (memcmp(at, me, n) || at[n] != ' ')) {
		while (*at && *at != '\n')
			at++;
		at += *at == '\n';
	}
	return *at ? at + n : 0;
}

int place(int windows, char *me, long *columns, long *rows)
{
	char text[PAGE], *at = find_place(windows, me, text);
	long wide = at ? next(&at) : CLOSED_COLUMNS, high = at ? next(&at) : CLOSED_ROWS;
	int changed = *columns != wide || *rows != high;
	*columns = wide;
	*rows = high;
	return changed;
}

int corner(int windows, char *me, long *x, long *y)
{
	char text[PAGE], *at = find_place(windows, me, text);

	if (!at)
		return 0;
	next(&at);
	next(&at);
	*x = parse(&at) + SIDE;
	at++;
	*y = parse(&at) + SIDE;
	return 1;
}

int canvas(char *me, char *view, long *n)
{
	static const char ending[] = ".picture";
	char name[NAME];
	long length = strlen(me);

	length = length < NAME - (long)sizeof ending ? length : NAME - (long)sizeof ending;
	memcpy(name, me, length);
	memcpy(name + length, ending, sizeof ending);
	length += sizeof ending - 1;
	view[(*n)++] = PICTURE;
	memcpy(view + *n, name, length);
	*n += length;
	view[(*n)++] = '\n';
	return wire(name, OUT | TEXT | LEVEL);
}

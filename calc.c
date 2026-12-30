#include "net.h"

enum { SCALE = 10000, DEEP = 20, REACH = 200 };

static char text[LONGEST + 1], out[LONGEST + PAGE];
static char *at;
static long total, written;
static int bad, deep, totals;

static int is_digit(char c)
{
	return c >= '0' && c <= '9';
}

static long number(void)
{
	long n = 0;

	for (; is_digit(*at); at++)
		n = n * 10 + (*at - '0') * SCALE;
	if (*at == '.')
		for (long unit = SCALE / 10; is_digit(*++at); unit /= 10)
			n += (*at - '0') * unit;
	return n;
}

static long sum(void);

static long value(void)
{
	long n = 0;

	while (*at == ' ' || *at == '\t')
		at++;
	if (++deep > DEEP) {
		bad = 1;
	} else if (*at == '(') {
		at++;
		n = sum();
		bad |= *at++ != ')';
	} else if (*at == '-') {
		at++;
		n = -value();
	} else if (is_digit(*at)) {
		n = number();
	} else if (!memcmp(at, "total", 5)) {
		at += 5;
		n = total;
		totals = 1;
	} else {
		bad = 1;
	}
	deep--;
	while (!bad && (*at == ' ' || *at == '\t'))
		at++;
	return n;
}

static long divided(long n, long by)
{
	n *= SCALE;
	return (n + ((n < 0) == (by < 0) ? by : -by) / 2) / by;
}

static long product(void)
{
	long n = value(), by;

	while (!bad && (*at == '*' || *at == '/')) {
		int times = *at++ == '*';

		by = value();
		bad |= !times && !by;
		if (!bad)
			n = times ? n / SCALE * by + n % SCALE * by / SCALE : divided(n, by);
	}
	return n;
}

static long sum(void)
{
	long n = product();

	while (!bad && (*at == '+' || *at == '-'))
		n += *at++ == '+' ? product() : -product();
	return n;
}

static int works(char *from, char *end, long *result)
{
	at = from;
	bad = deep = totals = 0;
	*result = sum();
	return !bad && at == end;
}

static int solve(char *line, char *end, long *result)
{
	char *from = end - line > REACH ? end - REACH : line;

	for (; from < end; from++)
		if ((from == line || from[-1] == ' ' || from[-1] == '\t') && works(from, end, result))
			return 1;
	return 0;
}

static long last_number(char *line, char *end)
{
	long n;

	while (end > line && !is_digit(end[-1]))
		end--;
	while (end > line && (is_digit(end[-1]) || end[-1] == '.'))
		end--;
	at = end;
	n = number();
	return end > line && end[-1] == '-' && (end - 1 == line || end[-2] == ' ') ? -n : n;
}

static void add(const char *s, long n)
{
	n = n < LONGEST - written ? n : LONGEST - written;
	memcpy(out + written, s, n);
	written += n;
}

static void add_number(long n)
{
	char digits[24], *s = decimal(digits + sizeof digits, n);

	add(s, strlen(s));
}

static void add_value(long n)
{
	long size = n < 0 ? -n : n, part = size % SCALE;

	if (n < 0)
		add("-", 1);
	add_number(size / SCALE);
	if (part)
		add(".", 1);
	for (long unit = SCALE / 10; part; unit /= 10) {
		add_number(part / unit);
		part %= unit;
	}
}

static void calculate(int alone)
{
	long line = 1, result;
	char *from = text, *end, *last;

	total = written = 0;
	for (; *from; from = end + (*end != 0), line++) {
		int asks, solved;

		for (end = from; *end && *end != '\n'; end++)
			;
		for (last = end; last > from && last[-1] == ' '; last--)
			;
		asks = last > from && last[-1] == '=';
		solved = asks ? solve(from, last - 1, &result) : alone && works(from, last, &result);
		if (alone && (asks || !solved))
			add(from, last - from);
		if (alone && asks && solved)
			add(" ", 1);
		if (!alone && solved) {
			add_number(line);
			add(": ", 2);
		}
		if (solved)
			add_value(result);
		if (alone ? *end : solved)
			add("\n", 1);
		totals &= solved;
		if (last == from)
			total = 0;
		else if (!totals)
			total += solved ? result : last_number(from, last);
	}
}

int main(char *me)
{
	int in = wire("text", IN | TEXT | LEVEL);
	int results = wire("results", OUT | TEXT | LEVEL);

	for (;; wait()) {
		long n = read(in, text, LONGEST);

		text[n] = written = 0;
		if (!is_code(text, n))
			calculate(!*me);
		put(results, out, written);
	}
}

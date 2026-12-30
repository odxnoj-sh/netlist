#include "page.h"

enum { ALL = 1, COPY = 3, PASTE = 22, CANCEL = 24, ESCAPE = 27, WHEEL = 3, STOP = 8 };

static u8 input[LONGEST + 1];
static long at = -1;
static int shell, dragging, away;
static char *me;

static long last(void)
{
	return length - (at < 0 && text[length - 1] == '\n');
}

static long last_top(void)
{
	return skip(row_of(last()), 1 - rows);
}

static void add(u8 c)
{
	long old = c < REST || c >= LEAD ? after(at) - at : 0;

	if (c == '\b') {
		at = at > start_of(at) ? before(at) : at;
	} else if (c == '\f') {
		length = at = spot = mark = top = 0;
	} else if (c == '\t') {
		do
			add(' ');
		while ((at - start_of(at)) % STOP);
	} else if (c == '\n') {
		at = length;
		text[length++] = c;
		at++;
	} else if (c >= ' ') {
		memmove(text + at + 1, text + at + old, length - at - old);
		length += 1 - old;
		text[at++] = c;
	}
}

static long kept(long at, long gone)
{
	return at > gone ? at - gone : 0;
}

static void drop_old(void)
{
	const long gone = LONGEST / 2;

	memmove(text, text + gone, length - gone);
	length -= gone;
	at -= gone;
	spot = kept(spot, gone);
	mark = kept(mark, gone);
	top = kept(top, gone);
}

static void append(int in)
{
	long n = read(in, input, LONGEST);

	for (long i = 0; i < n; i++) {
		if (length > LONGEST - STOP)
			drop_old();
		add(input[i]);
	}
}

static long least(long a, long b)
{
	return a < b ? a : b;
}

static void load(int in)
{
	length = read(in, text, LONGEST);
	if (!length) {
		text[0] = DIM;
		length = title((char *)text + 1, me);
	}
	spot = least(spot, length);
	mark = least(mark, length);
	top = least(top, length);
}

static void copy(void)
{
	long n = 0, solid = 0;

	for (long i = low(); i < high(); i++) {
		if (text[i] == DIM)
			continue;
		n = text[i] == '\n' ? solid : n;
		input[n++] = text[i];
		solid = text[i] == ' ' ? solid : n;
	}
	put(wire("copied", OUT | TEXT | LEVEL | KEPT), input, solid);
	mark = spot;
}

static void send(u8 *bytes, long n)
{
	if (at >= 0 && shell)
		put(shell, bytes, n);
	away = 0;
}

static void paste(void)
{
	long n = read(wire("copied", IN | TEXT | LEVEL), input, LONGEST), kept = 0;

	for (long i = 0; i < n; i++)
		if (input[i] >= ' ' || input[i] == '\n' || input[i] == '\t')
			input[kept++] = input[i] == '\t' ? ' ' : input[i];
	send(input, kept);
}

static void run(long at)
{
	int picked = spot != mark && at >= low() && at <= high();
	long from = picked ? low() : start_of(at), to = picked ? high() : end_of(at);

	from += to - from > 1 && !memcmp(text + from, "> ", 2) ? 2 : 0;
	input[0] = CANCEL;
	memcpy(input + 1, text + from, to - from);
	input[to - from + 1] = '\n';
	send(input, to - from + 2);
}

static long turned(char *typed)
{
	int key = *typed == ESCAPE && typed[1] ? typed[2] : 0;

	switch (key) {
	case 'S': return WHEEL;
	case 'T': return -WHEEL;
	case '5': return 1 - rows;
	case '6': return rows - 1;
	case 'A': return shell ? 0 : -1;
	case 'B': return shell ? 0 : 1;
	case 'H': return shell ? 0 : -LONGEST;
	case 'F': return shell ? 0 : LONGEST;
	}
	return 0;
}

static void type(char *typed)
{
	long by = turned(typed);

	if (by) {
		top = skip(top, by);
		away = top < last_top();
	} else if (*typed == ALL) {
		mark = 0;
		spot = length;
	} else if (*typed == COPY && spot != mark) {
		copy();
	} else {
		mark = spot;
		if (*typed == PASTE)
			paste();
		else if (*typed != ESCAPE || typed[1])
			send((u8 *)typed, strlen(typed));
	}
}

static void point(char *typed)
{
	long pressed = parse(&typed), column = parse(&typed), row = parse(&typed), now = parse(&typed), to;

	dragging = dragging && !pressed && now & LEFT;
	if (dragging) {
		top = skip(top, row < 0 ? -1 : row >= rows);
		away = top < last_top();
	}
	to = at_column(skip(top, row < 0 ? 0 : least(row, rows - 1)), column);
	if (dragging) {
		spot = to;
	} else if (pressed & LEFT) {
		int level = press(to);

		dragging = !level;
		if (level == LINE && shell && mark - spot > 1 && !memcmp(text + spot, "> ", 2))
			spot += 2;
	} else if (pressed & MIDDLE) {
		run(to);
	}
}

static void draw(int to)
{
	long end = last_top(), next;

	top = shell && !away ? end : least(row_of(top), end);
	shown = title((char *)view, me);
	for (long from = top, i = 0; i < rows && from <= last(); from = next, i++) {
		next = next_row(from);
		draw_row(from, next, shell ? at : -1);
		emit('\n');
	}
	put(to, view, shown);
}

static int open_log(char *name)
{
	int in = wire(name, IN | TEXT | EVENT);

	at = in < 0 ? -1 : 0;
	return in;
}

int main(char *name)
{
	int console = !strcmp(name, "console"), in = console ? open_log("print") : wire(name, IN | TEXT | LEVEL);
	int keys, click, windows, window, word;

	me = name;
	in = in < 0 ? open_log(me) : in;
	keys = wire("keys", IN | TEXT | EVENT);
	click = wire("click", IN | TEXT | EVENT);
	windows = wire("windows", IN | TEXT | LEVEL);
	window = wire("view", OUT | TEXT | EVENT);
	word = wire("visit", OUT | TEXT | EVENT);
	shell = console ? wire("typed", OUT | TEXT | EVENT) : 0;
	for (int ticked = in;; ticked = wait()) {
		static long wide;
		static char message[PAGE];
		int resized = place(windows, me, &wide, &rows);
		char *typed = 0;

		columns = strcmp(me, "wires") ? wide + !shell : LONGEST;
		if (ticked == in && at >= 0)
			append(in);
		else if (ticked == in)
			load(in);
		if (ticked == keys || ticked == click) {
			message[read(ticked, message, sizeof message - 1)] = 0;
			typed = mine(message, me);
		}
		if (typed && ticked == keys)
			type(typed);
		if (typed && ticked == click) {
			visit(word, typed);
			point(typed);
		}
		if (resized || typed || ticked == in)
			draw(window);
	}
}

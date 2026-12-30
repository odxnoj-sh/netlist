#include "net.h"

static char pattern[LONGEST + 1], text[LONGEST + 1], found[LONGEST], view[LONGEST], input[PAGE];
static long sought, kept, hits, shown, top, columns, rows;
static int lines[LONGEST / 2];

static int matches(char *line, char *end)
{
	for (; line + sought <= end; line++)
		if (!memcmp(line, pattern, sought))
			return 1;
	return 0;
}

static void look(long length)
{
	int number = 1;

	kept = hits = 0;
	for (char *line = text, *end; line < text + length; line = end + 1, number++) {
		for (end = line; end < text + length && *end != '\n'; end++)
			;
		if (sought && matches(line, end) && kept + (end - line) < LONGEST) {
			memcpy(found + kept, line, end - line);
			kept += end - line;
			found[kept++] = '\n';
			lines[hits++] = number;
		}
	}
}

static void type(char *typed)
{
	for (; *typed && *typed != '\033'; typed++)
		if (*typed == '\b')
			sought -= sought > 0;
		else if ((u8)*typed >= ' ' && sought < NAME)
			pattern[sought++] = *typed;
}

static void press(int go, char *at)
{
	long pressed = parse(&at), hit, line;

	parse(&at);
	hit = top + parse(&at) - 1;
	if (!pressed || hit < top || hit >= hits)
		return;
	line = lines[hit];
	put(go, &line, sizeof line);
}

static void add(const char *s, long n)
{
	n = n < LONGEST - shown ? n : LONGEST - shown;
	memcpy(view + shown, s, n);
	shown += n;
}

static void draw(char *me)
{
	static const char cursor[] = { INVERT, ' ', '\n' };
	char digits[24], *number, *line = found, *end;

	shown = title(view, me);
	add("find ", 5);
	add(pattern, sought < columns ? sought : columns);
	add(cursor, sizeof cursor);
	for (long hit = 0; hit < hits && hit < top + rows - 1; hit++, line = end + 1) {
		for (end = line; *end != '\n'; end++)
			;
		if (hit < top)
			continue;
		number = decimal(digits + sizeof digits, lines[hit]);
		add(number, strlen(number));
		add(": ", 2);
		add(line, end - line < 2 * columns ? end - line : 2 * columns);
		add("\n", 1);
	}
}

int main(char *me)
{
	int find = wire("find", IN | OUT | TEXT | LEVEL | KEPT);
	int in = wire("text", IN | TEXT | LEVEL);
	int out = wire("found", OUT | TEXT | LEVEL);
	int keys = wire("keys", IN | TEXT | EVENT);
	int click = wire("click", IN | TEXT | EVENT);
	int windows = wire("windows", IN | TEXT | LEVEL);
	int go = wire("go", OUT | INT | EVENT);
	int window = wire("view", OUT | TEXT | EVENT);

	for (int ticked = -1;; ticked = wait()) {
		int resized = place(windows, me, &columns, &rows);
		char *typed = 0;

		if (ticked == keys || ticked == click) {
			input[read(ticked, input, sizeof input - 1)] = 0;
			typed = mine(input, me);
		}
		if (typed && ticked == click)
			press(go, typed);
		if (!resized && (ticked == windows || ticked == click || (ticked == keys && !typed)))
			continue;
		typed = ticked == keys ? typed : 0;
		sought = read(find, pattern, LONGEST);
		if (typed && *typed != '\033') {
			type(typed);
			put(find, pattern, sought);
		}
		look(read(in, text, LONGEST));
		put(out, found, kept);
		top = ticked == find || (typed && *typed != '\033') ? 0 : scrolled(typed, top, hits, rows - 1);
		draw(me);
		put(window, view, shown);
	}
}

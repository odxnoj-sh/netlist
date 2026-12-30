#include "net.h"

enum { WEEK = 7, CELL = 3, WIDTH = WEEK * CELL + 1, LONGEST_NAME = 9, LEFT = 1 };

static const char months[] = "january  february march    april    may      june     "
	"july     august   septemberoctober  november december ";

static char names[LONGEST + 1], view[PAGE], input[PAGE];
static long year, month, this_year, this_month, today, shown;

static void add(const char *s, long n)
{
	memcpy(view + shown, s, n);
	shown += n;
}

static void turn(long by)
{
	month += by;
	year += month < 1 ? -1 : month > 12;
	month += month < 1 ? 12 : month > 12 ? -12 : 0;
}

static void return_to(int date)
{
	char text[NAME] = "", *at = text;

	read(date, text, NAME - 1);
	year = this_year = parse(&at);
	month = this_month = -parse(&at);
	today = -parse(&at);
}

static long offset(void)
{
	return (days(year, month, 1) + 3) % WEEK;
}

static long length_of_month(void)
{
	return days(year + month / 12, month % 12 + 1, 1) - days(year, month, 1);
}

static char *name_of(long day, char *to)
{
	char digits[24], *s = decimal(digits + sizeof digits, day), *at = to + 3;

	memcpy(to, months + (month - 1) * LONGEST_NAME, 3);
	memcpy(at, s, strlen(s));
	at += strlen(s);
	*at++ = '.';
	s = decimal(digits + sizeof digits, year);
	memcpy(at, s, strlen(s) + 1);
	return to;
}

static void add_title(void)
{
	char line[WIDTH + 1], digits[24], *s = decimal(digits + sizeof digits, year);
	const char *name = months + (month - 1) * LONGEST_NAME;
	long n = LONGEST_NAME, at;

	while (name[n - 1] == ' ')
		n--;
	at = (WIDTH - n - 5) / 2;
	memset(line, ' ', WIDTH);
	line[0] = '<';
	line[WIDTH - 1] = '>';
	line[WIDTH] = '\n';
	memcpy(line + at, name, n);
	memcpy(line + at + n + 1, s, strlen(s));
	add(line, sizeof line);
}

static void add_day(long day)
{
	char name[NAME], mark = PICK, digits[2] = { day < 10 ? ' ' : '0' + day / 10, '0' + day % 10 };
	int noted = listed(name_of(day, name), names);

	add(&mark, noted);
	add(digits, 2);
	add(&mark, noted);
}

static void draw(char *me, int to)
{
	long first = offset(), last = first + length_of_month();
	long now = year == this_year && month == this_month ? first + today - 1 : -1;

	shown = title(view, me);
	add_title();
	add(" mo tu we th fr sa su", WEEK * CELL);
	for (long i = 0; i < last; i++) {
		int column = i % WEEK;

		add("\n", !column);
		add(i == now ? "[" : column && i == now + 1 ? "]" : " ", 1);
		if (i < first)
			add("  ", 2);
		else
			add_day(i - first + 1);
		if (i == now && (column == WEEK - 1 || i == last - 1))
			add("]", 1);
	}
	put(to, view, shown);
}

static void press(int open, char *at)
{
	long pressed = parse(&at), column = parse(&at), row = parse(&at);
	long day = (row - 2) * WEEK + column / CELL - offset() + 1;
	char name[NAME];

	if (!(pressed & LEFT) || column < 0 || column >= WIDTH)
		return;
	if (!row)
		turn(column < WIDTH / 2 ? -1 : 1);
	if (row < 2 || column / CELL == WEEK || day < 1 || day > length_of_month())
		return;
	name_of(day, name);
	put(open, name, strlen(name));
}

static void type(char *typed, int date)
{
	int key = typed[0] == '\033' && typed[1] ? typed[2] : 0;

	if (key && member(key, "ADT"))
		turn(-1);
	else if (key && member(key, "BCS"))
		turn(1);
	else if (key == 'H')
		return_to(date);
}

int main(char *me)
{
	int date = wire("date", IN | TEXT | LEVEL);
	int noted = wire("names", IN | TEXT | LEVEL);
	int keys = wire("keys", IN | TEXT | EVENT);
	int click = wire("click", IN | TEXT | EVENT);
	int open = wire("open", OUT | TEXT | EVENT);
	int window = wire("view", OUT | TEXT | EVENT);

	for (int ticked = date;; ticked = wait()) {
		char *typed = 0;

		if (ticked == date)
			return_to(date);
		names[read(noted, names, LONGEST)] = 0;
		if (ticked == keys || ticked == click) {
			input[read(ticked, input, sizeof input - 1)] = 0;
			typed = mine(input, me);
		}
		if (typed && ticked == click)
			press(open, typed);
		else if (typed)
			type(typed, date);
		draw(me, window);
	}
}

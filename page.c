#include "page.h"

enum { TAB = 8 };

u8 text[LONGEST], view[ROOM];
long length, spot, mark, top, columns, rows, shown, clicked = -1;
static int level;

long low(void)
{
	return spot < mark ? spot : mark;
}

long high(void)
{
	return spot < mark ? mark : spot;
}

static int is_rest(long at)
{
	return at < length && text[at] >= REST && text[at] < LEAD;
}

long before(long at)
{
	at -= at > 0;
	while (at && is_rest(at))
		at--;
	return at;
}

long after(long at)
{
	at += at < length;
	while (is_rest(at))
		at++;
	return at;
}

long whole(long at)
{
	return is_rest(at) ? before(at) : at;
}

long start_of(long at)
{
	while (at && text[at - 1] != '\n')
		at--;
	return at;
}

long end_of(long at)
{
	while (at < length && text[at] != '\n')
		at++;
	return at;
}

long next_column(long column, u8 c)
{
	return c == '\t' ? (column / TAB + 1) * TAB : column + (c < LEAD && c != DIM);
}

long next_row(long from)
{
	long column = 0, cut = 0;

	for (long at = from; at < length && text[at] != '\n'; at++) {
		column = next_column(column, text[at]);
		if (text[at] == ' ' || text[at] == '\t')
			cut = at + 1;
		if (column >= columns) {
			cut = cut ? cut : whole(at);
			return cut > from ? cut : at + 1;
		}
	}
	return end_of(from) + 1;
}

long row_of(long at)
{
	long from = start_of(at), next;

	while ((next = next_row(from)) <= at)
		from = next;
	return from;
}

long skip(long from, long n)
{
	long next;

	for (; n < 0 && from; n++)
		from = row_of(from - 1);
	for (; n > 0 && (next = next_row(from)) <= length; n--)
		from = next;
	return from;
}

long at_column(long from, long column)
{
	long end = next_row(from) - 1, reached = 0, at = from;

	for (; at < end; at++) {
		reached = next_column(reached, text[at]);
		if (reached > column)
			break;
	}
	return whole(at);
}

static int is_letter(u8 c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c >= REST;
}

int is_word(long at)
{
	return at < length && (is_letter(text[at]) || (text[at] == '.' && at + 1 < length && is_letter(text[at + 1])));
}

long word_start(long at)
{
	while (at && is_word(at - 1))
		at--;
	return at;
}

long word_end(long at)
{
	while (is_word(at))
		at++;
	return at;
}

int press(long at)
{
	level = clicked >= 0 && level < EVERYTHING && at >= clicked - 1 && at <= clicked + 1 ? level + 1 : 0;
	clicked = level ? clicked : at;
	spot = mark = at;
	if (level == WORD) {
		mark = word_start(at);
		spot = word_end(at);
		level += spot == mark;
	}
	if (level == LINE) {
		spot = start_of(at);
		mark = end_of(at);
	}
	if (level == EVERYTHING) {
		spot = 0;
		mark = length;
	}
	return level;
}

void emit(u8 c)
{
	if (shown < ROOM)
		view[shown++] = c;
}

long draw_row(long from, long next, long cursor)
{
	long column = 0, last = 0;

	for (long at = from; at < next; at++) {
		u8 c = at < length ? text[at] : '\n';
		int picked = at >= low() && at < high();

		last = c == '\n' ? column + (at == cursor || picked) : next_column(column, c);
		if (picked && (at == from || at == low()))
			emit(PICK);
		if (at == cursor)
			emit(INVERT);
		if (c >= LEAD || c == DIM)
			emit(c);
		for (; column < last; column++)
			emit(c < ' ' ? ' ' : c);
		if (picked && (at + 1 == high() || at + 1 == next))
			emit(PICK);
	}
	return column;
}

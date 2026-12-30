#include "net.h"

enum { WINDOWS = 32, ITEMS = 256, ACTIONS = 2, ROOM = 16384, LEAD = 0xC0 };
enum { GAP = 6, MARGIN = 3, SIDE = 13, CORNER = 32, KEEP = 48, DOT = 5 };
enum { PAPER = 0xF4F4F0, FAINT = 0x808080 };
enum { ALL = 1, COPY = 3, FULL = 6, NEXT = 14, CLOSE = 23, ESCAPE = 27 };
enum { LEFT = 1, RIGHT = 2, TOP = 4, BOTTOM = 8, MOVE = 16 };

static const struct {
	char name[NAME];
	long columns, rows;
} first[] = {
	{ "console", 52, 25 }, { "wires", 32, 5 }, { "nib", 0, 0 }, { "grep", 48, 12 },
	{ "cc", 32, 3 }, { "lc", 12, 1 }, { "cal", 22, 8 }, { "clock", 8, 1 }, { "help", 46, 29 },
	{ "web", 49, 31 }, { "draw", 40, 16 },
};

static struct window {
	char name[NAME], *body;
	int cursor, picked, seen;
	long length, lines, widest, x, y, columns, rows, old_x, old_y, old_columns, old_rows;
} windows[WINDOWS], *order[WINDOWS], *held, before;

static struct item {
	char name[NAME];
	long x, y;
} items[ITEMS];

static struct {
	long x, y, across, deep, wide;
} menu;

static int width, height, left, top, button, wheel, key, view, names, opened, closed, layout, focus, keys, click, out;
static char text[LONGEST + 1], picture[LONGEST], yours[LONGEST + 1], line[NAME + 1];
static int count, item_count, chosen, touched, aim, down, sides;
static long size, wide, high, from_x, from_y, column, row;

static long within(long n, long low, long most)
{
	return n < low ? low : n < most ? n : most;
}

static long value(int wire)
{
	long n = 0;

	get(wire, &n, sizeof n);
	return n;
}

static long name_length(char *s)
{
	long n = 0;

	while ((u8)s[n] > ' ')
		n++;
	return n < NAME ? n : 0;
}

static struct window *find(char *name)
{
	for (struct window *w = windows; *name && w < windows + WINDOWS; w++)
		if (!strcmp(w->name, name))
			return w;
	return 0;
}

static struct window *seen(int i, int step)
{
	while (i >= 0 && i < count && !order[i]->seen)
		i += step;
	return i >= 0 && i < count ? order[i] : 0;
}

static struct window *front(void)
{
	return seen(count - 1, -1);
}

static int is_shown(struct window *w)
{
	for (int i = 0; i < count; i++)
		if (order[i] == w)
			return 1;
	return 0;
}

static void hide(struct window *w)
{
	int n = 0;

	for (int i = 0; i < count; i++)
		if (order[i] != w)
			order[n++] = order[i];
	count = n;
}

static void raise(struct window *w)
{
	hide(w);
	order[count++] = w;
}

static struct window *make(char *name)
{
	struct window *w = find(name);
	char *body;

	if (w)
		return w;
	for (struct window *free = windows; free < windows + WINDOWS; free++)
		if (!free->seen && (!w || *w->name))
			w = free;
	body = !w ? 0 : w->body ? w->body : grow(ROOM);
	if (!body)
		return 0;
	hide(w);
	memset(w, 0, sizeof *w);
	memcpy(w->name, name, strlen(name) + 1);
	w->body = body;
	return w;
}

static long most_columns(void)
{
	return (wide - 2 * SIDE) / WIDE;
}

static long most_rows(void)
{
	return (high - 2 * SIDE) / HIGH;
}

static int is_full(struct window *w)
{
	return w->columns == most_columns() && w->rows == most_rows();
}

static long wide_of(struct window *w)
{
	return is_full(w) ? wide : w->columns * WIDE + 2 * SIDE;
}

static long high_of(struct window *w)
{
	return is_full(w) ? high : w->rows * HIGH + 2 * SIDE;
}

static void clamp(struct window *w)
{
	if (!wide)
		return;
	w->columns = within(w->columns, 4, most_columns());
	w->rows = within(w->rows, 1, most_rows());
	w->x = is_full(w) ? 0 : within(w->x, KEEP - wide_of(w), wide - KEEP);
	w->y = is_full(w) ? 0 : within(w->y, KEEP - high_of(w), high - KEEP);
}

static struct window *under(long x, long y)
{
	struct window *w = 0;

	for (int i = 0; i < count; i++)
		if (order[i]->seen && x >= order[i]->x && x < order[i]->x + wide_of(order[i]) &&
			y >= order[i]->y && y < order[i]->y + high_of(order[i]))
			w = order[i];
	return w;
}

static long shared(long a, long b, long c, long d)
{
	long from = a > c ? a : c, to = b < d ? b : d;

	return to > from ? to - from : 0;
}

static long covered(struct window *w, long x, long y)
{
	long sum = 0;

	for (int i = 0; i < count; i++) {
		struct window *o = order[i];

		if (o != w && o->seen)
			sum += shared(x, x + wide_of(w) + GAP, o->x, o->x + wide_of(o) + GAP) *
				shared(y, y + high_of(w) + GAP, o->y, o->y + high_of(o) + GAP);
	}
	return sum;
}

static void find_room(struct window *w)
{
	long best = -1, sum;

	w->x = w->y = GAP;
	for (long y = GAP; y + high_of(w) + GAP <= high && best; y += HIGH / 3)
		for (long x = GAP; x + wide_of(w) + GAP <= wide && best; x += WIDE / 3) {
			sum = covered(w, x, y);
			if (best < 0 || sum < best) {
				best = sum;
				w->x = x;
				w->y = y;
			}
		}
}

static void measure(struct window *w)
{
	long column = 0;

	w->lines = w->widest = w->picked = 0;
	for (long i = 0; i < w->length; i++) {
		u8 c = w->body[i];

		w->cursor |= c == INVERT;
		w->picked |= c == PICK;
		w->lines += c == '\n';
		column = c == '\n' ? 0 : column + (c >= ' ' && c < LEAD);
		w->widest = column > w->widest ? column : w->widest;
	}
	w->lines += w->length && w->body[w->length - 1] != '\n';
}

static void add(const char *s, long n)
{
	n = within(n, 0, LONGEST - size);
	memcpy(picture + size, s, n);
	size += n;
}

static void add_number(long n, char after)
{
	char digits[24], *s = decimal(digits + sizeof digits, n);

	add(s, strlen(s));
	add(&after, 1);
}

static void publish(void)
{
	size = 0;
	for (int i = 0; i < count; i++) {
		struct window *w = order[i];

		if (!w->columns)
			continue;
		add(w->name, strlen(w->name));
		add(" ", 1);
		add_number(w->columns, 'x');
		add_number(w->rows, '+');
		add_number(w->x, '+');
		add_number(w->y, '\n');
	}
	put(layout, picture, size);
}

static void set(char *name, long columns, long rows, long x, long y)
{
	struct window *w = make(name);

	if (!w)
		return;
	w->columns = columns;
	w->rows = rows;
	w->x = x;
	w->y = y;
	clamp(w);
	raise(w);
}

static void begin(void)
{
	long columns = (wide - 2 * GAP - 2 * SIDE) / WIDE, y = GAP + 5 * HIGH + 2 * SIDE + GAP;

	set("wires", 32, 5, GAP, GAP);
	set("console", within(columns, 0, 52), (high - y - GAP - 2 * SIDE) / HIGH, GAP, y);
}

static int read_place(char *at, long *place)
{
	static const char marks[] = "x++";

	for (int i = 0; i < 4; i++) {
		place[i] = parse(&at);
		if (i < 3 && *at++ != marks[i])
			return 0;
	}
	return 1;
}

static void restore(void)
{
	char *at = text, name[NAME];
	long place[4];

	text[read(layout, text, LONGEST)] = 0;
	count = 0;
	while (*at) {
		long n = name_length(at);

		memcpy(name, at, n);
		name[n] = 0;
		at += n;
		if (n && read_place(at, place))
			set(name, place[0], place[1], place[2], place[3]);
		while (*at && *at++ != '\n')
			;
	}
	if (!count && wide)
		begin();
	publish();
}

static void size_up(struct window *w)
{
	w->columns = w->cursor ? 48 : within(w->widest, 16, 48);
	w->rows = within(w->cursor ? 16 : within(w->lines, 1, 16), 1, most_rows() / 2);
	if (holds(w->body, w->length, (char[]){ PICTURE, 0 }))
		w->rows = 6;
	for (u64 i = 0; i < sizeof first / sizeof *first; i++)
		if (!strcmp(first[i].name, w->name)) {
			w->columns = first[i].columns;
			w->rows = first[i].rows;
		}
	w->rows = within(w->rows, 1, most_rows());
}

static void show(struct window *w)
{
	if (w->seen && !w->columns) {
		size_up(w);
		clamp(w);
		find_room(w);
	}
	raise(w);
	publish();
}

static void drop(struct window *w)
{
	hide(w);
	w->seen = 0;
	*w->name = 0;
	item_count = 0;
	held = held == w ? 0 : held;
	publish();
}

static void hear(void)
{
	long n = read(view, text, LONGEST);
	char *body;
	struct window *w;

	text[n] = 0;
	body = text + name_length(text);
	if (body == text || (*body && *body != '\n'))
		return;
	if (!*body) {
		w = find(text);
		if (w)
			drop(w);
		return;
	}
	*body++ = 0;
	w = make(text);
	if (!w)
		return;
	w->length = within(text + n - body, 0, ROOM - 1);
	memcpy(w->body, body, w->length);
	w->body[w->length] = 0;
	measure(w);
	w->seen = 1;
	if (is_shown(w) && !w->columns)
		show(w);
}

static void send(int wire, char *name, char *message)
{
	long n = title(text, name);

	memcpy(text + n, message, strlen(message));
	put(wire, text, n + strlen(message));
}

static void shut(struct window *w)
{
	put(closed, w->name, strlen(w->name));
	hide(w);
	publish();
}

static void toggle(struct window *w)
{
	held = 0;
	if (!is_full(w)) {
		w->old_x = w->x;
		w->old_y = w->y;
		w->old_columns = w->columns;
		w->old_rows = w->rows;
		w->columns = most_columns();
		w->rows = most_rows();
	} else {
		w->x = w->old_x;
		w->y = w->old_y;
		w->columns = w->old_columns;
		w->rows = w->old_rows;
	}
	if (w->columns)
		clamp(w);
	show(w);
}

static struct window *page(void)
{
	int i = count - 1;

	while (i >= 0 && !(order[i]->seen && order[i]->cursor))
		i--;
	return i < 0 ? find("console") : order[i];
}

static void type(void)
{
	int c = line[1] ? 0 : line[0], dismissed = (item_count || aim) && c == ESCAPE;
	struct window *w = front();
	struct window *typed = w && (w->cursor || c == ALL || (c == COPY && w->picked)) ? w : page();

	item_count = aim = 0;
	if (dismissed)
		return;
	if (c == FULL && w) {
		toggle(w);
	} else if (c == NEXT && w) {
		raise(seen(0, 1));
		publish();
	} else if (c == CLOSE && w) {
		shut(w);
	} else {
		if (typed && typed != w && line[0] != ESCAPE)
			show(typed);
		if (front())
			send(keys, front()->name, line);
	}
}

static char *word(char **at)
{
	char *start = *at;

	while (**at && **at != ' ')
		(*at)++;
	if (**at)
		*(*at)++ = 0;
	return start;
}

static void open(char *name)
{
	struct window *w = make(name);

	if (w && !w->seen)
		put(opened, name, strlen(name));
	if (w)
		show(w);
}

static void add_item(const char *name)
{
	for (int i = ACTIONS; i < item_count; i++)
		if (!strcmp(items[i].name, name))
			return;
	if (item_count < ITEMS)
		memcpy(items[item_count++].name, name, strlen(name) + 1);
}

static void list(void)
{
	char *at = text;

	memcpy(text, yours, strlen(yours) + 1);
	item_count = 0;
	add_item("close");
	add_item("full");
	for (u64 i = 0; i < sizeof first / sizeof *first; i++)
		add_item(first[i].name);
	while (*at)
		add_item(word(&at));
	for (struct window *w = windows; w < windows + WINDOWS; w++)
		if (w->seen)
			add_item(w->name);
}

static void open_menu(long x, long y)
{
	long rows = (high - 2 * MARGIN - 2) / HIGH, widest = 0;

	touched = 0;
	chosen = -1;
	list();
	for (int i = 0; i < item_count; i++)
		widest = within(strlen(items[i].name), widest, NAME);
	menu.wide = (widest + 2) * WIDE;
	menu.across = ((item_count - 1) / rows + 1) * menu.wide + 2 * MARGIN + 2;
	menu.deep = within(item_count, 0, rows) * HIGH + 2 * MARGIN + 2;
	menu.x = within(x + menu.across < wide ? x + 1 : x - menu.across, 0, wide);
	menu.y = within(y, 0, high - menu.deep);
	for (int i = 0; i < item_count; i++) {
		items[i].x = menu.x + MARGIN + 1 + i / rows * menu.wide;
		items[i].y = menu.y + MARGIN + 1 + i % rows * HIGH;
	}
}

static int item_at(long x, long y)
{
	for (int i = 0; i < item_count; i++)
		if (x >= items[i].x && x < items[i].x + menu.wide && y >= items[i].y && y < items[i].y + HIGH)
			return i;
	return -1;
}

static void pick(void)
{
	item_count = 0;
	aim = chosen < ACTIONS ? chosen + 1 : 0;
	if (chosen >= ACTIONS)
		open(items[chosen].name);
}

static void act(struct window *w)
{
	if (w && aim == ACTIONS)
		toggle(w);
	else if (w)
		shut(w);
	aim = 0;
}

static struct window *marked(void)
{
	if (aim)
		return under(value(left), value(top));
	return item_count && chosen >= ACTIONS ? find(items[chosen].name) : front();
}

static int grip(struct window *w, long x, long y)
{
	long a = x - w->x, b = wide_of(w) - 1 - a, c = y - w->y, d = high_of(w) - 1 - c;
	int across = a < CORNER ? LEFT : b < CORNER ? RIGHT : 0, along = c < CORNER ? TOP : d < CORNER ? BOTTOM : 0;

	if (a >= SIDE && b >= SIDE && c >= SIDE && d >= SIDE)
		return 0;
	return across && along && !is_full(w) ? across | along : MOVE;
}

static int is_letter(u8 c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.';
}

static void add_word(void)
{
	char name[NAME];
	long n = 0, cells = 0, rows = row;

	for (char *at = held->body; at < held->body + held->length && rows >= 0; at++) {
		u8 c = *at;

		rows -= c == '\n';
		if (rows || c < ' ' || c >= LEAD)
			continue;
		if (is_letter(c)) {
			name[n] = c;
			n += n < NAME - 1;
		} else if (cells < column) {
			n = 0;
		} else {
			break;
		}
		cells++;
	}
	add(name, cells > column ? n : 0);
}

static long cell(long n, long step)
{
	return n < 0 ? -1 - (-1 - n) / step : n / step;
}

static void tell(long x, long y, int now)
{
	long across = cell(x - held->x - SIDE, WIDE), along = cell(y - held->y - SIDE, HIGH);

	if (now == down && across == column && along == row)
		return;
	column = across;
	row = along;
	size = 0;
	add_number(down ? 0 : now, ' ');
	add_number(column, ' ');
	add_number(row, ' ');
	add_number(now, '\n');
	if (!down)
		add_word();
	add("", 1);
	send(click, held->name, picture);
}

static void press(long x, long y, int now)
{
	held = under(x, y);
	sides = held ? grip(held, x, y) : MOVE;
	if (sides && now & RIGHT)
		open_menu(x, y);
	if (sides && !(now & LEFT))
		held = 0;
	if (!held)
		return;
	if (now & LEFT && held != front()) {
		raise(held);
		publish();
	}
	before = *held;
	from_x = x;
	from_y = y;
	if (!sides)
		tell(x, y, now);
}

static long steps(long moved, long step)
{
	return (moved + (moved < 0 ? -step : step) / 2) / step;
}

static void drag(long x, long y)
{
	struct window *w = held;
	long across = x - from_x, along = y - from_y, right, bottom, columns, rows;

	if (!is_shown(w))
		return;
	right = before.x + wide_of(&before);
	bottom = before.y + high_of(&before);
	columns = w->columns;
	rows = w->rows;
	w->x = before.x + (sides == MOVE ? across : 0);
	w->y = before.y + (sides == MOVE ? along : 0);
	if (sides & (LEFT | RIGHT))
		w->columns = before.columns + steps(sides & LEFT ? -across : across, WIDE);
	if (sides & (TOP | BOTTOM))
		w->rows = before.rows + steps(sides & TOP ? -along : along, HIGH);
	clamp(w);
	if (sides & LEFT)
		w->x = right - wide_of(w);
	if (sides & TOP)
		w->y = bottom - high_of(w);
	clamp(w);
	if (columns != w->columns || rows != w->rows)
		publish();
}

static void point(void)
{
	long x = value(left), y = value(top), now = value(button), pressed = now & ~down, released = down & ~now;

	if (!wide)
		return;
	if (item_count) {
		chosen = item_at(x, y);
		touched |= chosen >= 0;
		if (pressed || (released && touched))
			pick();
	} else if (aim && pressed) {
		act(under(x, y));
	} else if (now && !down) {
		press(x, y, now);
	} else if (held && !sides) {
		tell(x, y, now);
	} else if (held && now & LEFT) {
		drag(x, y);
	} else if (held) {
		held = 0;
		publish();
	}
	held = now ? held : 0;
	down = now;
}

static void turn(void)
{
	struct window *w = under(value(left), value(top));

	if (w && !item_count)
		send(keys, w->name, value(wheel) < 0 ? "\033[T" : "\033[S");
}

static void open_box(long x, long y, long across, long deep, long paper, long ink)
{
	char mark = BOX;

	add(&mark, 1);
	add_number(x, ' ');
	add_number(y, ' ');
	add_number(across, ' ');
	add_number(deep, ' ');
	add_number(paper, ' ');
	add_number(ink, '\n');
}

static void draw_frame(long x, long y, long across, long deep, long line)
{
	open_box(x, y, across, deep, PAPER, BLACK);
	open_box(x + MARGIN, y + MARGIN, across - 2 * MARGIN, deep - 2 * MARGIN, line, BLACK);
	open_box(x + MARGIN + 1, y + MARGIN + 1, across - 2 * MARGIN - 2, deep - 2 * MARGIN - 2, PAPER, BLACK);
}

static void draw_dots(struct window *w)
{
	for (int i = 0; i < 4; i++) {
		long x = w->x + (i & 1 ? wide_of(w) - MARGIN - 1 : MARGIN) - DOT / 2;
		long y = w->y + (i & 2 ? high_of(w) - MARGIN - 1 : MARGIN) - DOT / 2;

		open_box(x, y + 1, DOT, DOT - 2, BLACK, BLACK);
		open_box(x + 1, y, DOT - 2, DOT, BLACK, BLACK);
	}
}

static void draw_window(struct window *w)
{
	long column = 0, row = 0, rule = 0, line = w == marked() ? BLACK : FAINT;
	char *at = w->body;

	draw_frame(w->x, w->y, wide_of(w), high_of(w), line);
	if (w == marked())
		draw_dots(w);
	open_box(w->x + SIDE, w->y + SIDE, w->columns * WIDE, w->rows * HIGH, PAPER, BLACK);
	while (at < w->body + w->length && *w->body == PICTURE && *at++ != '\n')
		;
	add(w->body, at - w->body);
	for (; at < w->body + w->length; at++) {
		u8 c = *at;

		if (c == RULE)
			rule = row + 1;
		if (c == RULE || (c == INVERT && w != front()))
			continue;
		if (c < ' ' && c != '\n' && c != INVERT && c != DIM && c != PICK)
			c = ' ';
		column = c == '\n' ? 0 : column + (c >= ' ' && c < LEAD);
		row += c == '\n';
		if (column <= w->columns && row < w->rows)
			add((char *)&c, 1);
	}
	if (rule && rule < w->rows)
		open_box(w->x + MARGIN, w->y + SIDE + rule * HIGH - 1, wide_of(w) - 2 * MARGIN, 1, line, BLACK);
}

static void draw_menu(void)
{
	draw_frame(menu.x, menu.y, menu.across, menu.deep, BLACK);
	for (int i = 0; i < item_count; i++) {
		long paper = i == chosen ? BLACK : PAPER, ink = i == chosen ? PAPER : BLACK;

		open_box(items[i].x, items[i].y, menu.wide, HIGH, paper, ink);
		open_box(items[i].x + WIDE, items[i].y, menu.wide - WIDE, HIGH, paper, ink);
		add(items[i].name, strlen(items[i].name));
	}
	open_box(items->x, items[ACTIONS].y, menu.wide, 1, FAINT, BLACK);
}

static void draw(void)
{
	struct window *w = front();

	put(focus, w ? w->name : "", w ? strlen(w->name) : 0);
	if (!wide)
		return;
	size = 0;
	for (int i = 0; i < count; i++)
		if (order[i]->seen)
			draw_window(order[i]);
	if (item_count)
		draw_menu();
	put(out, picture, size);
}

static void obey(int from)
{
	struct window *w;
	long n = read(from, line, NAME);

	line[n] = 0;
	w = !n || name_length(line) != n ? 0 : from == opened ? make(line) : find(line);
	if (w && from == opened) {
		show(w);
	} else if (w) {
		hide(w);
		publish();
	}
}

int main(void)
{
	view = wire("view", IN | TEXT | EVENT);
	width = wire("screen.width", IN | INT | LEVEL);
	height = wire("screen.height", IN | INT | LEVEL);
	left = wire("mouse.x", IN | INT | LEVEL);
	top = wire("mouse.y", IN | INT | LEVEL);
	button = wire("mouse.button", IN | INT | EVENT);
	wheel = wire("mouse.wheel", IN | INT | EVENT);
	key = wire("key", IN | TEXT | EVENT);
	names = wire("names", IN | TEXT | LEVEL);
	opened = wire("open", IN | OUT | TEXT | EVENT);
	closed = wire("close", IN | OUT | TEXT | EVENT);
	layout = wire("windows", IN | OUT | TEXT | LEVEL | KEPT);
	focus = wire("focus", OUT | TEXT | LEVEL);
	keys = wire("keys", OUT | TEXT | EVENT);
	click = wire("click", OUT | TEXT | EVENT);
	out = wire("screen", OUT | TEXT | LEVEL);
	wide = value(width);
	high = value(height);
	restore();
	for (;; draw()) {
		int ticked = wait();

		if (ticked == view) {
			hear();
		} else if (ticked == layout) {
			restore();
		} else if (ticked == names) {
			yours[read(names, yours, LONGEST)] = 0;
		} else if (ticked == key) {
			line[read(key, line, NAME)] = 0;
			type();
		} else if (ticked == opened || ticked == closed) {
			obey(ticked);
		} else if (ticked == left || ticked == top || ticked == button) {
			point();
		} else if (ticked == wheel) {
			turn();
		}
	}
}

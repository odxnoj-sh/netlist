#include "page.h"

enum { ALL = 1, COPY = 3, TWICE = 4, FIND = 7, RUN = 18, TICK = 20, PASTE = 22, CUT = 24, CANCEL = 24 };
enum { REDO = 25, UNDO = 26, ESCAPE = 27, SHIFT = 1, CONTROL = 4, WHEEL = 3 };
enum { BLANKS = 8, TOOLS = 33, STEPS = 1024, PAST = 2 * LONGEST };

static const struct {
	char name[7], key;
} tools[] = {
	{ "undo", UNDO }, { "redo", REDO }, { "cut", CUT }, { "copy", COPY },
	{ "paste", PASTE }, { "find", FIND }, { "run", RUN },
};

static struct step {
	long at, out, in;
} steps[STEPS];

static struct {
	int text, editing, line, find, selected, copied, names, programs, open, run, typed;
} ends;

static u8 past[PAST], input[LONGEST + 1], pattern[PAGE], marks[ROOM + 1], drawn[ROOM];
static long kept, sought, marked, sent, tools_at, goal = -1, answer = -1;
static int done, made, changed, current, dragging, wrong;
static char *me, *note;

static long line_of(long at)
{
	long line = 1;

	while (at--)
		line += text[at] == '\n';
	return line;
}

static long column_of(long at)
{
	long column = 0;

	for (long i = row_of(at); i < at; i++)
		column = next_column(column, text[i]);
	return column;
}

static void reveal(long margin)
{
	long at = row_of(spot), last = rows > 2 ? rows - 2 : 0;

	top = row_of(top);
	if (at < top)
		top = skip(at, -margin);
	else if (at > skip(top, last))
		top = skip(at, margin - last);
}

static long shifted(long at, long from, long to, long n)
{
	return at <= from ? at : at < to ? from : at + n - (to - from);
}

static void swap(long from, long to, const u8 *bytes, long n)
{
	memmove(text + from + n, text + to, length - to);
	memcpy(text + from, bytes, n);
	length += n - (to - from);
	spot = shifted(spot, from, to, n);
	mark = shifted(mark, from, to, n);
	top = shifted(top, from, to, n);
	answer = shifted(answer, from, to, n);
	changed = 1;
}

static void make_room(long need)
{
	long gone = 0;
	int n = 0;

	for (; n < done && (kept - gone + need > PAST || done - n == STEPS); n++)
		gone += steps[n].out + steps[n].in;
	if (!n)
		return;
	memmove(past, past + gone, kept - gone);
	memmove(steps, steps + n, (done - n) * sizeof *steps);
	kept -= gone;
	done -= n;
}

static void record(long from, long to, const u8 *bytes, long n)
{
	long gone = to - from;
	int joins = done == made && gone + n == 1;
	struct step *last;
	u8 *end;

	make_room(gone + n);
	last = joins && done ? steps + done - 1 : 0;
	end = past + kept;
	if (last && n && last->in && last->at + last->in == from && (end[-1] > ' ' || *bytes <= ' ')) {
		last->in++;
	} else if (last && gone && !last->in && (last->at == from || last->at == to)) {
		end -= last->at == to ? last->out : 0;
		memmove(end + 1, end, past + kept - end);
		last->at = from;
		last->out++;
	} else {
		steps[done].at = from;
		steps[done].out = gone;
		steps[done++].in = n;
	}
	memcpy(end, text + from, gone);
	memcpy(end + gone, bytes, n);
	kept += gone + n;
	made = done;
}

static int change(long from, long to, const u8 *bytes, long n)
{
	if (length - (to - from) + n > LONGEST) {
		note = "text full";
		return 0;
	}
	if (from < to || n) {
		record(from, to, bytes, n);
		swap(from, to, bytes, n);
	}
	return 1;
}

static void insert(const u8 *bytes, long n)
{
	long from = low();

	if (change(from, high(), bytes, n))
		spot = mark = from + n;
	reveal(0);
}

static void undo(void)
{
	struct step *step;

	if (!done)
		return;
	step = steps + --done;
	kept -= step->out + step->in;
	swap(step->at, step->at + step->in, past + kept, step->out);
	spot = mark = step->at + step->out;
	reveal(0);
}

static void redo(void)
{
	struct step *step;

	if (done == made)
		return;
	step = steps + done++;
	swap(step->at, step->at + step->out, past + kept + step->out, step->in);
	kept += step->out + step->in;
	spot = mark = step->at + step->in;
	reveal(0);
}

static void load(int own)
{
	long n = read(own, input, LONGEST), same = 0, tail = 0;

	while (same < n && same < length && input[same] == text[same])
		same++;
	while (tail < n - same && tail < length - same && input[n - tail - 1] == text[length - tail - 1])
		tail++;
	change(same, length - tail, input + same, n - tail - same);
	spot = whole(spot);
	mark = whole(mark);
	changed = 0;
}

static long word_left(long at)
{
	while (at && !is_word(at - 1))
		at--;
	return word_start(at);
}

static long word_right(long at)
{
	while (at < length && !is_word(at))
		at++;
	return word_end(at);
}

static void claim(void)
{
	put(ends.editing, me, strlen(me));
	current = 1;
}

static int is_mine(int wire)
{
	char name[NAME];

	name[read(wire, name, NAME - 1)] = 0;
	return !strcmp(name, me);
}

static int is_listed(int wire, char *name)
{
	input[read(wire, input, LONGEST)] = 0;
	return listed(name, (char *)input);
}

static void copy(void)
{
	if (spot == mark) {
		mark = end_of(spot);
		mark += mark < length;
		spot = start_of(spot);
	}
	if (spot != mark)
		put(ends.copied, text + low(), high() - low());
}

static void seek(long from)
{
	for (long i = 0; sought && i < length; i++) {
		long at = (from + i) % length;

		if (at + sought <= length && !memcmp(text + at, pattern, sought)) {
			mark = at;
			spot = at + sought;
			reveal(rows / 2);
			return;
		}
	}
	note = sought ? "not found" : 0;
}

static void find(void)
{
	long n = high() - low();

	if (n && n <= PAGE) {
		memcpy(pattern, text + low(), n);
		sought = n;
		put(ends.find, pattern, sought);
	}
	seek(high());
}

static void follow(void)
{
	long n = read(ends.find, input, PAGE);

	if (n == sought && !memcmp(input, pattern, n))
		return;
	memcpy(pattern, input, n);
	sought = n;
	if (current)
		seek(low());
}

static void jump(long line)
{
	long at = 0;

	while (--line > 0 && end_of(at) < length)
		at = end_of(at) + 1;
	spot = mark = at;
	goal = -1;
	reveal(rows / 2);
}

static void launch(void)
{
	long n = strlen(me);

	memcpy(input, (char[]){ CANCEL, 'r', 'u', 'n', ' ' }, 5);
	memcpy(input + 5, me, n);
	input[5 + n] = '\n';
	put(ends.typed, input, n + 6);
	put(ends.open, "console", 7);
	put(ends.open, me, n);
}

static void run(long at)
{
	int picked = spot != mark && at >= low() && at <= high();
	long from = picked ? low() : start_of(at), to = picked ? high() : end_of(at), head;
	char *first = (char *)marks;

	if (!picked && is_code((char *)text, length)) {
		if (wrong)
			jump(parse(&first));
		else if (holds((char *)text, length, "#include <"))
			launch();
		else
			put(ends.open, "program", 7);
	} else if (answer < 0) {
		to -= to > from && text[to - 1] == '\n';
		answer = to;
		to = to - from < PAGE ? to : from + PAGE;
		head = title((char *)input, me);
		memcpy(input + head, text + from, to - from);
		put(ends.run, input, head + to - from);
	}
}

static void reply(u8 *bytes, long n)
{
	long at = end_of(answer < 0 ? 0 : answer);
	int here = spot == mark && start_of(spot) == start_of(at);

	if (answer < 0)
		return;
	answer = -1;
	if (!n)
		return;
	if (at == length) {
		bytes--;
		n++;
	} else {
		at++;
	}
	if (change(at, at, bytes, n) && here) {
		spot = mark = at + n;
		reveal(0);
	}
}

static void look(long at)
{
	char name[NAME];
	long n;

	if (spot == mark || at < low() || at > high()) {
		mark = word_start(at);
		spot = word_end(at);
	}
	n = high() - low();
	if (!n)
		return;
	n = n < NAME && word_end(low()) == high() ? n : 0;
	memcpy(name, text + low(), n);
	name[n] = 0;
	if (n && strcmp(name, me) && (is_listed(ends.names, name) || is_listed(ends.programs, name)))
		put(ends.open, name, n);
	else
		find();
}

static long indent(long from)
{
	while (from < length && (text[from] == ' ' || text[from] == '\t'))
		from++;
	return from;
}

static long box_of(long at)
{
	long from = indent(start_of(at));

	return from + 2 < length && text[from] == '[' && text[from + 2] == ']' && member(text[from + 1], " x") ? from + 1 : -1;
}

static void tick(long at)
{
	long from = indent(start_of(at)), box = box_of(at);

	if (box < 0)
		change(from, from, (const u8 *)"[ ] ", 4);
	else
		change(box, box + 1, (const u8 *)(text[box] == ' ' ? "x" : " "), 1);
}

static void new_line(void)
{
	long from = start_of(low()), end = end_of(from), n = indent(from) - from, box = box_of(from);

	if (box >= 0 && box + 3 >= end && low() == end) {
		change(from, end, input, 0);
		return;
	}
	n = n < low() - from ? n : low() - from;
	input[0] = '\n';
	memcpy(input + 1, text + from, n++);
	if (box >= 0 && low() > box + 1) {
		memcpy(input + n, "[ ] ", 4);
		n += 4;
	} else if (low() > from && text[low() - 1] == '{') {
		input[n++] = '\t';
	}
	insert(input, n);
}

static void close_brace(void)
{
	long at = low();

	if (at && text[at - 1] == '\t' && indent(start_of(at)) >= at)
		change(at - 1, at, input, 0);
	insert((const u8 *)"}", 1);
}

static long last_end(void)
{
	return end_of(high() - (high() > low() && text[high() - 1] == '\n'));
}

static long outdent(long from)
{
	long n = 0;

	if (from < length && text[from] == '\t')
		return 1;
	while (n < BLANKS && from + n < length && text[from + n] == ' ')
		n++;
	return n;
}

static void shift_lines(int right)
{
	long from = start_of(low()), end = last_end(), whole = high() > end, n = 0, next;

	if (spot == mark) {
		change(from, from + outdent(from), input, 0);
		return;
	}
	for (long at = from; at <= end && n < LONGEST - 1; at = next) {
		next = end_of(at) + 1;
		if (right && at < next - 1)
			input[n++] = '\t';
		at += right ? 0 : outdent(at);
		next = n + next - at > LONGEST ? at + LONGEST - n : next;
		memcpy(input + n, text + at, next - at);
		n += next - at;
	}
	if (change(from, end, input, --n)) {
		mark = from;
		spot = from + n + whole;
	}
}

static void duplicate(void)
{
	long from = start_of(low()), end = last_end(), n = end - from + 1;

	if (n > LONGEST)
		return;
	input[0] = '\n';
	memcpy(input + 1, text + from, n - 1);
	if (change(end, end, input, n)) {
		spot += n;
		mark += n;
	}
	reveal(0);
}

static void move_lines(int down)
{
	long from = start_of(low()), end = last_end(), first = down ? from : start_of(from - (from > 0));
	long last = down ? end_of(end + (end < length)) : end, a = spot - from, b = mark - from, to = first;

	if (down ? end + 1 >= length : !from || from == length)
		return;
	if (down) {
		memcpy(input, text + end + 1, last - end - 1);
		to += last - end;
		input[to - first - 1] = '\n';
	}
	memcpy(input + to - first, text + from, end - from);
	if (!down) {
		input[end - from] = '\n';
		memcpy(input + end - from + 1, text + first, from - 1 - first);
	}
	change(first, last, input, last - first);
	spot = to + a < length ? to + a : length;
	mark = to + b < length ? to + b : length;
	reveal(0);
}

static void key(u8 c)
{
	switch (c) {
	case ALL:
		mark = 0;
		spot = length;
		break;
	case CUT:
		copy();
		insert(text, 0);
		break;
	case '\b':
		spot = spot == mark ? before(spot) : spot;
		insert(text, 0);
		break;
	case COPY: copy(); break;
	case PASTE: insert(input, read(ends.copied, input, LONGEST)); break;
	case UNDO: undo(); break;
	case REDO: redo(); break;
	case FIND: find(); break;
	case RUN: run(spot); break;
	case TICK: tick(spot); break;
	case TWICE: duplicate(); break;
	case ESCAPE: mark = spot; break;
	case '\n': new_line(); break;
	case '}': close_brace(); break;
	case '\t':
		if (high() > end_of(low())) {
			shift_lines(1);
			break;
		}
		insert(&c, 1);
		break;
	default:
		if (c >= ' ')
			insert(&c, 1);
	}
}

static void move(int c, int held)
{
	int control = held & CONTROL, page = rows > 3 ? rows - 2 : 1, picked = spot != mark && !(held & SHIFT);
	long by = c == 'A' ? -1 : c == 'B' ? 1 : c == '5' ? -page : c == '6' ? page : 0, to = spot;

	goal = !by ? -1 : goal < 0 ? column_of(spot) : goal;
	if (control && (c == 'A' || c == 'B')) {
		move_lines(c == 'B');
		return;
	}
	switch (c) {
	case 'Z': shift_lines(0); return;
	case 'C': to = control ? word_right(spot) : picked ? high() : after(spot); break;
	case 'D': to = control ? word_left(spot) : picked ? low() : before(spot); break;
	case 'H': to = control ? 0 : row_of(spot); break;
	case 'F': to = control ? length : next_row(row_of(spot)) - 1; break;
	case '3':
		spot = spot != mark ? spot : control ? word_right(spot) : after(spot);
		insert(text, 0);
		return;
	}
	if (by)
		to = at_column(skip(row_of(spot), by), goal);
	if (by == page || by == -page)
		top = skip(top, by);
	spot = whole(to);
	if (!(held & SHIFT))
		mark = spot;
	reveal(0);
}

static void type(char *typed)
{
	int turned = !strcmp(typed, "\033[S") ? WHEEL : !strcmp(typed, "\033[T") ? -WHEEL : 0, held = 0;
	char *at = typed + 2;
	long number;

	if (turned) {
		top = skip(top, turned);
		return;
	}
	claim();
	note = 0;
	clicked = -1;
	if (typed[0] == ESCAPE && typed[1] == '[') {
		number = parse(&at);
		if (*at == ';') {
			at++;
			held = parse(&at) - 1;
		}
		move(*at == '~' ? '0' + number : *at, held);
		return;
	}
	goal = -1;
	while (*typed)
		key(*typed++);
}

static int tool_at(long column)
{
	long at = tools_at;

	for (u64 i = 0; i < sizeof tools / sizeof *tools; i++) {
		long n = strlen(tools[i].name);

		if (column >= at && column < at + n)
			return tools[i].key;
		at += n + 1;
	}
	return 0;
}

static void pick(long at)
{
	int level = press(at);

	dragging = !level;
	mark += level == LINE && mark < length;
}

static void point(char *at)
{
	long pressed = parse(&at), column = parse(&at), row = parse(&at), now = parse(&at), to;

	dragging = dragging && !pressed;
	if (pressed || dragging)
		claim();
	goal = -1;
	note = pressed ? 0 : note;
	if (dragging && now & LEFT)
		top = skip(top, row < 1 ? -1 : row >= rows);
	to = at_column(skip(top, row < 1 ? 0 : row < rows ? row - 1 : rows - 2), column);
	if (dragging && now & LEFT)
		spot = to;
	else if (pressed && row < 1)
		key(tool_at(column));
	else if (pressed & LEFT && box_of(to) >= 0 && to >= box_of(to) - 1 && to <= box_of(to) + 1)
		tick(to);
	else if (pressed & LEFT)
		pick(to);
	else if (pressed & MIDDLE)
		run(to);
	else if (pressed & RIGHT)
		look(to);
	dragging = dragging && now & LEFT;
}

static void tell(const char *s)
{
	while (*s)
		emit(*s++);
}

static long find_mark(long line)
{
	for (long at = 0; at < marked; at++) {
		long n = 0;

		for (; at < marked && marks[at] >= '0' && marks[at] <= '9'; at++)
			n = n * 10 + marks[at] - '0';
		if (n == line && at < marked && marks[at] == ':')
			return at + 1;
		while (at < marked && marks[at] != '\n')
			at++;
	}
	return marked;
}

static void draw_mark(long line, long room)
{
	long at = find_mark(line);

	if (at < marked)
		emit(DIM);
	if (at < marked && marks[at] == ' ' && room-- > 0)
		emit(marks[at++]);
	for (; at < marked && marks[at] != '\n' && room > 0; at++, room--) {
		if (wrong)
			emit(INVERT);
		emit(marks[at]);
	}
}

static int is_ticked(long at)
{
	long box = box_of(at);

	return box >= 0 && text[box] == 'x';
}

static void draw_head(long line)
{
	char number[24];
	long from;

	emit(RULE);
	from = shown;
	tell(note ? note : me);
	if (!note) {
		emit(':');
		tell(decimal(number + sizeof number, line));
	}
	do
		emit(' ');
	while (shown - from < columns - TOOLS);
	tools_at = shown - from;
	emit(DIM);
	for (u64 i = 0; i < sizeof tools / sizeof *tools; i++) {
		tell(tools[i].name);
		emit(' ');
	}
	emit('\n');
}

static void draw(int to)
{
	long line, next;

	top = row_of(top);
	line = line_of(top);
	shown = title((char *)view, me);
	draw_head(line_of(spot));
	for (long at = top, i = 1; i < rows && at <= length; at = next, i++) {
		long column;

		if (is_ticked(at))
			emit(DIM);
		column = draw_row(at, next = next_row(at), spot);
		if (next > length || text[next - 1] == '\n')
			draw_mark(line++, columns - column);
		emit('\n');
	}
	if (shown != sent || memcmp(view, drawn, shown))
		put(to, view, shown);
	memcpy(drawn, view, shown);
	sent = shown;
}

static void publish(void)
{
	long line = line_of(spot);

	put(ends.selected, text + low(), high() - low());
	put(ends.line, &line, sizeof line);
	put(ends.text, text, length);
}

static void edit(void)
{
	static char message[PAGE];
	int own = wire(me, IN | OUT | TEXT | LEVEL | KEPT);
	int errors, results, focus, windows, keys, click, ran, go, replace, window;
	long line;

	ends.text = wire("text", IN | OUT | TEXT | LEVEL);
	ends.editing = wire("editing", IN | OUT | TEXT | LEVEL | KEPT);
	errors = wire("errors", IN | TEXT | LEVEL);
	results = wire("results", IN | TEXT | LEVEL);
	focus = wire("focus", IN | TEXT | LEVEL);
	windows = wire("windows", IN | TEXT | LEVEL);
	keys = wire("keys", IN | TEXT | EVENT);
	click = wire("click", IN | TEXT | EVENT);
	ran = wire("ran", IN | TEXT | EVENT);
	go = wire("go", IN | INT | EVENT);
	replace = wire("replace", IN | TEXT | EVENT);
	ends.line = wire("line", OUT | INT | LEVEL);
	ends.find = wire("find", IN | OUT | TEXT | LEVEL | KEPT);
	ends.selected = wire("selected", OUT | TEXT | LEVEL);
	ends.copied = wire("copied", IN | OUT | TEXT | LEVEL | KEPT);
	ends.names = wire("names", IN | TEXT | LEVEL);
	ends.programs = wire("programs", IN | TEXT | LEVEL);
	ends.open = wire("open", OUT | TEXT | EVENT);
	ends.run = wire("run", OUT | TEXT | EVENT);
	ends.typed = wire("typed", OUT | TEXT | EVENT);
	window = wire("view", OUT | TEXT | EVENT);

	place(windows, me, &columns, &rows);
	load(own);
	done = made = kept = 0;
	sought = read(ends.find, pattern, PAGE);
	for (int ticked = focus;; ticked = wait()) {
		int resized = place(windows, me, &columns, &rows);
		char *typed = 0;

		current = is_mine(ends.editing);
		if (ticked == focus && is_mine(focus))
			claim();
		if (ticked == own)
			load(own);
		if (ticked == keys || ticked == click) {
			message[read(ticked, message, sizeof message - 1)] = 0;
			typed = mine(message, me);
		}
		if (typed && ticked == keys)
			type(typed);
		if (typed && ticked == click)
			point(typed);
		if (ticked == ran) {
			long n = read(ran, input, LONGEST);

			input[n] = 0;
			typed = mine((char *)input, me);
			if (typed)
				reply((u8 *)typed, (char *)input + n - typed);
		}
		if (ticked == ends.find)
			follow();
		if (current && ticked == replace) {
			long from = low();

			insert(input, read(replace, input, LONGEST));
			mark = from;
		}
		if (current && ticked == go) {
			get(go, &line, sizeof line);
			jump(line);
			put(ends.open, me, strlen(me));
		}
		if (resized)
			reveal(0);
		if (changed)
			put(own, text, length);
		if (current)
			publish();
		changed = 0;
		wrong = marked = current ? read(errors, marks, ROOM) : 0;
		marked = current && !wrong ? read(results, marks, ROOM) : marked;
		marks[marked] = 0;
		draw(window);
	}
}

static void open_new(void)
{
	char name[NAME], *names = (char *)input;

	names[read(wire("names", IN | TEXT | LEVEL), names, LONGEST)] = 0;
	memcpy(name, "text", 4);
	for (long n = 1; n == 1 || listed(name, names); n++) {
		char digits[24], *s = decimal(digits + sizeof digits, n);

		memcpy(name + 4, s, strlen(s) + 1);
	}
	put(wire("open", OUT | TEXT | EVENT), name, strlen(name));
}

int main(char *name)
{
	me = name;
	if (strcmp(me, "nib"))
		edit();
	else
		open_new();
}

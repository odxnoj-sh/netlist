#include "net.h"

enum { BOXES = 4096, FIELDS = 6 };
enum { ACROSS = 16, GLYPHS = 96, FIRST = 32, LAST = 127, LEAD = 0xC0, DEGREE = 0xB0 };
enum { ARROW_WIDE = 20, ARROW_HIGH = 19, WARP = 0x8C8C8C, WEFT = 0x303030 };
enum { BLUE = 0x0000AA, RED = 0xAA0000, GREEN = 0x00AA00 };

struct area {
	int x, y, right, bottom;
};

struct box {
	int x, y, wide, high, paper, ink;
	const u8 *text, *end;
	struct text *picture;
};

static const char arrow[ARROW_HIGH][ARROW_WIDE + 1] = {
	"ooooooooooooooo     ",
	"o#############o     ",
	"o#############o     ",
	"o#####ooooooooo     ",
	"o######oo           ",
	"o##o####oo          ",
	"o##oo####oo         ",
	"o##ooo####oo        ",
	"o##o oo####oo       ",
	"o##o  oo####oo      ",
	"o##o   oo####oo     ",
	"o##o    oo####oo    ",
	"o##o     oo####oo   ",
	"o##o      oo####oo  ",
	"oooo       oo####oo ",
	"            oo####oo",
	"             oo####o",
	"              oo###o",
	"               ooooo",
};

struct screen screen;
static struct end *text, *left, *top, *button;
static struct text *shown;
static struct box boxes[BOXES], before[BOXES];
static struct area done[2 * BOXES], everything;
static int count, dones, pointing;
static u16 glyphs[GLYPHS][HIGH];
static u32 *picture, held;
static long x, y;

static void read_font(void)
{
	for (int glyph = 0; glyph < GLYPHS; glyph++)
		for (int row = 0; row < HIGH; row++)
			for (int column = 0; column < WIDE; column++) {
				int line = glyph / ACROSS * HIGH + row, at = glyph % ACROSS * (WIDE + 1) + column;

				if (font[line * ACROSS * (WIDE + 1) + at] == '#')
					glyphs[glyph][row] |= 1 << column;
			}
}

static struct area meet(struct area a, struct area b)
{
	return (struct area){
		a.x > b.x ? a.x : b.x,
		a.y > b.y ? a.y : b.y,
		a.right < b.right ? a.right : b.right,
		a.bottom < b.bottom ? a.bottom : b.bottom,
	};
}

static int is_empty(struct area area)
{
	return area.right <= area.x || area.bottom <= area.y;
}

static struct area area_of(struct box *box)
{
	return (struct area){ box->x, box->y, box->x + box->wide, box->y + box->high };
}

static struct area square(long x, long y, long wide, long high)
{
	return (struct area){ x, y, x + wide, y + high };
}

static void fill(struct area area, u32 color)
{
	for (long i = area.y; i < area.bottom; i++)
		for (long j = area.x; j < area.right; j++)
			picture[i * screen.width + j] = color;
}

static u32 look(long column, long row)
{
	u32 color = picture[row * screen.width + column];
	char c;

	if (!pointing || column < x || column >= x + ARROW_WIDE || row < y || row >= y + ARROW_HIGH)
		return color;
	c = arrow[row - y][column - x];
	return c == '#' ? held : c == 'o' ? WHITE : color;
}

static void weave(struct area area)
{
	for (long i = area.y; i < area.bottom; i++)
		for (long j = area.x; j < area.right; j++)
			picture[i * screen.width + j] = j % 2 || (i ^ j) % 4 ? WARP : WEFT;
}

static void copy(struct area area)
{
	area = meet(area, everything);
	for (long i = area.y; i < area.bottom; i++) {
		volatile u32 *line = screen.pixels + i * screen.stride;

		for (long j = area.x; j < area.right; j++)
			line[j] = look(j, i);
	}
}

static void draw(struct area clip, long x, long y, int c, u32 ink)
{
	int glyph = c == DEGREE ? LAST : c < FIRST || c >= LAST ? FIRST : c;

	for (long row = 0; row < HIGH; row++)
		for (u32 bits = glyphs[glyph - FIRST][row], column = 0; bits; bits >>= 1, column++)
			if (bits & 1)
				fill(meet(clip, square(x + column, y + row, 1, 1)), ink);
}

static u32 native(u32 color)
{
	return screen.red_first ? (color & 0xFF00) | (color & 0xFF) << 16 | (color >> 16 & 0xFF) : color;
}

static u32 mix(u32 a, u32 b)
{
	return (a >> 1 & 0x7F7F7F) + (b >> 1 & 0x7F7F7F);
}

static struct text *picture_of(struct box *box)
{
	char name[NAME];
	u64 n = 0;
	struct wire *wire;
	const u8 *at = box->text;

	if (at == box->end || *at++ != PICTURE)
		return 0;
	while (at < box->end && *at != '\n' && n < sizeof name - 1)
		name[n++] = *at++;
	name[n] = 0;
	wire = wire_find(name);
	return wire && (wire->how & (TEXT | EVENT)) == TEXT ? wire->now.text : 0;
}

static void paint_picture(struct area clip, struct box *box)
{
	const u32 *from = (u32 *)box->picture->bytes;
	u64 wide, high;

	if (box->picture->length < 2 * sizeof *from)
		return;
	wide = from[0];
	high = from[1];
	if (wide > LARGEST || high > LARGEST || 8 + wide * high * sizeof *from > box->picture->length)
		return;
	clip = meet(clip, square(box->x, box->y, wide, high));
	for (long i = clip.y; i < clip.bottom; i++)
		for (long j = clip.x; j < clip.right; j++)
			picture[i * screen.width + j] = native(from[2 + (i - box->y) * wide + j - box->x]);
}

static void paint(struct area area, struct box *box)
{
	struct area clip = meet(area, area_of(box));
	long x = box->x, y = box->y;
	u32 ink = box->ink, pale = mix(mix(box->paper, box->ink), box->paper);
	int inverted = 0, picked = 0;
	const u8 *at = box->text;

	if (is_empty(clip))
		return;
	fill(clip, box->paper);
	if (box->picture)
		paint_picture(clip, box);
	while (at < box->end && *box->text == PICTURE && *at++ != '\n')
		;
	for (; at < box->end && y < clip.bottom; at++) {
		if (*at == '\n') {
			x = box->x;
			y += HIGH;
			ink = box->ink;
			inverted = picked = 0;
		} else if (*at == PICK) {
			picked = !picked;
		} else if (*at == DIM) {
			ink = mix(mix(box->ink, box->paper), box->ink);
		} else if (*at == INVERT) {
			inverted = 1;
		} else if (*at < LEAD) {
			if (y + HIGH > clip.y && x < clip.right) {
				if (inverted || picked)
					fill(meet(clip, square(x, y, WIDE, HIGH)), inverted ? ink : pale);
				draw(clip, x, y, *at, inverted ? (u32)box->paper : ink);
			}
			inverted = 0;
			x += WIDE;
		}
	}
}

static int is_inside(struct area a, struct area b)
{
	return a.x >= b.x && a.y >= b.y && a.right <= b.right && a.bottom <= b.bottom;
}

static void change(struct area area)
{
	int from = count;

	area = meet(area, everything);
	for (int i = 0; i < dones; i++)
		if (is_inside(area, done[i]))
			return;
	if (is_empty(area))
		return;
	done[dones++] = area;
	do
		from--;
	while (from >= 0 && !is_inside(area, area_of(boxes + from)));
	if (from < 0)
		weave(area);
	for (int i = from < 0 ? 0 : from; i < count; i++)
		paint(area, boxes + i);
	copy(area);
}

static void compare(struct box *old, struct box *new)
{
	const u8 *a = old->text, *b = new->text, *c = old->end, *d = new->end;
	long row = 0, rows = 0, last = 0;
	struct area area = area_of(new);

	for (const u8 *at = b; at < d; at++)
		last += *at == '\n';
	for (const u8 *at = a; at < c; at++)
		rows += *at == '\n';
	for (; a < c && b < d && *a == *b; a++, b++)
		row += *a == '\n';
	if (a == c && b == d && old->picture == new->picture)
		return;
	for (; rows == last && a < c && b < d && c[-1] == d[-1]; c--, d--)
		rows = last -= d[-1] == '\n';
	if (old->picture || new->picture)
		row = rows = 0;
	area.y += row * HIGH;
	if (rows == last && !old->picture && !new->picture)
		area.bottom = new->y + (last + 1) * HIGH < area.bottom ? new->y + (last + 1) * HIGH : area.bottom;
	change(area);
}

void screen_start(void)
{
	text = end_make("screen", IN | TEXT | LEVEL, "screen", 0);
	left = end_make("mouse.x", IN | INT | LEVEL, "screen", 0);
	top = end_make("mouse.y", IN | INT | LEVEL, "screen", 0);
	button = end_make("mouse.button", IN | INT | EVENT, "screen", 0);
	wire_number(end_make("screen.width", OUT | INT | LEVEL, "screen", 0)->wire, screen.width);
	wire_number(end_make("screen.height", OUT | INT | LEVEL, "screen", 0)->wire, screen.height);
	settle();
	everything = (struct area){ 0, 0, screen.width, screen.height };
	picture = screen.width ? take((u64)screen.width * screen.height * sizeof *picture / PAGE + 1) : 0;
	read_font();
	if (picture)
		change(everything);
}

static int read_boxes(struct text *text, struct box *to)
{
	const u8 *at = text ? text->bytes : 0, *end = text ? at + text->length : 0;
	int count = 0;

	while (at < end && count < BOXES) {
		struct box *box = to + count++;
		int *fields = &box->x;
		char *s = (char *)at + 1;

		*box = (struct box){ 0, 0, screen.width, screen.height, WHITE, BLACK, at, end, 0 };
		if (*at == BOX) {
			for (int i = 0; i < FIELDS; i++)
				fields[i] = parse(&s);
			box->paper = native(box->paper);
			box->ink = native(box->ink);
			at = (u8 *)s + (*s == '\n');
			box->text = at;
		}
		while (at < end && *at != BOX)
			at++;
		box->end = at;
		box->picture = text_hold(picture_of(box));
	}
	return count;
}

static void show(struct text *new)
{
	int old = shown ? count : 0;

	memcpy(before, boxes, old * sizeof *before);
	count = read_boxes(new, boxes);
	dones = 0;
	for (int i = 0; i < count || i < old; i++) {
		if (i < count && i < old && !memcmp(before + i, boxes + i, FIELDS * sizeof(int))) {
			compare(before + i, boxes + i);
			continue;
		}
		if (i < old)
			change(area_of(before + i));
		if (i < count)
			change(area_of(boxes + i));
	}
	for (int i = 0; i < old; i++)
		text_free(before[i].picture);
	text_free(shown);
	shown = text_hold(new);
}

static void refresh(void)
{
	for (int i = 0; i < count; i++) {
		struct text *new = picture_of(boxes + i);

		if (new == boxes[i].picture)
			continue;
		text_free(boxes[i].picture);
		boxes[i].picture = text_hold(new);
		dones = 0;
		change(area_of(boxes + i));
	}
}

static void move(void)
{
	struct area old = square(x, y, ARROW_WIDE, ARROW_HIGH);
	int buttons = button->reading.number;

	x = left->reading.number;
	y = top->reading.number;
	held = native(buttons & 1 ? BLUE : buttons & 2 ? RED : buttons ? GREEN : BLACK);
	copy(old);
	pointing = 1;
	copy(square(x, y, ARROW_WIDE, ARROW_HIGH));
}

void screen_draw(void)
{
	int moved = end_next(left) | end_next(top);

	while (end_next(button))
		moved = 1;
	if (!picture)
		return;
	if (moved)
		move();
	if (end_next(text))
		show(text->reading.text);
	refresh();
}

void screen_print(char *line)
{
	static u8 message[2 * WIDE * HIGH];
	static u64 length;
	struct box box = { 0, 0, screen.width, HIGH, WHITE, BLACK, message, 0, 0 };

	while (*line && length < sizeof message)
		message[length++] = *line++;
	box.end = message + length;
	if (!picture)
		return;
	paint(everything, &box);
	copy(area_of(&box));
}

#include "net.h"

enum { ACROSS = 640, DOWN = 480, BYTES = ACROSS * DOWN / 8, PAPER = 0xF4F4F0, INK = 0x101010, LEFT = 1, RIGHT = 2, PEN = 1, RUBBER = 9 };

static u8 bits[BYTES];
static u32 pixels[2 + ACROSS * DOWN];
static long wide, high;

static long within(long n, long low, long most)
{
	return n < low ? low : n > most ? most : n;
}

static void paint(void)
{
	pixels[0] = wide;
	pixels[1] = high;
	for (long y = 0; y < high; y++)
		for (long x = 0; x < wide; x++)
			pixels[2 + y * wide + x] = bits[(y * ACROSS + x) / 8] >> x % 8 & 1 ? INK : PAPER;
}

static void dot(long x, long y, int inked)
{
	long size = inked ? PEN : RUBBER;

	for (long i = y - size; i <= y + size; i++)
		for (long j = x - size; j <= x + size; j++) {
			long a = i - y, b = j - x;

			if (i < 0 || j < 0 || i >= high || j >= wide || a * a + b * b > size * size + 1)
				continue;
			bits[(i * ACROSS + j) / 8] &= ~(1 << j % 8);
			bits[(i * ACROSS + j) / 8] |= inked << j % 8;
			pixels[2 + i * wide + j] = inked ? INK : PAPER;
		}
}

static void line(long x, long y, long to_x, long to_y, int inked)
{
	long across = to_x - x, down = to_y - y, a = across < 0 ? -across : across, b = down < 0 ? -down : down;
	long steps = a > b ? a : b;

	for (long i = 0; i <= steps; i++)
		dot(x + across * i / (steps + !steps), y + down * i / (steps + !steps), inked);
}

int main(char *me)
{
	static char message[2 * NAME + 128];
	int window = wire("view", OUT | TEXT | EVENT), windows = wire("windows", IN | TEXT | LEVEL);
	int left = wire("mouse.x", IN), top = wire("mouse.y", IN), click = wire("click", IN | TEXT | EVENT);
	int kept = wire("drawing", IN | OUT | TEXT | LEVEL | KEPT), out;
	long n = title(message, me), columns = 0, rows = 0, x, y, own_x = 0, own_y = 0, old_x = 0, old_y = 0, held = 0;

	out = canvas(me, message, &n);
	put(window, message, n);
	for (int ticked = kept;; ticked = wait()) {
		int changed = place(windows, me, &columns, &rows) || ticked == kept, pressed = 0;

		if (ticked == kept)
			read(kept, bits, BYTES);
		if (ticked == click) {
			char *text;

			message[read(click, message, sizeof message - 1)] = 0;
			text = mine(message, me);
			if (!text)
				continue;
			pressed = parse(&text);
			parse(&text);
			parse(&text);
			held = parse(&text);
			if (!held)
				put(kept, bits, BYTES);
		}
		wide = within(columns * WIDE, 1, ACROSS);
		high = within(rows * HIGH, 1, DOWN);
		if (changed)
			paint();
		get(left, &x, sizeof x);
		get(top, &y, sizeof y);
		if (held & (LEFT | RIGHT) && corner(windows, me, &own_x, &own_y)) {
			x -= own_x;
			y -= own_y;
			line(pressed ? x : old_x, pressed ? y : old_y, x, y, !(held & RIGHT));
			old_x = x;
			old_y = y;
			changed = 1;
		}
		if (changed)
			put(out, pixels, 8 + wide * high * sizeof *pixels);
	}
}

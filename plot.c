#include "net.h"

enum { MOST = 1280, DOWN = 800, STEP = 3, PAPER = 0xF4F4F0, FILL = 0xD4D4CC, INK = 0x101010 };

static u32 pixels[2 + MOST * DOWN];
static long past[MOST / STEP + 1], count;

static void remember(long n)
{
	if (count == sizeof past / sizeof *past)
		memmove(past, past + 1, --count * sizeof *past);
	past[count++] = n;
}

static long draw(long wide, long high)
{
	long shown = wide / STEP + 1, from = count > shown ? count - shown : 0, low = past[from], most = low, old;
	int shift = 0;
	u64 range;

	for (long i = from; i < count; i++) {
		low = past[i] < low ? past[i] : low;
		most = past[i] > most ? past[i] : most;
	}
	for (range = (u64)most - low; range >> 40; range >>= 1)
		shift++;
	pixels[0] = wide;
	pixels[1] = high;
	old = high - 1;
	for (long x = 0; x < wide; x++) {
		long at = from + x / STEP, y = high;

		if (at < count)
			y = high - 1 - (((u64)past[at] - low) >> shift) * (high - HIGH - 2) / (range + !range);
		if (!x)
			old = y;
		for (long i = 0; i < high; i++) {
			int line = at < count && i >= (y < old ? y : old) - 1 && i <= (y > old ? y : old);

			pixels[2 + i * wide + x] = line ? INK : i > y ? FILL : PAPER;
		}
		old = y;
	}
	return 8 + wide * high * sizeof *pixels;
}

int main(char *me)
{
	char view[3 * NAME], head[NAME + 4], number[24];
	int windows = wire("windows", IN | TEXT | LEVEL), window = wire("view", OUT | TEXT | EVENT);
	int in = wire(me, IN | INT | LEVEL), out;
	long columns = 0, rows = 0, value = 0, length = 0;

	in = in < 0 ? wire(me, IN | INT | EVENT) : in;
	out = canvas(me, head, &length);
	for (int ticked = in;; ticked = wait()) {
		int resized = place(windows, me, &columns, &rows);
		long n = title(view, me);
		char *s;

		if (ticked == in) {
			get(in, &value, sizeof value);
			remember(value);
		} else if (!resized) {
			continue;
		}
		s = decimal(number + sizeof number, value);
		memcpy(view + n, head, length);
		n += length;
		memcpy(view + n, s, strlen(s));
		put(window, view, n + strlen(s));
		if (rows > 1 && columns * WIDE <= MOST && rows * HIGH <= DOWN)
			put(out, pixels, draw(columns * WIDE, rows * HIGH));
	}
}

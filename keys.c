#include "net.h"

enum { DATA = 0x60, STATUS = 0x64, COMMAND = 0x64 };
enum { FULL = 1, BUSY = 2, MISSING = 0xFF };
enum { CONFIGURE = 0x60, BOTH = 0x47, MOUSE_ON = 0xA8, TO_MOUSE = 0xD4, REPORT = 0xF4 };
enum { FROM_MOUSE = 0x20, STARTS = 8, START_BITS = 0xC8, WAITING_CODES = 256 };
enum { EXTENDED = 0xE0, UP = 0x80 };
enum { TAKE = 39, COUNT = 40, TELL = 41, ENABLE = 0x45414552, ABSOLUTE = 0x53424152, VERSION = 0x3442554A, WORDS = 4 };
enum { TAB = 0x0F, ENTER = 0x1C, CONTROL = 0x1D, LEFT = 0x2A, SLASH = 0x35, RIGHT = 0x36, CAPS = 0x3A };
enum { HOME = 0x47, DELETE = 0x53 };

static const char lower[] =
	"\0\0331234567890-=\b"
	"\tqwertyuiop[]\n"
	"\0asdfghjkl;'`"
	"\0\\zxcvbnm,./\0*"
	"\0 \0\0\0\0\0\0\0\0\0\0\0\0\0"
	"789-456+1230.";

static const char upper[] =
	"\0\033!@#$%^&*()_+\b"
	"\tQWERTYUIOP{}\n"
	"\0ASDFGHJKL:\"~"
	"\0|ZXCVBNM<>?\0*"
	"\0 \0\0\0\0\0\0\0\0\0\0\0\0\0"
	"789-456+1230.";

static const char moves[] = "HA5\0D\0C\0FB6\0003";

static struct wire *out, *mouse_x, *mouse_y, *button, *wheel;
static u16 codes[WAITING_CODES];
static u8 down[128], caps, extended, direct;
static u32 first, last;

static void send(u16 port, u8 value)
{
	while (port_in(STATUS) & BUSY)
		;
	port_out(port, value);
}

void keys_start(void)
{
	u32 words[WORDS] = { 0 };

	out = end_make("key", OUT | TEXT | EVENT, "keyboard", 0)->wire;
	mouse_x = end_make("mouse.x", OUT | INT | LEVEL, "mouse", 0)->wire;
	mouse_y = end_make("mouse.y", OUT | INT | LEVEL, "mouse", 0)->wire;
	button = end_make("mouse.button", OUT | INT | EVENT, "mouse", 0)->wire;
	wheel = end_make("mouse.wheel", OUT | INT | EVENT, "mouse", 0)->wire;
	if (port_in(STATUS) == MISSING)
		return;
	while (port_in(STATUS) & FULL)
		port_in(DATA);
	send(COMMAND, MOUSE_ON);
	send(COMMAND, CONFIGURE);
	send(DATA, BOTH);
	send(DATA, REPORT);
	send(COMMAND, TO_MOUSE);
	send(DATA, REPORT);
	if (cpu_is_virtual()) {
		vmware(TELL, ENABLE, words);
		vmware(TAKE, 1, words);
	}
	direct = words[0] == VERSION;
	if (direct)
		vmware(TELL, ABSOLUTE, words);
	listen(1);
	listen(2);
	listen(12);
}

void keys_read(void)
{
	u8 status;

	while ((status = port_in(STATUS)) & FULL) {
		u16 code = (status & FROM_MOUSE) << 8 | port_in(DATA);

		if (last - first < WAITING_CODES)
			codes[last++ % WAITING_CODES] = code;
	}
}

static int type(char c)
{
	if (!c)
		return 0;
	wire_text(out, &c, 1);
	return 1;
}

static int move(u8 code)
{
	char text[8] = "\033[", *at = text + 2, key;
	int held = (down[LEFT] || down[RIGHT]) + 4 * down[CONTROL];

	if (code == ENTER || code == SLASH)
		return type(lower[code]);
	if (code < HOME || code > DELETE || !(key = moves[code - HOME]))
		return 0;
	if (held || key < 'A')
		*at++ = key < 'A' ? key : '1';
	if (held) {
		*at++ = ';';
		*at++ = '1' + held;
	}
	*at++ = key < 'A' ? '~' : key;
	wire_text(out, text, at - text);
	return 1;
}

static int press(u8 code)
{
	u8 key = code & ~UP, again = down[key], shift;

	if (code == EXTENDED) {
		extended = 1;
		return 0;
	}
	if (extended) {
		extended = 0;
		if (key == CONTROL)
			down[CONTROL] = code == key;
		return move(code);
	}
	down[key] = code == key;
	if (code != key)
		return 0;
	if (key == CAPS && !again)
		caps = !caps;
	if (key >= sizeof lower)
		return 0;
	shift = down[LEFT] || down[RIGHT];
	if (lower[key] >= 'a' && lower[key] <= 'z') {
		if (down[CONTROL])
			return type(lower[key] & 31);
		shift ^= caps;
	}
	if (key == TAB && shift) {
		wire_text(out, "\033[Z", 3);
		return 1;
	}
	return type(shift ? upper[key] : lower[key]);
}

static long within(long n, long end)
{
	return n < 0 ? 0 : n < end ? n : end - 1;
}

static int point(long x, long y, int buttons, int turned)
{
	wire_number(mouse_x, x);
	wire_number(mouse_y, y);
	if (buttons != button->now.number)
		wire_number(button, buttons);
	if (turned)
		wire_number(wheel, turned);
	return 1;
}

static int touch(void)
{
	u32 words[WORDS];

	vmware(COUNT, 0, words);
	if ((words[0] & 0xFFFF) < WORDS)
		return 0;
	vmware(TAKE, WORDS, words);
	return point((u64)words[1] * screen.width >> 16, (u64)words[2] * screen.height >> 16,
		(words[0] >> 5 & 1) | (words[0] >> 3 & 2) | (words[0] >> 1 & 4), words[3]);
}

static int roll(u8 byte)
{
	static u8 packet[3];
	static long x, y, count;

	if (!count && (byte & START_BITS) != STARTS)
		return 0;
	packet[count++] = byte;
	if (count < 3)
		return 0;
	count = 0;
	x = within(x + packet[1] - (packet[0] << 4 & 256), screen.width);
	y = within(y - packet[2] + (packet[0] << 3 & 256), screen.height);
	return point(x, y, packet[0] & 7, 0);
}

int keys_feed(void)
{
	while (!booting && first != last) {
		u16 code = codes[first % WAITING_CODES];
		int touched = direct && code > 255 && touch();

		first += !touched;
		if (touched || (code < 256 ? press(code) : !direct && roll(code))) {
			settle();
			return 1;
		}
	}
	return 0;
}

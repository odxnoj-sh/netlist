#include "net.h"

enum { CHANNEL = 0x40, MODE = 0x43, RATE = 0x34, DIVISOR = 1193182 / HERTZ, TURN = 4000000 };
enum { CMOS = 0x70, SECONDS = 0, MINUTES = 2, HOURS = 4, DAY = 7, MONTH, YEAR, FORMAT = 11, BINARY = 4 };

long turns, ticks;
static u64 last, rest;
static struct wire *time, *date, *seconds;

static u8 cmos(u8 at)
{
	port_out(CMOS, at);
	return port_in(CMOS + 1);
}

static void read_time(char *to)
{
	static const u8 parts[6] = { YEAR, MONTH, DAY, HOURS, MINUTES, SECONDS };
	int binary = cmos(FORMAT) & BINARY;

	for (int i = 0; i < 6; i++) {
		u8 value = cmos(parts[i]);

		if (binary)
			value = value / 10 << 4 | value % 10;
		*to++ = '0' + (value >> 4);
		*to++ = '0' + (value & 15);
		*to++ = i < 3 ? '-' : ':';
	}
}

static void show_time(void)
{
	char now[20] = "20", again[18];

	do {
		read_time(now + 2);
		read_time(again);
	} while (memcmp(now + 2, again, sizeof again));
	wire_text(date, now, 10);
	wire_text(time, now + 11, 8);
}

void time_start(void)
{
	seconds = end_make("seconds", OUT | INT | LEVEL, "clock", 0)->wire;
	time = end_make("time", OUT | TEXT | LEVEL, "clock", 0)->wire;
	date = end_make("date", OUT | TEXT | LEVEL, "clock", 0)->wire;
	show_time();
	settle();
	port_out(MODE, RATE);
	port_out(CHANNEL, DIVISOR & 0xFF);
	port_out(CHANNEL, DIVISOR >> 8);
	listen(0);
}

void time_tick(void)
{
	u64 now = cpu_cycles();

	if (now - last > TURN) {
		last = now;
		turns++;
		program_tick();
	}
	serial_read();
	keys_feed();
	serial_feed();
	if (now > rest) {
		screen_draw();
		rest = 2 * cpu_cycles() - now;
	}
	if (++ticks % HERTZ == 0) {
		wire_number(seconds, ticks / HERTZ);
		show_time();
		settle();
	}
	if (ticks % (HERTZ / 10) == 0)
		system_tick();
}

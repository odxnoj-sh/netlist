#include "net.h"

enum {
	DATA = 0x3F8,
	DIVISOR = 0x3F8,
	INTERRUPTS = 0x3F9,
	FIFO = 0x3FA,
	LINE = 0x3FB,
	MODEM = 0x3FC,
	STATUS = 0x3FD,
	SCRATCH = 0x3FF,
};

enum { LATCH = 0x80, EIGHT_BITS = 3, CONNECTED = 0xB, BOTH = 3 };
enum { FULL = 1, READY_TO_SEND = 0x20, DELETE = 127, BURST = 16 };

static struct wire *in;
static struct end *out;
static int present;
static u8 typed[PAGE];
static u32 count;

void serial_start(void)
{
	port_out(SCRATCH, 0x5A);
	present = port_in(SCRATCH) == 0x5A;
	if (!present)
		return;
	in = end_make("serial", OUT | TEXT | EVENT, "serial", 0)->wire;
	out = end_make("print", IN | TEXT | EVENT, "serial", 0);
	port_out(LINE, LATCH);
	port_out(DIVISOR, 1);
	port_out(DIVISOR + 1, 0);
	port_out(LINE, EIGHT_BITS);
	port_out(FIFO, 1);
	port_out(MODEM, CONNECTED);
	port_out(INTERRUPTS, BOTH);
	listen(4);
}

void serial_read(void)
{
	if (!present)
		return;
	port_in(FIFO);
	while (count < sizeof typed && port_in(STATUS) & FULL) {
		u8 c = port_in(DATA);

		typed[count++] = c == '\r' ? '\n' : c == DELETE ? '\b' : c;
	}
}

static int is_crowded(void)
{
	for (struct end *end = in->ends; end; end = end->next)
		if (end->count > QUEUE / 2 && end->program->ticks < PATIENCE)
			return 1;
	return 0;
}

int serial_feed(void)
{
	if (booting || !count || is_crowded())
		return 0;
	wire_text(in, typed, count);
	count = 0;
	settle();
	serial_read();
	return 1;
}

void serial_send(void)
{
	struct text *text = present ? out->reading.text : 0;

	if (!present || !(port_in(STATUS) & READY_TO_SEND))
		return;
	if (!text || out->at == text->length) {
		if (!end_next(out))
			return;
		text = out->reading.text;
	}
	for (int i = 0; i < BURST && out->at < text->length; i++)
		port_out(DATA, text->bytes[out->at++]);
}

void serial_put(u8 c)
{
	if (!present)
		return;
	while (!(port_in(STATUS) & READY_TO_SEND))
		;
	port_out(DATA, c);
}

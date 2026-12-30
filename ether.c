#include "net.h"

enum { NETWORK = 0x020000, INTEL = 0x8086 };
enum { CONTROL = 0, NO_INTERRUPTS = 0xD8 / 4, HEAR = 0x100 / 4, SPEAK = 0x400 / 4, GAPS = 0x410 / 4, GROUPS = 0x5200 / 4, OWN_ADDRESS = 0x5400 / 4 };
enum { IN_RING = 0x2800 / 4, OUT_RING = 0x3800 / 4, RING_SIZE = 2, HEAD = 4, TAIL = 6 };
enum { LINK_UP = 1 << 6, RESET = 1 << 26, HEAR_ALL = 0x04008002, SPEAK_ALL = 0x0003F0FA, USUAL_GAPS = 0x0060200A };
enum { SLOTS = 64, BUFFER = 2048, FRAME = 1514, READY_NOW = 1, WHOLE = 0x0B, TRIES = 1000 };

struct slot {
	u64 at;
	u16 length;
	u8 sum, how, status, more;
	u16 last;
};

static _Alignas(PAGE) volatile struct slot in[SLOTS], outs[SLOTS];
static volatile u32 *registers;
static u8 *buffers;
static struct wire *heard;
static struct end *spoken;
static u32 taken, sent;

static void start_ring(int ring, volatile struct slot *slots, u8 *from)
{
	for (int i = 0; i < SLOTS; i++)
		slots[i] = (struct slot){ .at = (u64)(from + i * BUFFER), .status = slots == outs };
	registers[ring] = (u64)slots;
	registers[ring + 1] = (u64)slots >> 32;
	registers[ring + RING_SIZE] = SLOTS * sizeof *slots;
	registers[ring + HEAD] = 0;
	registers[ring + TAIL] = slots == in ? SLOTS - 1 : 0;
}

static void show_address(void)
{
	char text[18], *at = text;

	for (int i = 0; i < 6; i++) {
		u8 byte = registers[OWN_ADDRESS + i / 4] >> i % 4 * 8;
		static const char hex[] = "0123456789abcdef";

		*at++ = hex[byte >> 4];
		*at++ = hex[byte & 15];
		*at++ = ':';
	}
	wire_text(end_make("ether.address", OUT | TEXT | LEVEL, "ether", 0)->wire, text, sizeof text - 1);
}

void ether_start(void)
{
	u32 function = pci_find(NETWORK, 0);
	int tries = TRIES;

	if (!function || (pci(function, 0) & 0xFFFF) != INTEL || !(buffers = take(2 * SLOTS * BUFFER / PAGE)))
		return;
	registers = pci_open(function);
	registers[CONTROL] |= RESET;
	do
		port_in(0x80);
	while (registers[CONTROL] & RESET && --tries);
	if (!tries) {
		registers = 0;
		return;
	}
	registers[NO_INTERRUPTS] = ~0u;
	registers[CONTROL] |= LINK_UP;
	for (int i = 0; i < 128; i++)
		registers[GROUPS + i] = 0;
	start_ring(IN_RING, in, buffers);
	start_ring(OUT_RING, outs, buffers + SLOTS * BUFFER);
	registers[GAPS] = USUAL_GAPS;
	registers[SPEAK] = SPEAK_ALL;
	registers[HEAR] = HEAR_ALL;
	heard = end_make("ether.in", OUT | TEXT | EVENT, "ether", 0)->wire;
	spoken = end_make("ether.out", IN | TEXT | EVENT, "ether", 0);
	show_address();
	settle();
}

static int has_room(void)
{
	for (struct end *end = heard->ends; end; end = end->next)
		if (end->how & IN && end->count >= QUEUE - 1)
			return 0;
	return 1;
}

static void hear(void)
{
	volatile struct slot *slot = in + taken % SLOTS;

	while (slot->status & READY_NOW && has_room()) {
		wire_text(heard, buffers + taken % SLOTS * BUFFER, slot->length < BUFFER ? slot->length : BUFFER);
		settle();
		slot->status = 0;
		registers[IN_RING + TAIL] = taken++ % SLOTS;
		slot = in + taken % SLOTS;
	}
}

static void speak(void)
{
	volatile struct slot *slot = outs + sent % SLOTS;

	while (slot->status & READY_NOW && end_next(spoken)) {
		struct text *frame = spoken->reading.text;

		if (frame->length > FRAME)
			continue;
		memcpy(buffers + (SLOTS + sent % SLOTS) * BUFFER, frame->bytes, frame->length);
		slot->length = frame->length;
		slot->status = 0;
		slot->how = WHOLE;
		registers[OUT_RING + TAIL] = ++sent % SLOTS;
		slot = outs + sent % SLOTS;
	}
}

void ether_run(void)
{
	if (!registers)
		return;
	speak();
	hear();
}

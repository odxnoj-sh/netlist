#include "net.h"

enum { CODE = 8, DATA = 16, USER_DATA = 27, USER_CODE = 35, TASK = 40 };
enum { GATE = 0x8E01, OPEN = 0x6000, ENABLED = 0x202 };
enum { PRESENT = 1, WRITE = 2, USER = 4, UNCACHED = 0x10, LARGE = 0x80, GIGABYTES = 64 };
enum { APIC = 0x1B, APIC_ON = 0xC00, EXTENDED = 0xC0000080, SYSCALL = 1 };
enum { MONITOR = 2, EMULATE = 4, SWITCHED = 8, PHYSICAL = 0x20, VECTORS = 0x600 };
enum { FIRST = 0x20, SECOND = 0xA0, SETUP = 0x11, ACK = 0x20 };
enum { LINES = 32, CLOCK = LINES, KEYS, SERIAL = LINES + 4, MOUSE = LINES + 12, CALL = LINES + 16, GATES };

struct gate {
	u16 low, selector, flags, middle;
	u32 high, zero;
};

struct table {
	u16 limit;
	u64 base;
} __attribute__((packed));

struct task {
	u32 none;
	u64 rings[4], stacks[8];
	u32 ports;
} __attribute__((packed));

extern const char __ImageBase[];

static u64 segments[7] = {
	0, 0x00AF9B000000FFFF, 0x00CF93000000FFFF, 0x00CFF3000000FFFF, 0x00AFFB000000FFFF
};
static struct gate gates[GATES];
static struct task task = { .ports = sizeof task << 16 };
static _Alignas(16) struct frame idle;
static u64 *current;
static u8 *loaded;
static _Alignas(4096) u64 top[512];
static _Alignas(4096) u64 regions[512];
static _Alignas(4096) u64 pages[GIGABYTES + 1][512];

u8 port_in(u16 port)
{
	u8 value;

	__asm__ volatile("inb %1, %0" : "=a"(value) : "Nd"(port));
	return value;
}

void port_out(u16 port, u8 value)
{
	__asm__ volatile("outb %0, %1" :: "a"(value), "Nd"(port));
}

u32 port_in32(u16 port)
{
	u32 value;

	__asm__ volatile("inl %1, %0" : "=a"(value) : "Nd"(port));
	return value;
}

void port_out32(u16 port, u32 value)
{
	__asm__ volatile("outl %0, %1" :: "a"(value), "Nd"(port));
}

static _Noreturn void halt(void)
{
	for (;;)
		__asm__ volatile("hlt");
}

void print(char *text)
{
	screen_print(text);
	while (*text)
		serial_put(*text++);
}

static _Noreturn void broken(struct frame *frame)
{
	char number[24];

	print("cpu: fault 0x");
	print(digits(number + sizeof number, frame->vector, 16));
	print(" at 0x");
	print(digits(number + sizeof number, frame->address - (u64)__ImageBase, 16));
	print("\n");
	halt();
}

_Noreturn void interrupt(struct frame *frame)
{
	if (frame->vector < LINES && frame->code == CODE)
		broken(frame);
	if (frame->vector < LINES)
		program_fault(frame);
	else if (frame->vector == CALL)
		program_call(frame);
	else {
		port_out(SECOND, ACK);
		port_out(FIRST, ACK);
	}
	if (frame->vector == CLOCK)
		time_tick();
	if (frame->vector == KEYS || frame->vector == MOUSE)
		keys_read();
	if (frame->vector == SERIAL)
		serial_read();
	program_run();
}

void frame_start(struct frame *frame, u64 address, u64 stack)
{
	frame->address = address;
	frame->code = USER_CODE;
	frame->flags = ENABLED;
	frame->stack = stack;
	frame->data = USER_DATA;
}

static void use(u64 *space)
{
	if (space == current)
		return;
	current = space;
	__asm__ volatile("mov %0, %%cr3" :: "r"(space) : "memory");
}

void cpu_no_reals(u8 *reals)
{
	const u16 control = 0x37F;
	const u32 vectors = 0x1F80;

	memcpy(reals, &control, sizeof control);
	memcpy(reals + 24, &vectors, sizeof vectors);
	if (loaded == reals)
		loaded = 0;
}

void cpu_reals(u8 *from)
{
	if (from == loaded)
		return;
	if (loaded)
		__asm__ volatile("fxsave (%0)" :: "r"(loaded) : "memory");
	__asm__ volatile("fxrstor (%0)" :: "r"(from) : "memory");
	loaded = from;
}

_Noreturn void cpu_run(struct frame *frame, u64 *space)
{
	use(space);
	task.stacks[0] = (u64)(frame + 1);
	resume(frame);
}

_Noreturn void cpu_idle(void)
{
	frame_start(&idle, (u64)halt, (u64)(&idle + 1));
	idle.code = CODE;
	idle.data = DATA;
	cpu_run(&idle, top);
}

static u64 *table_at(u64 entry)
{
	return (u64 *)(entry & ~(u64)(PAGE - 1));
}

static u64 *clean_page(void)
{
	u64 *page = take(1);

	return page ? memset(page, 0, PAGE) : 0;
}

u64 *space_make(void)
{
	u64 *space = clean_page();

	if (space)
		space[0] = top[0];
	return space;
}

void *space_add(u64 *space, u64 address)
{
	u64 *table = space;

	for (int shift = 39; shift >= 12; shift -= 9) {
		u64 *entry = table + (address >> shift & 511);

		if (!*entry)
			*entry = (u64)clean_page();
		if (!*entry)
			return 0;
		*entry |= USER | WRITE | PRESENT;
		table = table_at(*entry);
	}
	return table;
}

static void free_tables(u64 *table, int levels)
{
	for (int i = 0; levels && i < 512; i++)
		if (table[i])
			free_tables(table_at(table[i]), levels - 1);
	give(table, 1);
}

void space_free(u64 *space)
{
	use(top);
	space[0] = 0;
	free_tables(space, 4);
}

static void map_memory(void)
{
	for (u64 i = 0; i < GIGABYTES * 512; i++)
		pages[i / 512][i % 512] = i << 21 | LARGE | WRITE | PRESENT;
	for (int i = 0; i <= GIGABYTES; i++)
		regions[i] = (u64)pages[i] | WRITE | PRESENT;
	top[0] = (u64)regions | WRITE | PRESENT;
	use(top);
}

volatile u32 *cpu_map(u64 physical)
{
	static int slot;
	u64 offset = physical % (1 << 21);

	pages[GIGABYTES][slot] = (physical - offset) | UNCACHED | LARGE | WRITE | PRESENT;
	return (u32 *)(((u64)GIGABYTES << 30) + ((u64)slot++ << 21) + offset);
}

static void set_gates(void)
{
	struct table table = { sizeof gates - 1, (u64)gates };

	for (int i = 0; i < GATES; i++) {
		u64 entry = (u64)entries[i];

		gates[i] = (struct gate){
			.low = entry,
			.selector = CODE,
			.flags = i == CALL ? GATE | OPEN : GATE,
			.middle = entry >> 16,
			.high = entry >> 32,
		};
	}
	__asm__ volatile("lidt %0" :: "m"(table) : "memory");
}

static void set_segments(void)
{
	struct table table = { sizeof segments - 1, (u64)segments };
	u64 base = (u64)&task;

	segments[5] = (base & 0xFFFFFF) << 16 | (base >> 24 & 0xFF) << 56 | 0x890000000000 | (sizeof task - 1);
	segments[6] = base >> 32;
	__asm__ volatile("lgdt %0" :: "m"(table) : "memory");
	__asm__ volatile("ltr %w0" :: "r"(TASK));
}

static void clear_bits(u32 number, u32 bits)
{
	u32 low, high;

	__asm__ volatile("rdmsr" : "=a"(low), "=d"(high) : "c"(number));
	__asm__ volatile("wrmsr" :: "a"(low & ~bits), "d"(high), "c"(number));
}

static void restrict_programs(void)
{
	u64 control;

	clear_bits(EXTENDED, SYSCALL);
	__asm__ volatile("mov %%cr0, %0" : "=r"(control));
	__asm__ volatile("mov %0, %%cr0" :: "r"((control & ~(u64)(EMULATE | SWITCHED)) | MONITOR));
	__asm__ volatile("mov %0, %%cr4" :: "r"((u64)PHYSICAL | VECTORS));
}

static void set_lines(u16 port, u8 first, u8 link)
{
	port_out(port, SETUP);
	port_out(port + 1, first);
	port_out(port + 1, link);
	port_out(port + 1, 1);
	port_out(port + 1, 0xFF);
}

void listen(int line)
{
	u16 port = line < 8 ? FIRST + 1 : SECOND + 1;

	port_out(port, port_in(port) & ~(1 << line % 8));
}

void cpu_start(void)
{
	__asm__ volatile("cli");
	set_segments();
	map_memory();
	set_gates();
	restrict_programs();
	clear_bits(APIC, APIC_ON);
	set_lines(FIRST, LINES, 4);
	set_lines(SECOND, LINES + 8, 2);
}

u64 cpu_cycles(void)
{
	u32 low, high;

	__asm__ volatile("rdtsc" : "=a"(low), "=d"(high));
	return (u64)high << 32 | low;
}

static void identify(u32 leaf, u32 *to)
{
	__asm__ volatile("cpuid" : "=a"(to[0]), "=b"(to[1]), "=c"(to[2]), "=d"(to[3]) : "a"(leaf), "c"(0));
}

int cpu_is_virtual(void)
{
	u32 features[4];

	identify(1, features);
	return features[2] >> 31;
}

void vmware(u32 command, u32 value, u32 *to)
{
	__asm__ volatile("in %%dx, %%eax" : "=a"(to[0]), "=b"(to[1]), "=c"(to[2]), "=d"(to[3])
		: "a"(0x564D5868), "b"(value), "c"(command), "d"(0x5658));
}

char *cpu_name(void)
{
	static u32 name[13];
	char *s = (char *)name;

	for (u32 i = 0; i < 3; i++)
		identify(0x80000002 + i, name + i * 4);
	for (u64 n = strlen(s); n && s[n - 1] == ' '; n--)
		s[n - 1] = 0;
	while (*s == ' ')
		s++;
	return s;
}

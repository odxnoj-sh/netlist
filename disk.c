#include "net.h"

enum { ADDRESS = 0xCF8, DATA = 0xCFC, CLASS = 0x010802, NOBODY = 0xFFFFFFFF };
enum { COMMAND = 4, MASTER = 6, BAR = 0x10, WIDE_BAR = 4, LONGEST_TRANSFER = 77, PROTECTED = 450, GUARD = 0xEE };
enum { CONFIGURE = 5, STATUS = 7, SIZES = 9, SUBMISSIONS = 10, COMPLETIONS = 12, DOORBELLS = 1024 };
enum { ENABLE = 0x460001, ENABLED = 1, PHASE = 1 << 16, SLOTS = 64, ADMIN = 0, IO = 1, SECONDS = 5 };
enum { FLUSH = 0, WRITE = 1, READ = 2, NEW_SUBMISSIONS = 1, NEW_COMPLETIONS = 5, IDENTIFY = 6 };

struct command {
	u32 what, space, none[4];
	u64 page, more;
	u32 words[6];
};

struct answer {
	u32 none[3], status;
};

const u64 disk_ours[2] = { 0x42A38FC554F90043, 0x75AB11E1E2FC61B3 };
static _Alignas(PAGE) volatile struct command commands[2][SLOTS];
static _Alignas(PAGE) volatile struct answer answers[2][PAGE / sizeof(struct answer)];
static _Alignas(PAGE) u8 page[PAGE];
static _Alignas(PAGE) u64 list[PAGE / sizeof(u64)];
static volatile u32 *registers, *disks[DISKS];
static u32 sent[2], stride, shift;
static u64 first;
u64 disk_blocks;
int disk_count;

u32 pci(u32 function, u32 at)
{
	port_out32(ADDRESS, 1u << 31 | function << 8 | at);
	return port_in32(DATA);
}

u32 pci_find(u32 class, u32 function)
{
	for (; function < 65536; function++)
		if (pci(function, 0) == NOBODY)
			function |= function & 7 ? 0 : 7;
		else if (pci(function, 8) >> 8 == class)
			return function;
	return 0;
}

volatile u32 *pci_open(u32 function)
{
	u32 low = pci(function, BAR);

	port_out32(ADDRESS, 1u << 31 | function << 8 | COMMAND);
	port_out32(DATA, MASTER);
	return cpu_map((low & WIDE_BAR ? (u64)pci(function, BAR + 4) << 32 : 0) | (low & ~15u));
}

static int broken(char *text)
{
	registers = 0;
	disk_blocks = 0;
	system_trouble(text);
	return 0;
}

static int until(volatile u32 *status, u32 mask, u32 value)
{
	for (u32 tries = SECONDS * 1000000; tries; tries--) {
		if ((*status & mask) == value)
			return 1;
		port_in(0x80);
	}
	return broken("nvme: timeout");
}

static int send(int queue, struct command command)
{
	u32 slot = sent[queue] % SLOTS, phase = sent[queue] / SLOTS & 1 ? 0 : PHASE, next = ++sent[queue] % SLOTS;
	volatile struct answer *answer = &answers[queue][slot];

	if (!registers)
		return 0;
	commands[queue][slot] = command;
	registers[DOORBELLS + 2 * queue * stride] = next;
	if (!until(&answer->status, PHASE, phase))
		return 0;
	registers[DOORBELLS + (2 * queue + 1) * stride] = next;
	return answer->status >> 17 ? broken("nvme: error") : 1;
}

static int transfer(int what, u64 sector, void *page, u32 pages)
{
	for (u32 i = 1; i < pages; i++)
		list[i - 1] = (u64)page + i * PAGE;
	return send(IO, (struct command){
		.what = what, .space = 1, .page = (u64)page, .more = pages > 2 ? (u64)list : pages > 1 ? *list : 0,
		.words = { sector, sector >> 32, (pages * PAGE >> shift) - 1 }
	});
}

int disk_transfer(int writes, u64 sector, void *bytes, u32 pages)
{
	return transfer(writes ? WRITE : READ, sector, bytes, pages);
}

int disk_read(u64 block, void *page)
{
	return block < disk_blocks && transfer(READ, first + block * (PAGE >> shift), page, 1);
}

int disk_write(u64 block, void *page)
{
	return block < disk_blocks && transfer(WRITE, first + block * (PAGE >> shift), page, 1);
}

int disk_flush(void)
{
	return send(IO, (struct command){ .what = FLUSH, .space = 1 });
}

static int enable(void)
{
	stride = 1 << (registers[1] & 15);
	registers[CONFIGURE] = 0;
	if (!until(registers + STATUS, ENABLED, 0))
		return 0;
	registers[SIZES] = (SLOTS - 1) << 16 | (SLOTS - 1);
	registers[SUBMISSIONS] = (u64)commands[ADMIN];
	registers[SUBMISSIONS + 1] = (u64)commands[ADMIN] >> 32;
	registers[COMPLETIONS] = (u64)answers[ADMIN];
	registers[COMPLETIONS + 1] = (u64)answers[ADMIN] >> 32;
	registers[CONFIGURE] = ENABLE;
	return until(registers + STATUS, ENABLED, ENABLED);
}

static int make_queues(void)
{
	u32 size = (SLOTS - 1) << 16 | IO;

	return send(ADMIN, (struct command){ .what = NEW_COMPLETIONS, .page = (u64)answers[IO], .words = { size, 1 } }) &&
		send(ADMIN, (struct command){ .what = NEW_SUBMISSIONS, .page = (u64)commands[IO], .words = { size, IO << 16 | 1 } });
}

static struct disk identify(void)
{
	u32 pages;

	if (!send(ADMIN, (struct command){ .what = IDENTIFY, .page = (u64)page, .words = { 1 } }))
		return (struct disk){ 0 };
	pages = page[LONGEST_TRANSFER] && page[LONGEST_TRANSFER] < 5 ? 1 << page[LONGEST_TRANSFER] : 32;
	if (!send(ADMIN, (struct command){ .what = IDENTIFY, .space = 1, .page = (u64)page }))
		return (struct disk){ 0 };
	shift = page[128 + 4 * (page[26] & 15) + 2];
	return shift >= 9 && shift <= 12 ? (struct disk){ *(u64 *)page, shift, pages } : (struct disk){ 0 };
}

struct disk disk_use(int n)
{
	if (registers) {
		registers[CONFIGURE] = 0;
		until(registers + STATUS, ENABLED, 0);
	}
	memset((void *)answers, 0, sizeof answers);
	sent[ADMIN] = sent[IO] = 0;
	disk_blocks = 0;
	registers = disks[n];
	return enable() && make_queues() ? identify() : (struct disk){ 0 };
}

int disk_find(struct disk disk)
{
	u64 *header = (u64 *)page, at;
	u32 count, size;

	if (!transfer(READ, 0, page, 1) || page[PROTECTED] != GUARD || !transfer(READ, 1, page, 1) || memcmp(page, "EFI PART", 8))
		return 0;
	at = header[9];
	count = header[10];
	size = header[10] >> 32;
	if (size != sizeof(struct partition) || count > 1024)
		return 0;
	for (u32 i = 0; i < count; i++) {
		struct partition *entry = (struct partition *)page + i % (PAGE / size);

		if (i % (PAGE / size) == 0 && !transfer(READ, at + i / (PAGE / size) * (PAGE >> shift), page, 1))
			return 0;
		if (!memcmp(entry->type, disk_ours, sizeof disk_ours) && entry->first <= entry->last && entry->last < disk.sectors) {
			first = entry->first;
			disk_blocks = (entry->last - first + 1) >> (12 - shift);
			return 1;
		}
	}
	return 0;
}

void disk_start(void)
{
	for (u32 function = 0; disk_count < DISKS && (function = pci_find(CLASS, function)); function++)
		disks[disk_count++] = pci_open(function);
}

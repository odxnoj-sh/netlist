#include "net.h"

enum { MEGA = 1 << 20, LEAST = 4, MOST = 64, ENTRIES = 128, CLUSTERS = 65600, RESERVED = 32, SPARE = 6, ROOT = 2, FILE = 5, NAME_SIZE = 11 };
enum { FOLDER = 0x10, PLAIN_FILE = 0x20, SOME_DAY = 0x21, LAST = 0x0FFFFFFF };
enum { EMPTY, WHOLE, NAMES, OTHER, BROKEN };

struct table {
	char magic[8];
	u32 version, size, sum, none;
	u64 here, other, first, last, id[2], entries;
	u32 count, width, entries_sum;
};

static const u64 system_type[2] = { 0x11D2F81FC12A7328, 0x3BC93EC9A0004BBA };
static _Alignas(PAGE) u8 page[PAGE];
static int kept = -1;
static struct wire *answer;
static struct end *asked;

static void store(u8 *at, u64 n, int size)
{
	for (; size--; n >>= 8)
		*at++ = n;
}

static u32 sum(const void *bytes, u64 n)
{
	u32 sum = ~0u;

	for (const u8 *b = bytes; n--; b++) {
		sum ^= *b;
		for (int i = 0; i < 8; i++)
			sum = sum >> 1 ^ (sum & 1 ? 0xEDB88320 : 0);
	}
	return ~sum;
}

static void name(u64 *id)
{
	static u64 seed;

	for (int i = 0; i < 2; i++)
		id[i] = seed = (seed ^ cpu_cycles()) * 6364136223846793005 + 1442695040888963407;
	id[0] = (id[0] & ~(15ul << 52)) | 4ul << 52;
	id[1] = (id[1] & ~0xC0ul) | 0x80;
}

static u64 table_sectors(struct disk disk)
{
	return CLUSTERS * 4 / (1u << disk.shift) + 1;
}

static u64 system_megas(struct disk disk)
{
	return ((RESERVED + 2 * table_sectors(disk) + CLUSTERS) << disk.shift) / MEGA + 1;
}

static int plan(struct disk disk, struct partition *entries)
{
	u64 mega = MEGA >> disk.shift, size = system_megas(disk), room = disk.sectors / mega;

	if (room < 1 + size + LEAST + 1)
		return 0;
	room -= 1 + size + 1;
	room = room < MOST ? room : MOST;
	memset(entries, 0, 2 * sizeof *entries);
	memcpy(entries[0].type, system_type, sizeof system_type);
	entries[0].first = mega;
	entries[0].last = (1 + size) * mega - 1;
	memcpy(entries[1].type, disk_ours, sizeof disk_ours);
	entries[1].first = entries[0].last + 1;
	entries[1].last = entries[0].last + room * mega;
	return 1;
}

static int is_clear(u64 from, u64 to, struct disk disk)
{
	u64 *base = take(disk.pages);
	int clear = base != 0;

	for (; clear && from < to; from += disk.pages * PAGE >> disk.shift) {
		clear = disk_transfer(0, from, base, disk.pages);
		for (u64 i = 0; clear && i < disk.pages * PAGE / sizeof *base; i++)
			clear = !base[i];
	}
	if (base)
		give(base, disk.pages);
	return clear;
}

static int look(struct disk disk)
{
	u64 step = PAGE >> disk.shift, mega = MEGA >> disk.shift, end = disk.sectors - mega, most = (1 + system_megas(disk) + MOST) * mega;
	struct partition wanted[2], *found = (struct partition *)(page + (2 << disk.shift) % PAGE);

	if (!disk.sectors)
		return BROKEN;
	if (disk_find(disk)) {
		if (!plan(disk, wanted) || !disk_transfer(0, 2 / step * step, page, 1))
			return NAMES;
		for (int i = 0; i < 2; i++)
			if (memcmp(found[i].type, wanted[i].type, sizeof found->type) || found[i].first != wanted[i].first || found[i].last != wanted[i].last)
				return NAMES;
		return WHOLE;
	}
	if (disk.sectors < 2 * mega)
		return OTHER;
	return is_clear(0, most < end ? most : end, disk) && is_clear(end, disk.sectors, disk) ? EMPTY : OTHER;
}

static int write(u64 sector, const u8 *bytes, u64 pages, struct disk disk)
{
	for (u64 i = 0; i < pages; i += disk.pages)
		if (!disk_transfer(1, sector + i * (PAGE >> disk.shift), (u8 *)bytes + i * PAGE, pages - i < disk.pages ? pages - i : disk.pages))
			return 0;
	return disk_flush();
}

static void put_entry(u8 *at, const char *name, int kind, u32 cluster, u32 size)
{
	memcpy(at, name, NAME_SIZE);
	at[11] = kind;
	store(at + 16, SOME_DAY, 2);
	store(at + 18, SOME_DAY, 2);
	store(at + 20, cluster >> 16, 2);
	store(at + 24, SOME_DAY, 2);
	store(at + 26, cluster, 2);
	store(at + 28, size, 4);
}

static int put_system(struct disk disk, u64 first)
{
	u64 sector = 1u << disk.shift, table = table_sectors(disk), files = (itself_size + sector - 1) / sector;
	u64 data = RESERVED + 2 * table, pages = ((data + FILE - ROOT + files) * sector + PAGE - 1) / PAGE;
	u8 *base = take(pages), *folder = base + data * sector;
	int written;

	if (!base)
		return 0;
	memset(base, 0, pages * PAGE);
	memcpy(base, "\xEB\x58\x90NETLIST ", NAME_SIZE);
	store(base + 11, sector, 2);
	base[13] = 1;
	store(base + 14, RESERVED, 2);
	base[16] = 2;
	base[21] = 0xF8;
	store(base + 24, 63, 2);
	store(base + 26, 255, 2);
	store(base + 28, first, 4);
	store(base + 32, data + CLUSTERS, 4);
	store(base + 36, table, 4);
	store(base + 44, ROOT, 4);
	store(base + 48, 1, 2);
	store(base + 50, SPARE, 2);
	base[64] = 0x80;
	base[66] = 0x29;
	store(base + 67, cpu_cycles(), 4);
	memcpy(base + 71, "NO NAME    FAT32   ", 19);
	store(base + 510, 0xAA55, 2);
	store(base + sector, 0x41615252, 4);
	store(base + sector + 484, 0x61417272, 4);
	store(base + sector + 488, ~0ul, 8);
	store(base + sector + 508, 0xAA550000, 4);
	memcpy(base + SPARE * sector, base, 2 * sector);
	for (int i = 0; i < 2; i++) {
		u8 *chain = base + (RESERVED + i * table) * sector;

		store(chain, 0x0FFFFFF8, 4);
		for (u64 j = 1; j < FILE + files; j++)
			store(chain + 4 * j, j < FILE || j == FILE + files - 1 ? LAST : j + 1, 4);
	}
	put_entry(folder, "EFI        ", FOLDER, ROOT + 1, 0);
	folder += sector;
	put_entry(folder, ".          ", FOLDER, ROOT + 1, 0);
	put_entry(folder + 32, "..         ", FOLDER, 0, 0);
	put_entry(folder + 64, "BOOT       ", FOLDER, ROOT + 2, 0);
	folder += sector;
	put_entry(folder, ".          ", FOLDER, ROOT + 2, 0);
	put_entry(folder + 32, "..         ", FOLDER, ROOT + 1, 0);
	put_entry(folder + 64, "BOOTX64 EFI", PLAIN_FILE, FILE, itself_size);
	memcpy(folder + sector, itself, itself_size);
	written = write(first, base, pages, disk);
	give(base, pages);
	return written;
}

static void put_header(u8 *at, struct table table)
{
	table.sum = sum(&table, table.size);
	memcpy(at, &table, table.size);
}

static int put_table(struct disk disk, struct partition *entries)
{
	u64 step = PAGE >> disk.shift, width = ENTRIES * sizeof *entries, sectors = width >> disk.shift, pages = (1 + sectors + step) / step;
	struct table table = { .version = 1 << 16, .size = 92, .count = ENTRIES, .width = sizeof *entries };
	u8 *base = take(pages), *end = base + pages * PAGE;
	int written;

	if (!base)
		return 0;
	memset(base, 0, pages * PAGE);
	name(entries[0].id);
	name(entries[1].id);
	name(table.id);
	store(base + 446, 0x00020000, 4);
	store(base + 450, 0xFFFFFFEE, 4);
	store(base + 454, 1, 4);
	store(base + 458, disk.sectors - 1 < ~0u ? disk.sectors - 1 : ~0u, 4);
	store(base + 510, 0xAA55, 2);
	memcpy(base + (2 << disk.shift), entries, 2 * sizeof *entries);
	memcpy(table.magic, "EFI PART", 8);
	table.here = 1;
	table.other = disk.sectors - 1;
	table.first = 2 + sectors;
	table.last = disk.sectors - 2 - sectors;
	table.entries = 2;
	table.entries_sum = sum(base + (2 << disk.shift), width);
	put_header(base + (1 << disk.shift), table);
	written = write(0, base, pages, disk);
	memset(base, 0, pages * PAGE);
	memcpy(end - ((1 + sectors) << disk.shift), entries, 2 * sizeof *entries);
	table.here = disk.sectors - 1;
	table.other = 1;
	table.entries = disk.sectors - 1 - sectors;
	put_header(end - (1 << disk.shift), table);
	written = written && write(disk.sectors - pages * step, base, pages, disk);
	give(base, pages);
	return written;
}

static struct text *list(void)
{
	static const char *const says[] = { "empty", "netlist", "names only", "in use", "broken" };
	struct text *text = 0;

	for (int i = 0; i < disk_count; i++) {
		struct disk disk = disk_use(i);
		u64 megas = disk.sectors << disk.shift >> 20;

		text_number(&text, i + 1);
		text_say(&text, "  ");
		text_number(&text, megas < 10240 ? megas : megas / 1024);
		text_say(&text, megas < 10240 ? " MB  " : " GB  ");
		text_say(&text, says[look(disk)]);
		text_say(&text, "\n");
	}
	if (!text)
		text_say(&text, "no disks");
	return text;
}

static char *install(int n)
{
	struct partition entries[2];
	struct disk disk = disk_use(n);
	int state = look(disk);

	if (state == BROKEN)
		return "the disk does not work";
	if (state != EMPTY && state != WHOLE)
		return "the disk is not empty";
	if (!plan(disk, entries))
		return "the disk is too small";
	if ((state == EMPTY && !put_table(disk, entries)) || !put_system(disk, entries->first))
		return "the disk does not work";
	if (state == WHOLE)
		return 0;
	kept = n;
	disk_find(disk);
	log_start();
	log_open();
	return disk_blocks ? 0 : "the names do not fit";
}

static struct text *obey(long n)
{
	struct text *text = 0;
	char *why = "no such disk";

	if (n < 0 || n > disk_count) {
		text_say(&text, why);
		return text;
	}
	if (!disk_blocks)
		kept = -1;
	if (!n) {
		text = list();
	} else if ((why = itself_size ? install(n - 1) : "netlist can not read itself")) {
		text_say(&text, why);
	} else {
		text_say(&text, "installed on disk ");
		text_number(&text, n);
		text_say(&text, "\n");
	}
	if (kept < 0)
		disk_blocks = 0;
	else if (kept != n - 1)
		disk_find(disk_use(kept));
	return text;
}

void setup_start(void)
{
	asked = end_make("disk.ask", IN | INT | EVENT, "disk", 0);
	answer = end_make("disk.answer", OUT | TEXT | EVENT, "disk", 0)->wire;
	disk_start();
	for (int i = 0; i < disk_count && kept < 0; i++)
		if (disk_find(disk_use(i)))
			kept = i;
}

void setup_run(void)
{
	while (end_next(asked)) {
		wire_set(answer, (union value){ .text = obey(asked->reading.number) });
		settle();
	}
}

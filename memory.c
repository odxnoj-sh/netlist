#include "net.h"

enum { LOADER_CODE = 1, LOADER_DATA, BOOT_CODE, BOOT_DATA, CONVENTIONAL = 7, ACPI = 9, ACPI_KEPT = 10 };

struct region {
	u32 type, pad;
	u64 start, virtual, pages, attributes;
};

u64 ram, used, spare;
static const u64 lowest = 0x100000, highest = 0x1000000000;
static u64 *taken, limit, hint;

static struct region *next(struct region *region)
{
	u8 *at = region ? (u8 *)region + map.entry : (u8 *)map.bytes;

	return at + map.entry <= (u8 *)map.bytes + map.size ? (struct region *)at : 0;
}

static int usable(struct region *region)
{
	return (region->type == BOOT_CODE || region->type == BOOT_DATA || region->type == CONVENTIONAL) &&
		region->start >= lowest && region->start + region->pages * PAGE <= highest;
}

static void mark(u64 page, u64 count, int busy)
{
	for (; count--; page++)
		if (busy)
			taken[page / 64] |= 1ul << page % 64;
		else
			taken[page / 64] &= ~(1ul << page % 64);
}

void memory_start(void)
{
	struct region *region = 0;
	u64 size, end;

	while ((region = next(region))) {
		if (region->type <= CONVENTIONAL || region->type == ACPI || region->type == ACPI_KEPT)
			ram += region->type ? region->pages : 0;
		if (region->type == LOADER_CODE || region->type == LOADER_DATA)
			used += region->pages;
		end = region->start / PAGE + region->pages;
		if (usable(region) && end > limit)
			limit = end;
	}
	size = limit / 64 * 8 + 8;
	while ((region = next(region)) && !taken)
		if (usable(region) && region->pages * PAGE >= size)
			taken = (u64 *)region->start;
	memset(taken, 0xFF, size);
	for (region = 0; (region = next(region));)
		if (usable(region)) {
			mark(region->start / PAGE, region->pages, 0);
			spare += region->pages;
		}
	mark((u64)taken / PAGE, size / PAGE + 1, 1);
	spare -= size / PAGE + 1;
}

void *take(u64 count)
{
	u64 run = 0;

	if (count > 1 && spare < RESERVE + count)
		return 0;
	for (u64 page = hint; page < limit; page++) {
		run = taken[page / 64] >> page % 64 & 1 ? 0 : run + 1;
		if (run < count)
			continue;
		if (count == 1)
			hint = page;
		page -= count - 1;
		mark(page, count, 1);
		used += count;
		spare -= count;
		return (void *)(page * PAGE);
	}
	return 0;
}

void give(void *start, u64 count)
{
	u64 page = (u64)start / PAGE;

	mark(page, count, 0);
	used -= count;
	spare += count;
	if (page < hint)
		hint = page;
}

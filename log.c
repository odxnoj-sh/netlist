#include "net.h"

enum { MAGIC = 0x3273696C74656E, SEED = 0x811C9DC5, PRIME = 0x01000193 };

struct header {
	u64 magic, turn;
	u32 sum;
};

struct entry {
	u32 length, sum;
};

static _Alignas(PAGE) u8 tail[PAGE], page[PAGE];
static u8 record[LONGEST + PAGE];
static u64 length, half, base, at, turn;
static int moving, full, behind;

static u32 sum(const void *bytes, u64 n)
{
	u32 sum = (SEED ^ turn) * PRIME;

	for (const u8 *b = bytes; n--; b++)
		sum = (sum ^ *b) * PRIME;
	return sum;
}

static void write(const void *bytes, u64 n)
{
	for (const u8 *b = bytes; n--; b++) {
		tail[at++ % PAGE] = *b;
		if (at % PAGE)
			continue;
		disk_write(base + at / PAGE - 1, tail);
		memset(tail, 0, PAGE);
	}
}

static int append(void)
{
	struct entry entry = { length, sum(record, length) };

	if (at + sizeof entry + length >= half * PAGE)
		return 0;
	write(&entry, sizeof entry);
	write(record, length);
	return 1;
}

static void sync(void)
{
	disk_write(base + at / PAGE, tail);
	disk_flush();
}

static void seal(void)
{
	struct header header = { MAGIC, turn, sum(0, 0) };

	sync();
	disk_read(base, page);
	memcpy(page, &header, sizeof header);
	disk_write(base, page);
	disk_flush();
	if (at < PAGE)
		memcpy(tail, &header, sizeof header);
}

static int move(void)
{
	u64 from = base, end = at;

	base = from ? 0 : half;
	at = sizeof(struct header);
	memset(tail, 0, PAGE);
	turn++;
	full = 0;
	moving = 1;
	system_save();
	moving = 0;
	if (!full) {
		seal();
		return 1;
	}
	base = from;
	at = end;
	turn--;
	disk_read(base + at / PAGE, tail);
	return 0;
}

static int commit(void)
{
	if (moving) {
		full |= !append();
		return 1;
	}
	if (!disk_blocks || !turn || booting)
		return 1;
	if (!behind && append()) {
		sync();
		return 1;
	}
	behind = !move();
	return !behind;
}

static void add(const void *bytes, u64 n)
{
	memcpy(record + length, bytes, n);
	length += n;
}

static void add_head(char kind, char *name, char *other, u32 code)
{
	length = 0;
	add(&kind, 1);
	add(name, strlen(name) + 1);
	add(other, strlen(other) + 1);
	add(&code, sizeof code);
}

int log_statement(struct statement *statement)
{
	u32 code = statement->end - statement->code;

	add_head(statement->kind, statement->name, statement->other, code);
	add(statement->code, code);
	add(statement->source, strlen(statement->source) + 1);
	return commit();
}

int log_value(struct wire *wire)
{
	char kind = wire->made ? '=' : 'r';
	u32 n = wire->how & TEXT && rule_of(wire) ? 0 : value_size(wire->how, wire->now);

	if (wire->how & TEXT) {
		add_head(kind, wire->name, "", 1 + sizeof n + n);
		add("t", 1);
		add(&n, sizeof n);
		add(n ? wire->now.text->bytes : 0, n);
	} else {
		add_head(kind, wire->name, "", 1 + n);
		add("i", 1);
		add(&wire->now.number, n);
	}
	add("", 1);
	return commit();
}

static int fetch(void *to, u64 n)
{
	if (at + n >= half * PAGE)
		return 0;
	for (u8 *b = to; n--; at++) {
		if (at % PAGE == 0 && !disk_read(base + at / PAGE, tail))
			return 0;
		*b++ = tail[at % PAGE];
	}
	return 1;
}

struct text *log_next(void)
{
	struct entry entry;
	u64 from = at;

	if (!turn)
		return 0;
	if (fetch(&entry, sizeof entry) && entry.length && entry.length <= sizeof record &&
		fetch(record, entry.length) && entry.sum == sum(record, entry.length))
		return text_make(record, entry.length);
	at = from;
	disk_read(base + at / PAGE, tail);
	memset(tail + at % PAGE, 0, PAGE - at % PAGE);
	return 0;
}

void log_start(void)
{
	struct header *header = (struct header *)page;
	u64 newest = 0;

	half = disk_blocks / 2;
	for (u64 from = 0; half && from <= half; from += half) {
		if (!disk_read(from, page))
			continue;
		turn = header->turn;
		if (header->magic == MAGIC && header->sum == sum(0, 0) && turn > newest) {
			newest = turn;
			base = from;
		}
	}
	turn = newest;
	at = sizeof *header;
	if (turn && !disk_read(base, tail))
		turn = 0;
}

int log_open(void)
{
	if (turn)
		return 0;
	if (disk_blocks && !move())
		disk_blocks = 0;
	return 1;
}

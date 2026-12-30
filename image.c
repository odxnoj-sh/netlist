#include "net.h"
#include "image.h"

enum { MOST = 1280, EDGE = 16384, LIMIT = 48 << 20, STEP = 1 << 20, PAPER = 0xF4F4F0 };
enum { CODES = 4096, SYMBOLS = 288, PARTS = 3, TABLES = 4, DRY = 16 };

struct code {
	u16 counts[17], symbols[SYMBOLS];
};

struct part {
	int id, across, down, scale, wide, dc, ac, last;
	short *blocks;
};

static u8 *room;
static long size, spent;
static const u8 *at, *end;
static int held, left, dry;

static struct part parts[PARTS];
static struct code codes[2][TABLES];
static u16 scales[TABLES][64];
static int part_count, across, down, interval, skipped;
static const u8 zigzag[] = {
	0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
	35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63,
};

static void *need(long n)
{
	long from = spent;

	n = (n + 7) & ~7L;
	if (n > LIMIT - spent)
		return 0;
	for (; spent + n > size; size += STEP) {
		u8 *more = grow(STEP);

		if (!more)
			return 0;
		room = room ? room : more;
	}
	spent += n;
	return room + from;
}

void *image_room(long n)
{
	long before = spent;
	void *found = need(n);

	spent = before;
	return found;
}

void image_forget(void)
{
	spent = 0;
}

static int make(struct bitmap *to, long wide, long high)
{
	if (wide < 1 || high < 1 || wide > EDGE || high > EDGE || !(to->pixels = need(wide * high * sizeof *to->pixels)))
		return 0;
	to->wide = wide;
	to->high = high;
	for (long i = 0; i < wide * high; i++)
		to->pixels[i] = PAPER;
	return 1;
}

static u32 over(u32 color, int alpha)
{
	u32 mixed = 0;

	for (int shift = 0; shift < 24; shift += 8)
		mixed |= ((color >> shift & 255) * alpha + (PAPER >> shift & 255) * (255 - alpha)) / 255 << shift;
	return mixed;
}

static void bits_start(const u8 *from, const u8 *to)
{
	at = from;
	end = to;
	left = dry = 0;
}

static int low_bit(void)
{
	if (!left) {
		dry += at >= end;
		held = at < end ? *at++ : 0;
		left = 8;
	}
	return held >> (8 - left--) & 1;
}

static int low_bits(int n)
{
	int value = 0;

	for (int i = 0; i < n; i++)
		value |= low_bit() << i;
	return value;
}

static int high_bit(void)
{
	if (!left) {
		int stuffed = end - at > 1 && *at == 0xFF && !at[1];

		held = at < end && (*at != 0xFF || stuffed) ? *at : -1;
		dry += held < 0;
		at += held < 0 ? 0 : 1 + stuffed;
		held = held < 0 ? 0 : held;
		left = 8;
	}
	return held >> --left & 1;
}

static int high_bits(int n)
{
	int value = 0;

	while (n--)
		value = value << 1 | high_bit();
	return value;
}

static int fits(struct code *code)
{
	int space = 1;

	for (int i = 1; i < 17; i++)
		if ((space = space * 2 - code->counts[i]) < 0)
			return 0;
	return 1;
}

static int sort(struct code *code, const u8 *lengths, int n)
{
	u16 starts[17] = { 0 };

	memset(code, 0, sizeof *code);
	for (int i = 0; i < n; i++)
		code->counts[lengths[i]]++;
	code->counts[0] = 0;
	for (int i = 1; i < 17; i++)
		starts[i] = starts[i - 1] + code->counts[i - 1];
	for (int i = 0; i < n; i++)
		if (lengths[i])
			code->symbols[starts[lengths[i]]++] = i;
	return fits(code);
}

static int decode(struct code *code, int (*bit)(void))
{
	int value = 0, first = 0, index = 0;

	for (int i = 1; i < 17; i++) {
		int count = code->counts[i];

		value |= bit();
		if (value < first + count)
			return code->symbols[index + value - first];
		index += count;
		first = (first + count) * 2;
		value *= 2;
	}
	dry = DRY;
	return 0;
}

static int read_codes(struct code *letters, struct code *distances)
{
	static const u8 order[] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
	u8 lengths[SYMBOLS + 32] = { 0 };
	int letter_count = low_bits(5) + 257, distance_count = low_bits(5) + 1, count = low_bits(4) + 4, n = 0;

	for (int i = 0; i < count; i++)
		lengths[order[i]] = low_bits(3);
	if (letter_count > SYMBOLS || !sort(letters, lengths, 19))
		return 0;
	memset(lengths, 0, sizeof lengths);
	while (n < letter_count + distance_count && dry < DRY) {
		int symbol = decode(letters, low_bit), again = 1, value = symbol;

		if (symbol > 15) {
			value = symbol == 16 && n ? lengths[n - 1] : 0;
			again = symbol == 16 ? 3 + low_bits(2) : symbol == 17 ? 3 + low_bits(3) : 11 + low_bits(7);
		}
		while (again-- && n < letter_count + distance_count)
			lengths[n++] = value;
	}
	return sort(letters, lengths, letter_count) && sort(distances, lengths + letter_count, distance_count);
}

static long inflate(u8 *to, long most)
{
	static struct code letters, distances;
	long n = 0;
	int last = 0;

	while (!last && dry < DRY) {
		int kind;

		last = low_bit();
		kind = low_bits(2);
		if (kind == 0) {
			long length;

			left = 0;
			length = low_bits(16);
			low_bits(16);
			while (length-- && n < most && at < end)
				to[n++] = *at++;
			continue;
		}
		if (kind == 1) {
			u8 lengths[SYMBOLS];

			for (int i = 0; i < SYMBOLS; i++)
				lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
			sort(&letters, lengths, SYMBOLS);
			memset(lengths, 5, 30);
			sort(&distances, lengths, 30);
		} else if (kind == 3 || !read_codes(&letters, &distances)) {
			return n;
		}
		while (dry < DRY) {
			int symbol = decode(&letters, low_bit), extra;
			long length, back;

			if (symbol == 256)
				break;
			if (symbol < 256) {
				if (n == most)
					return n;
				to[n++] = symbol;
				continue;
			}
			symbol -= 257;
			extra = symbol < 8 || symbol > 27 ? 0 : symbol / 4 - 1;
			length = symbol > 27 ? 258 : symbol < 8 ? 3 + symbol : 3 + ((4 + symbol % 4) << extra) + low_bits(extra);
			symbol = decode(&distances, low_bit);
			extra = symbol < 4 ? 0 : symbol / 2 - 1;
			back = symbol < 4 ? 1 + symbol : 1 + ((2 + symbol % 2) << extra) + low_bits(extra);
			if (back > n)
				return n;
			for (; length-- && n < most; n++)
				to[n] = to[n - back];
		}
	}
	return n;
}

static long big(const u8 *from, int n)
{
	long value = 0;

	while (n--)
		value = value << 8 | *from++;
	return value;
}

static void unfilter(u8 *row, const u8 *above, long n, int step, int kind)
{
	for (long i = 0; i < n; i++) {
		int a = i < step ? 0 : row[i - step], b = above ? above[i] : 0, c = above && i >= step ? above[i - step] : 0;
		int p = b - c, q = a - c, r = p + q;

		p = p < 0 ? -p : p;
		q = q < 0 ? -q : q;
		r = r < 0 ? -r : r;
		row[i] += kind == 1 ? a : kind == 2 ? b : kind == 3 ? (a + b) / 2 : kind == 4 ? p <= q && p <= r ? a : q <= r ? b : c : 0;
	}
}

static int read_png(u8 *bytes, long n, struct bitmap *to)
{
	static const u8 channels[] = { 1, 0, 3, 1, 2, 0, 4 };
	static const u8 passes[][4] = {
		{ 0, 0, 1, 1 }, { 0, 0, 8, 8 }, { 4, 0, 8, 8 }, { 0, 4, 4, 8 }, { 2, 0, 4, 4 }, { 0, 2, 2, 4 }, { 1, 0, 2, 2 }, { 0, 1, 1, 2 },
	};
	const u8 *colors = 0, *clear = 0;
	long wide = big(bytes + 16, 4), high = big(bytes + 20, 4), packed = 0, raw = 0, got, color_count = 0, clear_count = 0;
	int depth = bytes[24], kind = bytes[25], laced = bytes[28] == 1, count = kind < 7 ? channels[kind] : 0, step;
	u8 *data;

	if (!count || (depth != 1 && depth != 2 && depth != 4 && depth != 8 && depth != 16) || !make(to, wide, high))
		return 0;
	for (long i = 8; n - i >= 12;) {
		long length = big(bytes + i, 4);
		const u8 *name = bytes + i + 4;

		length = length > n - i - 12 ? n - i - 12 : length;
		if (!memcmp(name, "PLTE", 4)) {
			colors = name + 4;
			color_count = length / 3;
		} else if (!memcmp(name, "tRNS", 4)) {
			clear = name + 4;
			clear_count = length;
		} else if (!memcmp(name, "IDAT", 4)) {
			packed = packed ? packed : i + 8;
			memmove(bytes + packed + raw, name + 4, length);
			raw += length;
		}
		i += length + 12;
	}
	bits_start(bytes + packed + 2, bytes + packed + raw);
	raw = 0;
	for (int i = laced; i < (laced ? 8 : 1); i++) {
		const u8 *pass = passes[i];
		long across = (wide - pass[0] + pass[2] - 1) / pass[2], down = (high - pass[1] + pass[3] - 1) / pass[3];

		raw += across > 0 && down > 0 ? down * (1 + (across * count * depth + 7) / 8) : 0;
	}
	if (!packed || !(data = need(raw)))
		return 0;
	got = inflate(data, raw);
	step = count * depth < 8 ? 1 : count * depth / 8;
	for (int i = laced; i < (laced ? 8 : 1); i++) {
		const u8 *pass = passes[i], *above = 0;
		long across = (wide - pass[0] + pass[2] - 1) / pass[2], length = (across * count * depth + 7) / 8;

		for (long y = pass[1]; across > 0 && y < high; y += pass[3], data += length + 1, got -= length + 1) {
			if (got < length + 1)
				return 1;
			unfilter(data + 1, above, length, step, *data);
			above = data + 1;
			for (long x = 0; x < across; x++) {
				int v[4], alpha = 255, matches = clear_count >= 2 * count;
				u32 color;

				for (int j = 0; j < count; j++) {
					long bit = (x * count + j) * depth;
					int value = depth == 16 ? big(above + bit / 8, 2) : above[bit / 8] >> (8 - depth - bit % 8) & ((1 << depth) - 1);

					matches = matches && value == big(clear + 2 * j, 2);
					v[j] = depth == 16 ? value >> 8 : kind == 3 ? value : value * 255 / ((1 << depth) - 1);
				}
				if (kind == 3) {
					color = *v < color_count ? big(colors + 3 * *v, 3) : 0;
					alpha = *v < clear_count ? clear[*v] : 255;
				} else {
					color = kind & 2 ? v[0] << 16 | v[1] << 8 | v[2] : v[0] * 0x010101;
					alpha = kind & 4 ? v[count - 1] : matches ? 0 : 255;
				}
				to->pixels[y * wide + pass[0] + x * pass[2]] = over(color, alpha);
			}
		}
	}
	return 1;
}

static long read_lzw(int width, u8 *to, long most)
{
	static u16 before[CODES];
	static u8 letters[CODES], stack[CODES];
	int clear = 1 << width, next = clear + 2, bits = width + 1, old = -1;
	long n = 0;

	for (int i = 0; i < clear; i++)
		letters[i] = i;
	while (n < most && !dry) {
		int code = low_bits(bits), depth = 0, from = code;

		if (code == clear) {
			next = clear + 2;
			bits = width + 1;
			old = -1;
			continue;
		}
		if (code == clear + 1 || code > next || (code == next && old < 0))
			break;
		if (code == next)
			from = old, depth = 1;
		for (; from >= clear; from = before[from])
			stack[depth++] = letters[from];
		stack[depth++] = letters[from];
		if (code == next)
			stack[0] = letters[from];
		if (old >= 0 && next < CODES) {
			before[next] = old;
			letters[next++] = letters[from];
			bits += next == 1 << bits && bits < 12;
		}
		while (depth && n < most)
			to[n++] = stack[--depth];
		old = code;
	}
	return n;
}

static int read_gif(u8 *bytes, long n, struct bitmap *to)
{
	static const u8 starts[] = { 0, 4, 2, 1 }, steps[] = { 8, 8, 4, 2 };
	const u8 *colors = bytes + 13;
	int color_count = bytes[10] & 0x80 ? 2 << (bytes[10] & 7) : 0, clear = -1, laced, pass = 0, width;
	long i = 13 + 3 * color_count, x, y, wide, high, row = 0, got, packed;
	u8 *data;

	while (i < n && bytes[i] == '!') {
		if (n - i > 7 && bytes[i + 1] == 0xF9 && bytes[i + 3] & 1)
			clear = bytes[i + 6];
		for (i += 2; i < n && bytes[i]; i += bytes[i] + 1)
			;
		i++;
	}
	if (n - i < 11 || bytes[i] != ',')
		return 0;
	x = bytes[i + 1] | bytes[i + 2] << 8;
	y = bytes[i + 3] | bytes[i + 4] << 8;
	wide = bytes[i + 5] | bytes[i + 6] << 8;
	high = bytes[i + 7] | bytes[i + 8] << 8;
	laced = bytes[i + 9] & 0x40;
	if (bytes[i + 9] & 0x80) {
		colors = bytes + i + 10;
		color_count = 2 << (bytes[i + 9] & 7);
		i += 3 * color_count;
	}
	i += 10;
	if (i >= n || !make(to, bytes[6] | bytes[7] << 8, bytes[8] | bytes[9] << 8) || !(data = need(wide * high)))
		return 0;
	width = bytes[i++];
	if (width < 1 || width > 8)
		return 0;
	bits_start(bytes + i, bytes + i);
	for (packed = i; i < n && bytes[i];) {
		long length = bytes[i] < n - i - 1 ? bytes[i] : n - i - 1;

		memmove(bytes + packed, bytes + i + 1, length);
		packed += length;
		i += length + 1;
	}
	end = bytes + packed;
	got = read_lzw(width, data, wide * high);
	for (long i = 0; i < got; i++) {
		long a = x + i % wide, b = y + row;

		if (data[i] != clear && data[i] < color_count && a < to->wide && b < to->high)
			to->pixels[b * to->wide + a] = big(colors + 3 * data[i], 3);
		if (i % wide < wide - 1)
			continue;
		row += laced ? steps[pass] : 1;
		while (laced && row >= high && pass < 3)
			row = starts[++pass];
	}
	return 1;
}

static int extended(int n)
{
	int value = high_bits(n);

	return n && value < 1 << (n - 1) ? value - (1 << n) + 1 : value;
}

static void refine(short *block, int shift)
{
	if (high_bit())
		*block += *block < 0 ? -(1 << shift) : 1 << shift;
}

static void read_block(struct part *part, short *block, int from, int to, int again, int shift)
{
	struct code *code = &codes[1][part->ac];
	int k = from ? from : 1;

	if (!from && !again) {
		part->last = (short)(part->last + extended(decode(&codes[0][part->dc], high_bit) & 15));
		block[0] = part->last * (1 << shift);
	} else if (!from) {
		block[0] |= high_bit() << shift;
	}
	for (; k <= to && !skipped; k++) {
		int symbol = decode(code, high_bit), run = symbol >> 4, n = symbol & 15, value;

		if (!n && run < 15) {
			skipped = (1 << run) + high_bits(run);
			break;
		}
		if (!again) {
			k += run;
			value = extended(n) * (1 << shift);
			if (n && k <= to)
				block[zigzag[k]] = value;
			continue;
		}
		value = !n ? 0 : high_bit() ? 1 << shift : -(1 << shift);
		for (; k <= to; k++)
			if (block[zigzag[k]]) {
				refine(block + zigzag[k], shift);
			} else if (!run--) {
				block[zigzag[k]] = value;
				break;
			}
	}
	for (; again && k <= to; k++)
		if (block[zigzag[k]])
			refine(block + zigzag[k], shift);
	skipped -= to && skipped;
}

static void restart(void)
{
	left = skipped = 0;
	for (int i = 0; i < part_count; i++)
		parts[i].last = 0;
	while (end - at > 1 && (*at != 0xFF || !at[1] || at[1] == 0xFF))
		at++;
	if (end - at > 1 && at[1] >= 0xD0 && at[1] < 0xD8) {
		at += 2;
		dry = 0;
	}
}

static void read_scan(const u8 *head, const u8 *finish, struct bitmap *image)
{
	struct part *listed[PARTS];
	int count = *head++, from, to, again, shift, single = count == 1;
	long columns = (image->wide + 8 * across - 1) / (8 * across), rows = (image->high + 8 * down - 1) / (8 * down);

	if (count < 1 || count > part_count || finish - head < 2 * count + 3)
		return;
	for (int i = 0; i < count; i++, head += 2) {
		listed[i] = parts;
		for (int j = 0; j < part_count; j++)
			if (parts[j].id == *head)
				listed[i] = parts + j;
		listed[i]->dc = head[1] >> 4 & 3;
		listed[i]->ac = head[1] & 3;
	}
	from = head[0];
	to = head[1];
	again = head[2] >> 4;
	shift = head[2] & 15;
	if (to > 63 || from > to || shift > 13)
		return;
	if (single) {
		columns = ((image->wide * listed[0]->across + across - 1) / across + 7) / 8;
		rows = ((image->high * listed[0]->down + down - 1) / down + 7) / 8;
	}
	bits_start(head + 3, finish);
	skipped = 0;
	for (int i = 0; i < part_count; i++)
		parts[i].last = 0;
	for (long i = 0; i < columns * rows && dry < DRY; i++) {
		if (interval && i && i % interval == 0)
			restart();
		for (int j = 0; j < count; j++) {
			struct part *part = listed[j];
			int wide = single ? 1 : part->across, high = single ? 1 : part->down;

			for (int k = 0; k < wide * high; k++) {
				long x = i % columns * wide + k % wide, y = i / columns * high + k / wide;

				read_block(part, part->blocks + 64 * (y * part->wide + x), from, to, again, shift);
			}
		}
	}
}

static int read_frame(const u8 *body, long length, struct bitmap *to)
{
	long columns, rows;

	if (part_count || length < 6 || body[0] != 8 || (body[5] != 1 && body[5] != PARTS) || length < 6 + 3 * body[5])
		return 0;
	part_count = body[5];
	across = down = 1;
	for (int i = 0; i < part_count; i++) {
		const u8 *from = body + 6 + 3 * i;
		int wide = part_count == 1 ? 1 : from[1] >> 4, high = part_count == 1 ? 1 : from[1] & 15;

		if (wide < 1 || wide > 4 || high < 1 || high > 4)
			return 0;
		parts[i] = (struct part){ .id = from[0], .across = wide, .down = high, .scale = from[2] & 3 };
		across = wide > across ? wide : across;
		down = high > down ? high : down;
	}
	if (!make(to, big(body + 3, 2), big(body + 1, 2)))
		return 0;
	columns = (to->wide + 8 * across - 1) / (8 * across);
	rows = (to->high + 8 * down - 1) / (8 * down);
	for (int i = 0; i < part_count; i++) {
		long n = 64 * sizeof(short) * columns * parts[i].across * rows * parts[i].down;

		parts[i].wide = columns * parts[i].across;
		if (!(parts[i].blocks = need(n)))
			return 0;
		memset(parts[i].blocks, 0, n);
	}
	return 1;
}

static void read_tables(int mark, const u8 *body, long length)
{
	while (mark == 0xDB && length > 0) {
		int wide = 1 + (*body >> 4 != 0), table = *body & 3;

		if (length < 1 + 64 * wide)
			return;
		for (int i = 0; i < 64; i++)
			scales[table][zigzag[i]] = big(body + 1 + i * wide, wide);
		body += 1 + 64 * wide;
		length -= 1 + 64 * wide;
	}
	while (mark == 0xC4 && length > 16) {
		struct code *code = &codes[*body >> 4 & 1][*body & 3];
		int count = 0;

		for (int i = 1; i < 17; i++)
			count += code->counts[i] = body[i];
		if (count > 256 || length < 17 + count || !fits(code)) {
			memset(code, 0, sizeof *code);
			return;
		}
		for (int i = 0; i < count; i++)
			code->symbols[i] = body[17 + i];
		body += 17 + count;
		length -= 17 + count;
	}
	if (mark == 0xDD && length > 1)
		interval = big(body, 2);
}

static void spread(short *block, const u16 *scale)
{
	static const short waves[] = { 8192, 8035, 7568, 6811, 5793, 4551, 3135, 1598, 0 };
	static int wave[8][8];
	long rows[8][8];
	int filled[8], count = 0;

	for (int i = 0; i < 64 && !wave[7][7]; i++) {
		int turn = i < 8 ? 4 : (i % 8 * 2 + 1) * (i / 8) % 32;

		turn = turn > 16 ? 32 - turn : turn;
		wave[i / 8][i % 8] = turn > 8 ? -waves[16 - turn] : waves[turn];
	}
	for (int v = 0; v < 8; v++) {
		long any = 0, terms[8];

		for (int u = 0; u < 8; u++)
			any |= terms[u] = (long)block[8 * v + u] * scale[8 * v + u];
		if (!any)
			continue;
		filled[count++] = v;
		for (int x = 0; x < 8; x++) {
			long sum = 0;

			for (int u = 0; u < 8; u++)
				sum += wave[u][x] * terms[u];
			rows[v][x] = sum >> 6;
		}
	}
	for (int i = 0; i < 64; i++) {
		long sum = (128L << 22) + (1 << 21);

		for (int j = 0; j < count; j++)
			sum += wave[filled[j]][i / 8] * rows[filled[j]][i % 8];
		sum >>= 22;
		block[i] = sum < 0 ? 0 : sum > 255 ? 255 : sum;
	}
}

static u32 tint(int light, int blue, int red)
{
	int shades[] = { light + ((91881 * red + 32768) >> 16), light - ((22554 * blue + 46802 * red + 32768) >> 16), light + ((116130 * blue + 32768) >> 16) };
	u32 color = 0;

	for (int i = 0; i < 3; i++)
		color = color << 8 | (shades[i] < 0 ? 0 : shades[i] > 255 ? 255 : shades[i]);
	return color;
}

static int read_jpeg(u8 *bytes, long n, struct bitmap *to)
{
	int seen = 0;

	part_count = interval = 0;
	memset(codes, 0, sizeof codes);
	memset(scales, 0, sizeof scales);
	for (long i = 2; n - i > 3;) {
		int mark = bytes[i + 1];
		long length = big(bytes + i + 2, 2);

		if (bytes[i] != 0xFF || !mark || mark == 0xFF || (mark >= 0xD0 && mark < 0xD9)) {
			i++;
			continue;
		}
		if (mark == 0xD9 || length < 2 || length > n - i - 2)
			break;
		if (mark == 0xDA && part_count && length > 2) {
			read_scan(bytes + i + 4, bytes + n, to);
			seen = 1;
		} else if (mark >= 0xC0 && mark < 0xC3) {
			if (!read_frame(bytes + i + 4, length - 2, to))
				return 0;
		} else {
			read_tables(mark, bytes + i + 4, length - 2);
		}
		i += length + 2;
	}
	if (!seen)
		return 0;
	for (int i = 0; i < part_count; i++) {
		long rows = (to->high + 8 * down - 1) / (8 * down) * parts[i].down;

		for (long j = 0; j < rows * parts[i].wide; j++)
			spread(parts[i].blocks + 64 * j, scales[parts[i].scale]);
	}
	for (int y = 0; y < to->high; y++)
		for (int x = 0; x < to->wide; x++) {
			int v[PARTS] = { 0, 128, 128 };

			for (int i = 0; i < part_count; i++) {
				struct part *part = parts + i;
				int a = x * part->across / across, b = y * part->down / down;

				v[i] = part->blocks[64L * (b / 8 * part->wide + a / 8) + b % 8 * 8 + a % 8];
			}
			to->pixels[y * to->wide + x] = tint(v[0], v[1] - 128, v[2] - 128);
		}
	return 1;
}

static u32 average(const u32 *from, long stride, long across, long down)
{
	u64 red = 0, green = 0, blue = 0, count = across * down;

	if (count == 1)
		return *from;
	for (; down--; from += stride)
		for (long x = 0; x < across; x++) {
			red += from[x] >> 16 & 255;
			green += from[x] >> 8 & 255;
			blue += from[x] & 255;
		}
	return red / count << 16 | green / count << 8 | blue / count;
}

void image_draw(struct bitmap *image, long wide, long high, u32 *to, long stride, long from, long until)
{
	const long across = image->wide, down = image->high;

	for (long y = from; y < until; y++, to += stride) {
		long top = y * down / high, bottom = (y + 1) * down / high, start = 0;

		for (long x = 0; x < wide; x++) {
			long stop = (x + 1) * across / wide;

			to[x] = average(image->pixels + top * across + start, across, stop - start + (stop == start), bottom - top + (bottom == top));
			start = stop;
		}
	}
}

int image_known(const u8 *bytes, long n)
{
	return n > 32 && (!memcmp(bytes, "GIF8", 4) || !memcmp(bytes, "\x89PNG", 4) || !memcmp(bytes, "\xFF\xD8\xFF", 3));
}

int image_read(u8 *bytes, long n, struct bitmap *to)
{
	long before = spent;

	if (!image_known(bytes, n) || !(*bytes == 'G' ? read_gif : *bytes == 0x89 ? read_png : read_jpeg)(bytes, n, to)) {
		spent = before;
		return 0;
	}
	if (to->wide > MOST) {
		long high = to->high * MOST / to->wide + 1;

		image_draw(to, MOST, high, to->pixels, MOST, 0, high);
		to->wide = MOST;
		to->high = high;
	}
	spent = before + (to->wide * to->high * sizeof *to->pixels + 7) / 8 * 8;
	return 1;
}

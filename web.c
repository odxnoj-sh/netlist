#include "talk.h"
#include "image.h"

enum { LINK = 1, UNLINK, IMAGE, CAPTION };
enum { UNREAD, LOADED, BROKEN };
enum { SHOTS = 300, SPOTS = 1000, TALLEST = 16384, PAPER = 0xF4F4F0, PATIENT = 5 };
enum { LINKS = 2000, BACK = 32, DOCUMENT = 1 << 18, ROOM = 15000, HOPS = 5, LEFT = 1, RIGHT = 2 };
enum { PASTE = 22, CLEAR = 21, ESCAPE = 27, ENTER = '\n', RETURN = '\r', ERASE = '\b', DELETE = 127 };

static const char home[] =
	"<form action=http://wiby.me/><a href=http://wiby.me>wiby.me</a> <input name=q></form>"
	"<p><a href=http://wiby.me/surprise/>surprise me</a><p><a href=http://textfiles.com>textfiles.com</a> texts"
	"<p><a href=gopher://gopher.floodgap.com>gopher.floodgap.com</a> gopher";

static const struct {
	char name[8];
	int code;
} entities[] = {
	{ "amp", '&' }, { "lt", '<' }, { "gt", '>' }, { "quot", '"' }, { "apos", '\'' }, { "nbsp", ' ' }, { "copy", 0xA9 },
	{ "mdash", 0x2014 }, { "ndash", 0x2013 }, { "lsquo", '\'' }, { "rsquo", '\'' }, { "ldquo", '"' }, { "rdquo", '"' },
	{ "hellip", 0x2026 }, { "bull", '*' }, { "middot", '*' }, { "laquo", '<' }, { "raquo", '>' }, { "deg", 0xB0 },
	{ "reg", 0xAE }, { "trade", 0x2122 },
};

static struct shot {
	char url[256];
	long wide, high;
	int state;
	struct bitmap image;
} shots[SHOTS];

static struct spot {
	struct shot *shot;
	char *link;
	long column, row, across, down, wide, high;
} spots[SPOTS];

static struct site here, there;
static char address[ADDRESS], shown[ADDRESS], past[BACK][ADDRESS], links[LINKS][256], action[2 * ADDRESS], forward[2 * ADDRESS];
static char document[DOCUMENT + 64], laid[2 * DOCUMENT], view[LONGEST];
static long size, laid_size, lines, top, columns = 60, rows = 16, column, line_start, tall;
static int link_count, shot_count, spot_count, lined, asked, past_count, typing, loading, hops, blank, fixed, space, stale;

static int is_space(char c)
{
	return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

static void add(const char *s)
{
	for (; *s && size < DOCUMENT; s++)
		document[size++] = *s;
}

static void add_char(int c)
{
	static const char accents[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
	char text[2] = { c, 0 };

	if (is_space(c) && !fixed) {
		space = !blank;
		return;
	}
	if (space)
		add(" ");
	space = 0;
	if (c == '\n' || (c >= ' ' && c < 0x7F))
		add(text);
	else if (c == '\t')
		add("    ");
	else if (c >= 0xC0 && c < 0x100)
		add((char[]){ accents[c - 0xC0], 0 });
	else if (c == 0x2018 || c == 0x2019)
		add("'");
	else if (c == 0x201C || c == 0x201D)
		add("\"");
	else if (c == 0x2013 || c == 0x2014 || c == 0x2212)
		add("-");
	else if (c == 0x2026)
		add("...");
	else if (c == 0x2022 || c == 0xB7)
		add("*");
	else if (c == 0xA0)
		add(" ");
	else if (c == 0xA9)
		add("(c)");
	else if (c == 0xAE)
		add("(r)");
	else if (c == 0x2122)
		add("(tm)");
	else if (c == 0xB0)
		add("\xB0");
	else if (c > 0x7F && c != 0xAD && (c < 0x200B || c > 0x200F))
		add("?");
	blank = c == '\n';
}

static void gap(int count)
{
	int found = 0;
	long at = size;

	space = 0;
	while (at && (u8)document[at - 1] < ' ' && found < count)
		found += document[--at] == '\n';
	for (; at && found < count; found++)
		add("\n");
	blank = 1;
}

static const char *read_code(const char *at, int *code)
{
	static const u8 firsts[] = { 0, 0x1F, 0x0F, 0x07 };
	u8 c = *at++;
	int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0;

	*code = more ? c & firsts[more] : c;
	for (; more && ((u8)*at & 0xC0) == 0x80; more--)
		*code = *code << 6 | (*at++ & 0x3F);
	return at;
}

static void add_text(const char *at)
{
	int code;

	while (*at) {
		at = read_code(at, &code);
		add_char(code);
	}
}

static const char *read_entity(const char *at, int *code)
{
	const char *start = at++;
	int n = 0;

	*code = '&';
	if (*at == '#') {
		int hex = lower(at[1]) == 'x';

		for (at += 1 + hex; (*at >= '0' && *at <= '9') || (hex && lower(*at) >= 'a' && lower(*at) <= 'f'); at++)
			n = (n * (hex ? 16 : 10) + (*at <= '9' ? *at - '0' : lower(*at) - 'a' + 10)) & 0x1FFFFF;
		*code = n;
		return at + (*at == ';');
	}
	for (u64 i = 0; i < sizeof entities / sizeof *entities; i++) {
		long length = strlen(entities[i].name);

		if (!memcmp(at, entities[i].name, length) && !(lower(at[length]) >= 'a' && lower(at[length]) <= 'z') && at[length] != '=') {
			*code = entities[i].code;
			return at + length + (at[length] == ';');
		}
	}
	return start + 1;
}

static int attribute(const char *at, const char *end, const char *name, char *to, long room)
{
	long n = strlen(name), length = 0;
	char quote = 0;

	*to = 0;
	for (; at < end; at++) {
		if (quote || *at == '"' || *at == '\'') {
			quote = !quote ? *at : *at == quote ? 0 : quote;
			continue;
		}
		if (!is_space(at[-1]) || !starts(at, name) || at[n] != '=')
			continue;
		at += n + 1;
		quote = *at == '"' || *at == '\'' ? *at++ : 0;
		while (at < end && length < room - 1 && (quote ? *at != quote : !is_space(*at))) {
			int code = *at++;

			if (code == '&')
				at = read_entity(at - 1, &code);
			if (code >= ' ')
				to[length++] = code;
		}
		to[length] = 0;
		return 1;
	}
	return 0;
}

static void add_mark(int kind, int n)
{
	if (space)
		add(" ");
	space = 0;
	add((char[]){ kind, 0x80 | n >> 7, 0x80 | (n & 127), 0 });
}

static int mark_at(const char *at)
{
	return (at[1] & 127) << 7 | (at[2] & 127);
}

static int open_link(const char *to)
{
	if (link_count == LINKS || size > DOCUMENT - 8 || strlen(to) >= sizeof *links)
		return 0;
	memcpy(links[link_count], to, strlen(to) + 1);
	add_mark(LINK, link_count++);
	return 1;
}

static void close_link(void)
{
	add((char[]){ UNLINK, 0 });
}

static void add_field(const char *at, const char *end)
{
	char kind[16], name[64], to[2 * ADDRESS + 80];
	long n;

	attribute(at, end, "type", kind, sizeof kind);
	if ((*kind && !starts(kind, "text") && !starts(kind, "search")) || !attribute(at, end, "name", name, sizeof name))
		return;
	n = strlen(action);
	memcpy(to, action, n);
	to[n++] = '?';
	memcpy(to + n, name, strlen(name));
	n += strlen(name);
	memcpy(to + n, "=", 2);
	add_char(' ');
	if (open_link(to)) {
		add("[ write here ]");
		close_link();
	}
	blank = 0;
}

static void add_image(const char *at, const char *end)
{
	char text[256], to[2 * ADDRESS], *number = text;
	struct shot *shot = shots + shot_count;
	struct site site;

	if (shot_count < SHOTS && size < DOCUMENT - 1024 && attribute(at, end, "src", text, sizeof text)) {
		site_join(&here, to, text);
		if (strlen(to) < sizeof shot->url && !site_read(to, &site)) {
			memset(shot, 0, sizeof *shot);
			memcpy(shot->url, to, strlen(to) + 1);
			attribute(at, end, "width", text, sizeof text);
			shot->wide = parse(&number);
			shot->wide = *number == '%' ? 0 : shot->wide;
			attribute(at, end, "height", number = text, sizeof text);
			shot->high = parse(&number);
			shot->high = *number == '%' ? 0 : shot->high;
			add_mark(IMAGE, shot_count++);
			blank = 0;
		}
	}
	if (attribute(at, end, "alt", text, sizeof text))
		add_text(text);
	add((char[]){ CAPTION, 0 });
}

static void read_refresh(const char *at, const char *end)
{
	char text[256], *to = text;

	if (!attribute(at, end, "http-equiv", text, sizeof text) || !starts(text, "refresh"))
		return;
	attribute(at, end, "content", text, sizeof text);
	if (parse(&to) > PATIENT)
		return;
	while (*to && !starts(to, "url="))
		to++;
	if (*to)
		site_join(&here, forward, to + 4);
}

static const char *skip_to(const char *at, const char *what)
{
	while (*at && !(*at == '<' && at[1] == '/' && starts(at + 2, what)))
		at++;
	return at;
}

static const char *read_tag(const char *at, int *linked)
{
	static const char *const blocks[] = {
		"div", "tr", "table", "ul", "ol", "dl", "dt", "dd", "section", "article", "header", "footer", "nav", "main", "form", "hr", "center",
	}, *const spaced[] = { "p", "h1", "h2", "h3", "h4", "h5", "h6", "title", "blockquote", "pre" };
	const char *end = ++at;
	char name[16], text[256], to[2 * ADDRESS], quote = 0;
	int closes, n = 0;

	if (starts(at, "!--")) {
		while (*at && !starts(at, "-->"))
			at++;
		return *at ? at + 3 : at;
	}
	closes = *at == '/';
	if (!closes && !(lower(*at) >= 'a' && lower(*at) <= 'z') && *at != '!') {
		add_char('<');
		return at;
	}
	for (at += closes; *at && !is_space(*at) && !member(*at, "/>") && n < 15; at++)
		name[n++] = lower(*at);
	name[n] = 0;
	for (end = at; *end && (quote || *end != '>'); end++)
		if (*end == '"' || *end == '\'')
			quote = !quote && end[-1] == '=' ? *end : *end == quote ? 0 : quote;
	if (!closes && (!strcmp(name, "script") || !strcmp(name, "style") || !strcmp(name, "svg")))
		return skip_to(end, name);
	for (u64 i = 0; i < sizeof spaced / sizeof *spaced; i++)
		if (!strcmp(name, spaced[i]))
			gap(2);
	for (u64 i = 0; i < sizeof blocks / sizeof *blocks; i++)
		if (!strcmp(name, blocks[i]))
			gap(1);
	if (!strcmp(name, "a")) {
		if (*linked)
			close_link();
		*linked = 0;
		if (!closes && attribute(at, end, "href", text, sizeof text) && *text != '#') {
			site_join(&here, to, text);
			*linked = open_link(to);
		}
	} else if (!strcmp(name, "br")) {
		space = 0;
		add("\n");
		blank = 1;
	} else if (!strcmp(name, "li") && !closes) {
		gap(1);
		add("- ");
	} else if (!strcmp(name, "td") || !strcmp(name, "th")) {
		add_char(' ');
	} else if (!strcmp(name, "pre")) {
		fixed = !closes;
	} else if (!strcmp(name, "form") && !closes) {
		attribute(at, end, "action", text, sizeof text);
		site_join(&here, action, *text ? text : here.path);
		for (char *s = action; *s; s++)
			if (*s == '?')
				*s = 0;
	} else if (!strcmp(name, "input") && !closes) {
		add_field(at, end);
	} else if (!strcmp(name, "img") && !closes) {
		add_image(at, end);
	} else if (!strcmp(name, "meta")) {
		read_refresh(at, end);
	}
	return *end ? end + 1 : end;
}

static void read_html(const char *at)
{
	int linked = 0, code;

	while (*at) {
		if (*at == '<') {
			at = read_tag(at, &linked);
			continue;
		}
		at = *at == '&' ? read_entity(at, &code) : read_code(at, &code);
		add_char(code);
	}
}

static void read_plain(const char *at)
{
	fixed = 1;
	add_text(at);
}

static long field(char *line, int which, char *to, long room)
{
	long n = 0;

	for (; which && *line && *line != '\n'; line++)
		which -= *line == '\t';
	while (*line && *line != '\t' && *line != '\n' && *line != '\r' && n < room - 1)
		to[n++] = *line++;
	to[n] = 0;
	return n;
}

static void read_menu(char *at)
{
	fixed = 1;
	while (*at && !(*at == '.' && (at[1] == '\r' || at[1] == '\n'))) {
		char kind = *at, name[256], path[256], host[128], port[8], to[ADDRESS];
		int linked = 0;

		field(at + 1, 0, name, sizeof name);
		field(at, 1, path, sizeof path);
		field(at, 2, host, sizeof host);
		field(at, 3, port, sizeof port);
		if (kind == 'h' && starts(path, "url:")) {
			linked = open_link(path + 4);
		} else if (member(kind, "017hgIp")) {
			long n = strlen(host);

			memcpy(to, "gopher://", 9);
			memcpy(to + 9, host, n);
			n += 9;
			to[n++] = ':';
			memcpy(to + n, port, strlen(port));
			n += strlen(port);
			to[n++] = '/';
			to[n++] = kind;
			memcpy(to + n, path, strlen(path) + 1);
			if (kind == '7')
				memcpy(to + n + strlen(path), "?", 2);
			linked = open_link(to);
		}
		add_text(name);
		if (linked)
			close_link();
		add("\n");
		while (*at && *at++ != '\n')
			;
	}
}

static void place_char(char c)
{
	if (laid_size < (long)sizeof laid - 1)
		laid[laid_size++] = c;
}

static void place_link(char *link)
{
	for (int i = 0; *link && i < 3; i++)
		place_char(link[i]);
}

static long word_length(const char *at)
{
	long n = 0;

	for (; (u8)*at > ' ' || *at == LINK || *at == UNLINK; at++) {
		if (*at == LINK)
			at += 2;
		else
			n += *at != UNLINK;
	}
	return n;
}

static int shot_size(struct shot *shot, long *wide, long *high)
{
	long across = shot->image.wide, down = shot->image.high, most = columns * WIDE;

	*wide = shot->wide > 0 ? shot->wide : shot->high > 0 && down ? across * shot->high / down : across;
	*high = shot->high > 0 ? shot->high : shot->wide > 0 && across ? down * shot->wide / across : down;
	if (shot->state == BROKEN || !*wide || !*high)
		return 0;
	if (*wide > most) {
		*high = *high * most / *wide + 1;
		*wide = most;
	}
	*high = *high < TALLEST ? *high : TALLEST;
	return 1;
}

static void end_line(char *link)
{
	long more = tall - 1;

	if (more > 0 && laid_size + more < (long)sizeof laid) {
		memmove(laid + line_start + more, laid + line_start, laid_size - line_start);
		memset(laid + line_start, '\n', more);
		laid_size += more;
		lines += more;
	}
	for (; lined < spot_count; lined++)
		spots[lined].row = lines - spots[lined].down + 1;
	place_char('\n');
	lines++;
	line_start = laid_size;
	column = 0;
	tall = 1;
	place_link(link);
}

static void place_image(struct shot *shot, char *link)
{
	struct spot *spot = spots + spot_count;
	long wide, high, across;

	shot_size(shot, &wide, &high);
	across = (wide + WIDE - 1) / WIDE;
	if (wide < 3 || high < 3 || spot_count == SPOTS)
		return;
	if (column && column + across > columns)
		end_line(link);
	*spot = (struct spot){ shot, *link ? links[mark_at(link)] : 0, column, 0, across, (high + HIGH - 1) / HIGH, wide, high };
	spot_count++;
	tall = spot->down > tall ? spot->down : tall;
	if (*link)
		place_char(UNLINK);
	for (column += across; across--;)
		place_char(' ');
	place_link(link);
}

static void lay(void)
{
	char link[3] = { 0 };
	long wide, high;

	laid_size = lines = column = line_start = 0;
	spot_count = lined = 0;
	tall = stale = 1;
	document[size] = 0;
	for (char *at = document; *at; at++) {
		if (*at == LINK) {
			memcpy(link, at, 3);
			place_link(link);
			at += 2;
			continue;
		}
		if (*at == UNLINK) {
			*link = 0;
			place_char(UNLINK);
			continue;
		}
		if (*at == CAPTION)
			continue;
		if (*at == IMAGE) {
			struct shot *shot = shots + mark_at(at);

			at += 2;
			if (!shot_size(shot, &wide, &high))
				continue;
			place_image(shot, link);
			while (*at != CAPTION)
				at++;
			continue;
		}
		if (*at == '\n' || (column >= columns) || (*at == ' ' && column + 1 + word_length(at + 1) > columns && column)) {
			int held = *at != '\n' && *at != ' ';

			end_line(link);
			if (!held)
				continue;
		}
		place_char(*at);
		column++;
	}
	*link = 0;
	end_line(link);
}

static char *line_at(long row)
{
	char *at = laid, *end = laid + laid_size;

	for (; row > 0 && at < end; at++)
		row -= *at == '\n';
	return at;
}

static int is_seen(struct spot *spot)
{
	return spot->shot->image.pixels && spot->row + spot->down > top && spot->row < top + rows - 1;
}

static int draw_images(int out)
{
	long wide = columns * WIDE, high = rows * HIGH, n = 8 + wide * high * sizeof(u32);
	u32 *pixels = image_room(n);

	if (!pixels)
		return 0;
	pixels[0] = wide;
	pixels[1] = high;
	for (long i = 0; i < wide * high; i++)
		pixels[2 + i] = PAPER;
	for (struct spot *spot = spots; spot < spots + spot_count; spot++) {
		long y = (spot->row + spot->down - top + 1) * HIGH - spot->high, from = y < HIGH ? HIGH - y : 0;

		if (is_seen(spot))
			image_draw(&spot->shot->image, spot->wide, spot->high, pixels + 2 + (y + from) * wide + spot->column * WIDE,
				wide, from, y + spot->high > high ? high - y : spot->high);
	}
	return put(out, pixels, n) == n;
}

static void draw(int window, char *me)
{
	static char heads[2][NAME];
	static long lengths[2], drawn;
	static int outs[2], turn, worked;
	long n = title(view, me), length = strlen(address), from = length < columns ? 0 : length - columns + 1;
	char *at = line_at(top), *end = laid + laid_size;
	int seen = 0;

	if (!*lengths) {
		outs[0] = canvas(me, heads[0], lengths);
		outs[1] = canvas("web.other", heads[1], lengths + 1);
	}
	for (int i = 0; i < spot_count && !seen; i++)
		seen = is_seen(spots + i);
	if (seen && (stale || top != drawn)) {
		turn = !turn;
		worked = draw_images(outs[turn]);
	}
	stale = !seen;
	drawn = top;
	if (seen && worked) {
		memcpy(view + n, heads[turn], lengths[turn]);
		n += lengths[turn];
	}
	memcpy(view + n, address + from, length - from);
	n += length - from;
	view[n++] = INVERT;
	view[n++] = ' ';
	view[n++] = RULE;
	view[n++] = '\n';
	for (long row = 0; row < rows - 1 && at < end && n < ROOM; at++) {
		if (*at == LINK || *at == UNLINK) {
			view[n++] = PICK;
			at += *at == LINK ? 2 : 0;
			continue;
		}
		row += *at == '\n';
		view[n++] = *at;
	}
	put(window, view, n);
}

static char *link_at(long column, long row)
{
	char *at = line_at(top + row), *link = 0;

	for (struct spot *spot = spots; spot < spots + spot_count; spot++)
		if (is_seen(spot) && column >= spot->column && column < spot->column + spot->across &&
			top + row >= spot->row && top + row < spot->row + spot->down)
			return spot->link;
	for (; at < laid + laid_size && *at != '\n' && column >= 0; at++)
		if (*at == LINK) {
			link = links[mark_at(at)];
			at += 2;
		} else if (*at == UNLINK) {
			link = 0;
		} else if (!column--) {
			return link;
		}
	return 0;
}

static void clear(void)
{
	size = top = fixed = space = 0;
	blank = 1;
	link_count = shot_count = asked = 0;
	*forward = 0;
	image_forget();
}

static void tell(const char *text)
{
	clear();
	add(text);
	lay();
}

static void load(const char *to)
{
	char *why;

	talk_stop();
	typing = loading = 0;
	if (strlen(to) >= ADDRESS) {
		tell("bad address");
		return;
	}
	memmove(address, to, strlen(to) + 1);
	why = site_read(address, &here);
	if (!why && !talk_start(&here))
		why = "no network";
	loading = !why;
	tell(why ? why : "loading");
}

static void go(const char *to)
{
	if (*shown) {
		if (past_count == BACK)
			memmove(past, past + 1, sizeof past - sizeof *past), past_count--;
		memcpy(past[past_count++], shown, strlen(shown) + 1);
	}
	hops = 0;
	load(to);
	memcpy(shown, address, strlen(address) + 1);
}

static int is_search(const char *s)
{
	int dots = 0;

	for (; *s && !member(*s, "/:?"); s++) {
		dots += *s == '.';
		if (*s == ' ' && s[1] > ' ')
			return 1;
	}
	return !dots && !starts(s, "://");
}

static void search(void)
{
	static const char site[] = "http://wiby.me/?q=", ending[] = "+-https";
	char to[ADDRESS], number[17];
	long n = sizeof site - 1;

	memcpy(to, site, n);
	for (char *s = address; *s && n < ADDRESS - 16; s++) {
		char c = lower(*s);

		if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == ' ') {
			to[n++] = c == ' ' ? '+' : *s;
			continue;
		}
		to[n++] = '%';
		memcpy(to + n, digits(number + sizeof number, (u8)c, 16), 2);
		n += 2;
	}
	memcpy(to + n, ending, sizeof ending);
	go(to);
}

static void show_home(void)
{
	*address = *shown = 0;
	memset(&here, 0, sizeof here);
	loading = 0;
	clear();
	read_html(home);
	lay();
}

static void back(void)
{
	talk_stop();
	if (!past_count) {
		show_home();
		return;
	}
	past_count--;
	hops = 0;
	load(past[past_count]);
	memcpy(shown, address, strlen(address) + 1);
}

static void ask_image(void)
{
	for (; asked < shot_count; asked++)
		if (shots[asked].state == UNREAD && !site_read(shots[asked].url, &there) && talk_start(&there))
			return;
}

static void read_image(void)
{
	struct shot *shot = shots + asked;
	char to[ADDRESS], next[2 * ADDRESS], *body = talk_body();

	if (!there.gopher && replied > 9 && reply[9] == '3' && *talk_field("location", to, sizeof to) && hops++ < HOPS) {
		site_join(&there, next, to);
		if (!site_read(next, &there) && talk_start(&there))
			return;
	}
	shot->state = image_read((u8 *)body, reply + replied - body, &shot->image) ? LOADED : BROKEN;
	for (struct shot *other = shot + 1; other < shots + shot_count; other++)
		if (!strcmp(other->url, shot->url)) {
			other->state = shot->state;
			other->image = shot->image;
		}
	hops = 0;
	ask_image();
	lay();
}

static void read_page(void)
{
	char kind[64], to[ADDRESS], next[2 * ADDRESS];
	char *body = talk_body();

	loading = 0;
	if (!here.gopher && reply[9] == '3' && *talk_field("location", to, sizeof to) && hops++ < HOPS) {
		site_join(&here, next, to);
		load(next);
		memcpy(shown, address, strlen(address) + 1);
		return;
	}
	talk_field("content-type", kind, sizeof kind);
	clear();
	if (image_read((u8 *)body, reply + replied - body, &shots->image)) {
		shots->state = LOADED;
		shots->wide = shots->high = 0;
		add_mark(IMAGE, shot_count++);
		add((char[]){ CAPTION, 0 });
	} else if (here.gopher && member(here.kind, "17"))
		read_menu(body);
	else if (here.gopher || (starts(kind, "text/") && !starts(kind, "text/html")))
		read_plain(body);
	else if (!*kind || starts(kind, "text/html") || starts(kind, "application/xhtml"))
		read_html(body);
	else
		add(kind);
	if (*forward && strlen(forward) < ADDRESS && hops++ < HOPS) {
		memcpy(next, forward, strlen(forward) + 1);
		load(next);
		memcpy(shown, address, strlen(address) + 1);
		return;
	}
	hops = 0;
	ask_image();
	lay();
}

static void insert(const char *s)
{
	long n = strlen(address);

	if (!typing)
		n = 0;
	typing = 1;
	while (*s >= ' ' && n < ADDRESS - 1)
		address[n++] = *s++;
	address[n] = 0;
}

static void type(char *typed, int copied)
{
	static char pasted[ADDRESS];
	long n = strlen(address);

	if (*typed == ENTER || *typed == RETURN) {
		if (n && is_search(address))
			search();
		else if (n)
			go(address);
	} else if (*typed == ERASE || *typed == DELETE) {
		typing = 1;
		address[n - (n > 0)] = 0;
	} else if (*typed == CLEAR) {
		typing = 1;
		*address = 0;
	} else if (*typed == PASTE) {
		pasted[read(copied, pasted, sizeof pasted - 1)] = 0;
		insert(pasted);
	} else if (*typed == ESCAPE && !typed[1]) {
		back();
	} else if (*typed == ESCAPE) {
		top = scrolled(typed, top, lines, rows - 1);
	} else {
		insert(typed);
	}
}

static void press(char *at)
{
	long pressed = parse(&at), column = parse(&at), row = parse(&at);
	char *link = row > 0 && row < rows ? link_at(column, row - 1) : 0;

	if (pressed == RIGHT)
		back();
	if (pressed != LEFT || !link)
		return;
	if (link[strlen(link) - 1] == '=' || (starts(link, "gopher:") && link[strlen(link) - 1] == '?')) {
		memcpy(address, link, strlen(link) + 1);
		*address = starts(link, "http://wiby.me/") ? 0 : *address;
		typing = 1;
	} else {
		go(link);
	}
}

int main(char *me)
{
	static char message[ADDRESS + NAME];
	int window = wire("view", OUT | TEXT | EVENT), windows = wire("windows", IN | TEXT | LEVEL);
	int keys = wire("keys", IN | TEXT | EVENT), click = wire("click", IN | TEXT | EVENT);
	int copied = wire("copied", IN | TEXT | LEVEL);

	show_home();
	for (;;) {
		char *text, *why;
		int ticked, state;

		if (place(windows, me, &columns, &rows))
			lay();
		top = scrolled(0, top, lines, rows - 1);
		draw(window, me);
		ticked = wait();
		if (ticked == keys || ticked == click) {
			message[read(ticked, message, sizeof message - 1)] = 0;
			text = mine(message, me);
			if (text && ticked == keys)
				type(text, copied);
			else if (text)
				press(text);
			continue;
		}
		state = loading || asked < shot_count ? talk_hear(ticked, &why) : HEARING;
		if (state != HEARING && !loading) {
			read_image();
		} else if (state == LOST) {
			loading = 0;
			tell(why);
		} else if (state == HEARD) {
			read_page();
		}
	}
}

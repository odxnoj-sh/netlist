#include "net.h"

enum { LIVELY = HERTZ * 3 / 2, FROM = 10, VALUE = 36, PREVIEW = 14 };
enum { PLUMBING, SHARED, MOST = 6, YOURS = 8, CURRENT };

int unfinished;
static struct text *answer;

void say_reply(int kind)
{
	char last = kind;

	if (kind == MORE && !answer)
		return;
	text_add(&answer, &last, 1);
	wire_set(wire_find("reply"), (union value){ .text = answer });
	answer = 0;
	settle();
}

void say_bytes(const void *bytes, u64 length)
{
	if (!length)
		return;
	if (answer && answer->length + length > LONGEST)
		say_reply(MORE);
	text_add(&answer, bytes, length);
	unfinished = ((u8 *)bytes)[length - 1] != '\n';
}

void say(char *s)
{
	say_bytes(s, strlen(s));
}

void say_line(void)
{
	if (unfinished)
		say("\n");
}

void say_end(char *error)
{
	say_reply(MORE);
	say(error);
	unfinished = 0;
	say_reply(OVER);
}

void say_value(int type, union value value)
{
	char number[24];

	if (type == INT)
		say(decimal(number + sizeof number, value.number));
	else if (value.text)
		say_bytes(value.text->bytes, value.text->length);
	say_line();
}

static void pad(struct text **to, u32 from, u32 column)
{
	do
		text_say(to, " ");
	while ((*to)->length - from < column);
}

static void add_byte(struct text **to, char c)
{
	text_add(to, &c, 1);
}

static void add_ends(struct text **to, struct wire *wire, int how, char *before)
{
	for (struct end *end = wire->ends; end; end = end->next)
		if ((end->how & OUT) == how) {
			text_say(to, before);
			text_say(to, end->owner);
			before = " ";
		}
}

static void add_sources(struct text **to, struct rule *rule)
{
	for (int i = 0; rule && i < rule->count; i++) {
		text_say(to, rule->from[i]->name);
		text_say(to, " ");
	}
}

static void add_text(struct text **to, struct text *text)
{
	for (u32 i = 0; i < text->length && i < PREVIEW; i++) {
		u8 c = text->bytes[i];

		if (c == INVERT || c == DIM)
			continue;
		if (c < ' ' && (c != '\n' || text->length == 1)) {
			add_byte(to, '^');
			c += '@';
		}
		add_byte(to, c < ' ' || c > '~' ? ' ' : c);
	}
}

static int is_drawing(struct wire *wire)
{
	return !strcmp(wire->name, "view") || !strcmp(wire->name, "screen") || !strcmp(wire->name, "wires");
}

static void add_value(struct text **to, struct wire *wire)
{
	struct text *text = wire->how & TEXT ? wire->now.text : 0;

	if (!(wire->how & TEXT)) {
		text_number(to, wire->now.number);
	} else if (is_image(TEXT, wire->now)) {
		text_number(to, text->length);
		text_say(to, " bytes");
	} else if (text) {
		add_text(to, text);
	}
}

static void add_wire(struct text **to, struct wire *wire)
{
	u32 from;

	if (ticks - wire->beat > LIVELY)
		add_byte(to, DIM);
	from = *to ? (*to)->length : 0;
	text_say(to, wire->name);
	pad(to, from, FROM);
	add_sources(to, rule_of(wire));
	add_ends(to, wire, OUT, "");
	add_ends(to, wire, 0, (*to)->bytes[(*to)->length - 1] == ' ' ? "> " : " > ");
	if (!is_drawing(wire)) {
		pad(to, from, VALUE);
		text_say(to, "= ");
		add_value(to, wire);
	}
	add_byte(to, '\n');
}

static int rank_of(struct wire *wire, char *program)
{
	int rank = wire->made ? YOURS : SHARED, ends = 0;

	for (struct end *end = wire->ends; end; end = end->next) {
		if (!strcmp(end->owner, "wm") || !strcmp(end->owner, "system"))
			return PLUMBING;
		if (!strcmp(end->owner, program))
			rank = CURRENT;
		ends += ends < MOST;
	}
	return rank == YOURS ? YOURS : rank + ends;
}

static char *current(void)
{
	static struct text *last;
	struct wire *focus = wire_find("focus");
	struct text *text = focus ? focus->now.text : 0;

	if (text && strcmp((char *)text->bytes, "wires")) {
		text_hold(text);
		text_free(last);
		last = text;
	}
	return last ? (char *)last->bytes : "";
}

struct text *say_wires(void)
{
	char *program = current();
	struct text *all = 0;

	for (int rank = CURRENT + MOST; rank >= PLUMBING; rank--)
		for (struct wire *wire = wires + WIRES - 1; wire >= wires; wire--)
			if (*wire->name > ' ' && rank == rank_of(wire, program))
				add_wire(&all, wire);
	return all;
}

static long count_programs(void)
{
	long n = 0;

	for (struct program *program = 0; (program = program_each(program));)
		n += *program->name != 0;
	return n;
}

static long count_wires(void)
{
	long n = 0;

	for (struct wire *wire = wires; wire < wires + WIRES; wire++)
		n += *wire->name > ' ';
	return n;
}

struct text *say_silk(void)
{
	static const char labels[][12] = { "cpu      ", "ram      ", "programs ", "wires    ", "up       " };
	const long values[] = { 0, (used * PAGE >> 20) + 1, count_programs(), count_wires(), ticks / HERTZ };
	struct text *all = 0;
	const char *at = logo;

	for (int row = 0; row < 5; row++) {
		for (; *at && *at != '\n'; at++)
			add_byte(&all, *at);
		at += *at != 0;
		text_say(&all, "  ");
		text_say(&all, labels[row]);
		if (!row)
			text_say(&all, cpu_name());
		else
			text_number(&all, values[row]);
		if (row == 1) {
			text_say(&all, " of ");
			text_number(&all, ram * PAGE >> 20);
			text_say(&all, " MB");
		}
		text_say(&all, row == 4 ? " s\n" : "\n");
	}
	return all;
}

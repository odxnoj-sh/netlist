#include "net.h"

struct rule rules[RULES];
int rule_count;

int push(struct run *run, int type, union value value)
{
	if (run->depth == DEPTH) {
		value_free(type, value);
		return fail("too deep", "", "");
	}
	run->stack[run->depth].type = type;
	run->stack[run->depth++].is = value;
	return DONE;
}

void pop(struct run *run, int count)
{
	while (count--) {
		run->depth--;
		value_free(run->stack[run->depth].type, run->stack[run->depth].is);
	}
}

static int bad(void)
{
	return fail("bad op", "", "");
}

static int push_number(struct run *run)
{
	union value value;

	if (run->end - run->at < (long)sizeof value.number)
		return bad();
	memcpy(&value.number, run->at, sizeof value.number);
	run->at += sizeof value.number;
	return push(run, INT, value);
}

static int push_text(struct run *run)
{
	u8 *bytes = run->at + sizeof(u32);
	u32 length;

	if (run->end < bytes)
		return bad();
	memcpy(&length, run->at, sizeof length);
	if (run->end - bytes < length || length > LONGEST)
		return bad();
	run->at = bytes + length;
	return push(run, TEXT, (union value){ .text = text_make(bytes, length) });
}

static int push_wire(struct run *run)
{
	char *name = (char *)run->at;
	struct wire *wire;

	run->at += strlen(name) + 1;
	if (run->count == SOURCES)
		return fail("too many wires", "", "");
	wire = run->known ? run->known[run->count] : wire_find(name);
	if (!wire)
		return fail("no wire ", name, "");
	if (value_size(wire->how, wire->now) > LONGEST)
		return fail(name, " is a picture", "");
	run->found[run->count++] = wire;
	return push(run, wire->how & TEXT, value_hold(wire->how, wire->now));
}

static int join(struct run *run)
{
	int parts = run->at < run->end ? *run->at++ : DEPTH + 1, fits = 1;
	struct text *text = 0;
	char digit[24], *s;

	if (parts > run->depth)
		return bad();
	for (int i = run->depth - parts; i < run->depth; i++) {
		union value is = run->stack[i].is;

		if (run->stack[i].type == INT) {
			s = decimal(digit + sizeof digit, is.number);
			fits &= text_add(&text, s, strlen(s));
		} else if (is.text) {
			fits &= text_add(&text, is.text->bytes, is.text->length);
		}
	}
	if (!fits || (text && text->length > LONGEST)) {
		text_free(text);
		return fail("text too long", "", "");
	}
	pop(run, parts);
	return push(run, TEXT, (union value){ .text = text });
}

static int lift(struct run *run)
{
	int over = run->at < run->end ? *run->at++ : DEPTH, from = run->depth - 1 - over, type;
	union value value;

	if (from < 0)
		return bad();
	type = run->stack[from].type;
	value = run->stack[from].is;
	memmove(run->stack + from, run->stack + from + 1, over * sizeof *run->stack);
	run->stack[run->depth - 1].type = type;
	run->stack[run->depth - 1].is = value;
	return DONE;
}

static int choose(struct run *run)
{
	int depth = run->depth - 3;
	union value value;

	if (depth < 0)
		return bad();
	if (run->stack[depth].type != INT)
		return fail("? wants a number", "", "");
	if (run->stack[depth + 1].type != run->stack[depth + 2].type)
		return fail("a number and a text do not mix", "", "");
	value = run->stack[depth + (run->stack[depth].is.number ? 1 : 2)].is;
	value_hold(run->stack[depth + 1].type, value);
	pop(run, 3);
	return push(run, run->stack[depth + 1].type, value);
}

static long compute(u8 op, long a, long b)
{
	switch (op) {
	case '*': return (u64)a * b;
	case '/': return !b ? 0 : b == -1 ? (long)-(u64)a : a / b;
	case '%': return !b || b == -1 ? 0 : a % b;
	case '+': return (u64)a + b;
	case '-': return (u64)a - b;
	case '&': return a && b;
	case '|': return a || b;
	case '<': return a < b;
	case '>': return a > b;
	case 'l': return a <= b;
	case 'g': return a >= b;
	case '=': return a == b;
	case 'n': return a != b;
	}
	return 0;
}

static int one(struct run *run, u8 op)
{
	int top = run->depth - 1;
	char name[2] = { op == '~' ? '-' : op, 0 };

	if (top < 0)
		return bad();
	if (run->stack[top].type != INT)
		return fail(name, " wants a number", "");
	run->stack[top].is.number = op == '!' ? !run->stack[top].is.number : -(u64)run->stack[top].is.number;
	return DONE;
}

static int two(struct run *run, u8 op)
{
	int a = run->depth - 2, b = a + 1;
	long number;

	if (a < 0)
		return bad();
	if (run->stack[a].type != run->stack[b].type)
		return fail("a number and a text do not mix", "", "");
	if (run->stack[a].type == INT) {
		if (run->once && !run->stack[b].is.number && member(op, "/%"))
			return fail("division by zero", "", "");
		number = compute(op, run->stack[a].is.number, run->stack[b].is.number);
	} else {
		if (!member(op, "<>lg=n"))
			return fail((char[2]){ op, 0 }, " wants numbers", "");
		number = compute(op, text_compare(run->stack[a].is.text, run->stack[b].is.text), 0);
	}
	pop(run, 2);
	return push(run, INT, (union value){ .number = number });
}

static int step(struct run *run)
{
	u8 op = *run->at++;

	switch (op) {
	case 'i': return push_number(run);
	case 't': return push_text(run);
	case 'w': return push_wire(run);
	case 'j': return join(run);
	case 'c': return system_call(run);
	case 'u': return lift(run);
	case '?': return choose(run);
	case '!':
	case '~': return one(run, op);
	}
	return member(op, "*/%+-&|<>lg=n") ? two(run, op) : bad();
}

int evaluate(struct run *run)
{
	int result = DONE;

	while (run->at < run->end && result == DONE)
		result = step(run);
	if (result == DONE && run->depth != 1)
		return bad();
	return result;
}

static int hit(struct rule *rule)
{
	for (int i = 0; i < rule->count; i++)
		if (rule->from[i]->ticked)
			return 1;
	return 0;
}

static void apply(struct rule *rule)
{
	struct run run = { .at = rule->is.code, .end = rule->is.end, .known = rule->from };

	if (evaluate(&run) == DONE) {
		wire_set(rule->target, run.stack[0].is);
	} else {
		pop(&run, run.depth);
		lose();
	}
}

void rule_run(void)
{
	for (struct rule *rule = rules; rule < rules + rule_count && !booting; rule++)
		if (hit(rule))
			apply(rule);
}

void rule_refresh(void)
{
	for (struct rule *rule = rules; rule < rules + rule_count; rule++)
		if (!(rule->target->how & EVENT))
			apply(rule);
	settle();
}

struct rule *rule_of(struct wire *target)
{
	for (struct rule *rule = rules; rule < rules + rule_count; rule++)
		if (rule->target == target)
			return rule;
	return 0;
}

struct rule *rule_using(struct wire *wire)
{
	for (struct rule *rule = rules; rule < rules + rule_count; rule++)
		for (int i = 0; i < rule->count; i++)
			if (rule->from[i] == wire)
				return rule;
	return 0;
}

static int loops(struct rule *new)
{
	int before, after = 0, back;

	new->target->ticked = 1;
	do {
		before = after;
		after = 0;
		for (struct rule *rule = rules; rule < rules + rule_count; rule++) {
			rule->target->ticked |= rule != new && hit(rule);
			after += rule->target->ticked;
		}
	} while (after > before);
	back = hit(new);
	for (struct wire *wire = wires; wire < wires + WIRES; wire++)
		wire->ticked = 0;
	return back;
}

static void rule_free(struct rule *rule)
{
	text_free(rule->op);
	for (int i = 0; i < rule->count; i++)
		if (*rule->from[i]->name)
			wire_tidy(rule->from[i]);
}

void rule_drop(struct wire *target)
{
	struct rule *rule = rule_of(target), old;

	if (!rule)
		return;
	old = *rule;
	memmove(rule, rule + 1, (rules + --rule_count - rule) * sizeof *rule);
	rule_free(&old);
}

int rule_add(struct statement *statement, struct run *run, struct text *op)
{
	struct wire *to = system_target(statement->name, run->stack[0].type);
	struct rule *rule = to ? rule_of(to) : 0, before = { 0 };

	if (!to)
		return FAILED;
	if (rule)
		before = *rule;
	else if (rule_count == RULES)
		return fail("too many wires", "", "");
	else
		rule = rules + rule_count++;
	*rule = (struct rule){ *statement, text_hold(op), to, { 0 }, run->count };
	memcpy(rule->from, run->found, run->count * sizeof *run->found);
	if (loops(rule))
		fail(statement->name, " would feed itself", "");
	else if (!log_statement(statement))
		fail("disk full", "", "");
	else {
		if (!booting)
			wire_set(to, value_hold(to->how, run->stack[0].is));
		rule_free(&before);
		return DONE;
	}
	text_free(op);
	*rule = before;
	if (!before.target)
		rule_count--;
	return FAILED;
}

#include "net.h"

struct wire wires[WIRES];
static struct end ends[ENDS];
static union value queues[ENDS][QUEUE];
static struct wire *pending[WIRES], *landed[WIRES];
static int waiting;

struct wire *wire_find(char *name)
{
	if (*name)
		for (struct wire *wire = wires; wire < wires + WIRES; wire++)
			if (!strcmp(wire->name, name))
				return wire;
	return 0;
}

struct wire *wire_make(char *name, int how)
{
	struct wire *wire = wire_find(name);

	for (int i = 0; !wire && i < WIRES; i++)
		if (!*wires[i].name) {
			wire = wires + i;
			memcpy(wire->name, name, strlen(name) + 1);
			wire->how = how & (TEXT | EVENT);
		}
	if (!wire || (wire->how ^ how) & (TEXT | EVENT))
		return 0;
	wire->how |= how & KEPT;
	return wire;
}

void wire_set(struct wire *wire, union value value)
{
	if (wire->how & EVENT && wire->how & TEXT && !value.text)
		return;
	if (wire->pending)
		value_free(wire->how, wire->next);
	else
		pending[waiting++] = wire;
	wire->pending = 1;
	wire->next = value;
}

void wire_number(struct wire *wire, long number)
{
	wire_set(wire, (union value){ .number = number });
}

void wire_text(struct wire *wire, const void *bytes, u64 length)
{
	wire_set(wire, (union value){ .text = text_make(bytes, length) });
}

void wire_tidy(struct wire *wire)
{
	struct end *end = wire->ends;

	if (wire->how & KEPT)
		return;
	while (end && !(end->how & OUT))
		end = end->next;
	if (wire->ends || rule_of(wire) || rule_using(wire)) {
		if (!end && !rule_of(wire) && !(wire->how & EVENT))
			wire_set(wire, (union value){ 0 });
		return;
	}
	settle();
	value_free(wire->how, wire->now);
	memset(wire, 0, sizeof *wire);
}

struct end *end_make(char *name, int how, char *owner, struct program *program)
{
	struct wire *wire = wire_make(name, how);
	struct end **last, *end = ends;

	if (!wire)
		return 0;
	while (end < ends + ENDS && end->wire)
		end++;
	if (end == ends + ENDS) {
		wire_tidy(wire);
		return 0;
	}
	for (last = &wire->ends; *last;)
		last = &(*last)->next;
	*last = end;
	*end = (struct end){ .wire = wire, .program = program, .owner = owner, .how = how, .queue = queues[end - ends] };
	end->fresh = how & IN && !(how & EVENT) && wire->now.number;
	return end;
}

int end_next(struct end *end)
{
	int how = end->wire->how;

	if (how & EVENT ? !end->count : !end->fresh)
		return 0;
	value_free(how, end->reading);
	if (how & EVENT) {
		end->reading = end->queue[end->first++ % QUEUE];
		end->count--;
	} else {
		end->reading = value_hold(how, end->wire->now);
		end->fresh = 0;
	}
	end->at = 0;
	return 1;
}

void end_free(struct end *end)
{
	struct wire *wire = end->wire;
	struct end **from = &wire->ends;

	while (end_next(end))
		;
	value_free(wire->how, end->reading);
	while (*from != end)
		from = &(*from)->next;
	*from = end->next;
	end->wire = 0;
	wire_tidy(wire);
}

static void arrive(struct end *end)
{
	struct wire *wire = end->wire;

	if (end->program && end->program->state == EXITED)
		return;
	if (!(wire->how & EVENT))
		end->fresh = 1;
	else {
		if (end->count == QUEUE) {
			value_free(wire->how, end->queue[end->first++ % QUEUE]);
			end->count--;
			lose();
		}
		end->queue[(end->first + end->count++) % QUEUE] = value_hold(wire->how, wire->now);
	}
	if (end->program)
		program_wake(end->program);
}

static int same(struct wire *wire)
{
	if (wire->how & EVENT)
		return 0;
	if (wire->how & TEXT)
		return !text_compare(wire->now.text, wire->next.text);
	return wire->now.number == wire->next.number;
}

static void land(struct wire *wire)
{
	union value before = wire->now;

	wire->pending = 0;
	if (same(wire)) {
		value_free(wire->how, wire->next);
		return;
	}
	wire->now = wire->next;
	if (wire->how & KEPT && !rule_of(wire) && !log_value(wire)) {
		wire->now = before;
		value_free(wire->how, wire->next);
		system_trouble("disk full");
		return;
	}
	if (is_image(wire->how, wire->now) || is_image(wire->how, before))
		system_changed(wire);
	value_free(wire->how, before);
	wire->ticked = 1;
	wire->beat = ticks;
	for (struct end *end = wire->ends; end; end = end->next)
		if (end->how & IN && end != wire->writer)
			arrive(end);
}

void settle(void)
{
	while (waiting) {
		int count = waiting;

		waiting = 0;
		memcpy(landed, pending, count * sizeof *landed);
		for (int i = 0; i < count; i++)
			land(landed[i]);
		rule_run();
		for (int i = 0; i < count; i++) {
			landed[i]->ticked = 0;
			landed[i]->writer = 0;
		}
	}
}

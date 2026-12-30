#include "net.h"

enum { PROGRAMS = 64, STACK_PAGES = 14 };

static const u64 stack = 0x8000001000, image_start = 0x8000010000;
static struct program table[PROGRAMS], *ready[PROGRAMS];
static int readies;

struct program *program_find(char *name)
{
	for (struct program *program = table; program < table + PROGRAMS; program++)
		if (program->state != FREE && !strcmp(program->name, name))
			return program;
	return 0;
}

struct program *program_each(struct program *after)
{
	for (struct program *program = after ? after + 1 : table; program < table + PROGRAMS; program++)
		if (program->state != FREE)
			return program;
	return 0;
}

static void enqueue(struct program *program)
{
	memmove(ready + 1, ready, readies++ * sizeof *ready);
	ready[0] = program;
	program->state = READY;
}

static void dequeue(struct program *program)
{
	int i = 0;

	while (i < readies && ready[i] != program)
		i++;
	if (i < readies)
		memmove(ready + i, ready + i + 1, (--readies - i) * sizeof *ready);
}

static int load(struct program *program, const u8 *bytes, u64 length)
{
	u8 *page = 0;

	for (int i = 0; i < STACK_PAGES; i++)
		if (!(page = space_add(program->space, stack + i * PAGE)))
			return 0;
	memcpy(page + PAGE - NAME, program->name, NAME);
	for (u64 at = 0; at < length; at += PAGE) {
		page = space_add(program->space, image_start + at);
		if (!page)
			return 0;
		memcpy(page, bytes + at, length - at < PAGE ? length - at : PAGE);
		program->end = image_start + at + PAGE;
	}
	return 1;
}

struct program *program_start(char *name, char *image, const u8 *bytes, u64 length)
{
	const u64 top = stack + STACK_PAGES * PAGE - NAME;
	struct program *program = table;

	while (program < table + PROGRAMS && program->state != FREE)
		program++;
	if (program == table + PROGRAMS || spare < RESERVE + length / PAGE || !(program->space = space_make()))
		return 0;
	memcpy(program->name, name, strlen(name) + 1);
	memcpy(program->image, image, strlen(image) + 1);
	if (!load(program, bytes, length)) {
		space_free(program->space);
		memset(program, 0, sizeof *program);
		return 0;
	}
	frame_start(&program->frame, image_start, top);
	cpu_no_reals(program->reals);
	program->frame.base = top;
	enqueue(program);
	return program;
}

static void unload(struct program *program)
{
	dequeue(program);
	if (program->space)
		space_free(program->space);
	program->space = 0;
}

void program_end(struct program *program)
{
	unload(program);
	for (int i = 0; i < program->count; i++)
		end_free(program->ends[i]);
	value_free(program->answers, program->answer);
	memset(program, 0, sizeof *program);
	settle();
}

static int next_end(struct program *program)
{
	for (int i = 0; i < program->count; i++)
		if (end_next(program->ends[i]))
			return i;
	return -1;
}

void program_hold(struct program *program)
{
	if (program->state != READY)
		return;
	dequeue(program);
	program->state = PAUSED;
}

void program_resume(struct program *program)
{
	if (program->state == PAUSED)
		enqueue(program);
}

void program_wake(struct program *program)
{
	if (program->state != ASLEEP)
		return;
	enqueue(program);
	program->frame.result = next_end(program);
}

int program_busy(void)
{
	for (int i = 0; i < readies; i++)
		if (ready[i]->ticks < PATIENCE)
			return 1;
	return 0;
}

static int owns(struct program *program, u64 start, u64 n)
{
	u64 end = start + n;

	return end >= start && ((start >= image_start && end <= program->end) ||
		(start >= stack && end <= stack + STACK_PAGES * PAGE));
}

static long open_end(struct program *program, u64 from, u64 how)
{
	char name[NAME] = " ";
	int shared = (how & GLOBAL) != 0, n = !*program->name && !shared, keeps;
	struct end *end;

	do {
		if (n == NAME || !owns(program, from, 1))
			return -1;
		name[n] = *(char *)from++;
		if (name[n] && (name[n] <= ' ' || name[n] > '~'))
			return -1;
	} while (name[n++]);
	if (*name == ' ')
		how &= ~(u64)KEPT;
	how &= ~(u64)GLOBAL;
	if (!*name || how >= GLOBAL || !(how & (IN | OUT)))
		return -1;
	for (int i = 0; i < program->count; i++)
		if (program->ends[i]->how == (int)how && !strcmp(program->ends[i]->wire->name, name))
			return i;
	if (program->count == OWN)
		return -1;
	if (shared && how & IN && !wire_find(name))
		return -1;
	keeps = shared && how & KEPT && !wire_find(name);
	end = end_make(name, how, program->name, program);
	if (!end)
		return -1;
	if (keeps)
		end->wire->made = 1;
	program->ends[program->count++] = end;
	if (*name == ' ' && how & IN)
		system_give(end);
	return program->count - 1;
}

static long read_end(struct end *end, u8 *to, u64 n)
{
	int how = end->wire->how;
	union value value;
	u64 left;

	if (!end->at && !(how & EVENT)) {
		value = value_hold(how, end->wire->now);
		value_free(how, end->reading);
		end->reading = value;
	}
	value = end->reading;
	if (!(how & TEXT)) {
		memcpy(to, &value.number, n < sizeof value.number ? n : sizeof value.number);
		return sizeof value.number;
	}
	left = value.text ? value.text->length - end->at : 0;
	if (n > left)
		n = left;
	if (n)
		memcpy(to, value.text->bytes + end->at, n);
	end->at = n ? end->at + n : 0;
	if (!n && how & EVENT) {
		value_free(how, value);
		end->reading.number = 0;
	}
	return n;
}

static void answer(struct program *program, struct end *end, union value value)
{
	int how = end->wire->how;

	for (int i = 0; program->ends[i] != end; i++)
		if (!(program->ends[i]->how & IN) && *program->ends[i]->wire->name == ' ')
			return;
	if (how & TEXT && how & EVENT && live) {
		say_bytes(value.text ? value.text->bytes : 0, value_size(TEXT, value));
	} else if (how & TEXT && how & EVENT && value.text) {
		if (value_size(TEXT, program->answer) + value.text->length > LONGEST ||
			!text_add(&program->answer.text, value.text->bytes, value.text->length))
			lose();
	} else {
		value_hold(how, value);
		value_free(program->answers, program->answer);
		program->answer = value;
	}
	program->answers = how & TEXT;
}

static long write_end(struct program *program, struct end *end, const u8 *from, u64 n)
{
	int how = end->wire->how;
	union value value;

	if (!(end->how & OUT) || n > (how & (EVENT | KEPT) ? LONGEST : LARGEST) || (!(how & TEXT) && n != sizeof value.number))
		return -1;
	if (how & TEXT)
		value.text = text_make(from, n);
	else
		memcpy(&value.number, from, n);
	if (*end->wire->name == ' ' && !(end->how & IN))
		answer(program, end, value);
	wire_set(end->wire, value);
	if (end->wire->pending)
		end->wire->writer = end;
	settle();
	return n;
}

static long wait_end(struct program *program)
{
	int end = next_end(program);

	program->ticks = 0;
	if (end < 0) {
		dequeue(program);
		program->state = ASLEEP;
	}
	return end;
}

static long grow_space(struct program *program, u64 n)
{
	u64 start = program->end;

	if (n / PAGE + RESERVE > spare)
		return 0;
	for (; program->end < start + n; program->end += PAGE)
		if (!space_add(program->space, program->end))
			return 0;
	return start;
}

static long leave(struct program *program)
{
	unload(program);
	program->state = EXITED;
	return 0;
}

void program_call(struct frame *frame)
{
	struct program *program = ready[0];
	struct end *end = frame->first < (u64)program->count ? program->ends[frame->first] : 0;
	int mine = end && owns(program, frame->second, frame->third);
	long result = -1;

	switch (frame->result) {
	case 0: result = open_end(program, frame->first, frame->second); break;
	case 1: result = mine ? read_end(end, (u8 *)frame->second, frame->third) : -1; break;
	case 2: result = mine ? write_end(program, end, (u8 *)frame->second, frame->third) : -1; break;
	case 3: result = wait_end(program); break;
	case 4: result = grow_space(program, frame->first); break;
	case 5: result = leave(program); break;
	}
	frame->result = result;
}

void program_fault(struct frame *frame)
{
	struct program *program = ready[0];
	struct text *line = 0;
	char number[24];

	text_say(&line, *program->name ? program->name : program->image);
	text_say(&line, ": fault 0x");
	text_say(&line, digits(number + sizeof number, frame->vector, 16));
	text_say(&line, " at 0x");
	text_say(&line, digits(number + sizeof number, frame->address - image_start, 16));
	system_stop(program);
	system_error(line);
}

void program_tick(void)
{
	struct program *program = ready[0];

	if (!readies)
		return;
	program->ticks++;
	memmove(ready, ready + 1, (readies - 1) * sizeof *ready);
	ready[readies - 1] = program;
}

_Noreturn void program_run(void)
{
	do {
		ether_run();
		setup_run();
		system_run();
		serial_send();
	} while (!readies && (keys_feed() || serial_feed()));
	if (readies) {
		cpu_reals(ready[0]->reals);
		cpu_run(&ready[0]->frame, ready[0]->space);
	}
	screen_draw();
	cpu_idle();
}

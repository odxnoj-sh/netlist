#include "net.h"

enum { SHARE = 100, LAG = 2 };

static char first[][2][8] = {
	{ "wires", "show" }, { "clock", "clock" }, { "cc", "cc" }, { "grep", "grep" }, { "lc", "lc" },
	{ "calc", "calc" }, { "console", "show" }, { "net", "net" }, { "sh", "sh" },
};

static struct end *op, *opened, *closed, *visited;
static struct wire *trouble, *programs, *names, *table, *silk, *lost;
static struct text *job, *wrong;
static struct statement statement;
static struct run run;
static struct program *awaited;
static u8 *at;
static int running, changed, next, refused, asked, fed, plain;
static long losses, since, told;
static char *late;
int booting = 1, live;

int fail(char *a, char *b, char *c)
{
	text_free(wrong);
	wrong = 0;
	text_say(&wrong, a);
	text_say(&wrong, b);
	text_say(&wrong, c);
	return FAILED;
}

void lose(void)
{
	losses++;
}

void system_error(struct text *line)
{
	if (awaited && awaited->state == FREE) {
		text_free(wrong);
		wrong = line;
		return;
	}
	wire_set(trouble, (union value){ .text = line });
	settle();
}

void system_trouble(char *text)
{
	late = text;
}

int is_image(int how, union value value)
{
	return how & TEXT && value.text && value.text->bytes[0] == PROGRAM;
}

static int is_plain(const u8 *image, u64 length)
{
	return image && length > PLAIN && image[PLAIN] == 1;
}

static const u8 *find_image(char *name, u64 *length)
{
	struct wire *wire = wire_find(name);

	for (const struct image *image = images; *image->name; image++)
		if (!strcmp(image->name, name)) {
			*length = image->length;
			return (const u8 *)images + image->at;
		}
	if (!wire || !is_image(wire->how, wire->now))
		return 0;
	*length = wire->now.text->length;
	return wire->now.text->bytes;
}

static struct program *spawn(char *name, char *image)
{
	u64 length;
	const u8 *bytes = find_image(image, &length);

	return bytes ? program_start(name, image, bytes, length) : 0;
}

static void add_name(struct text **names, const char *name)
{
	text_say(names, *names ? " " : "");
	text_say(names, name);
}

static void list(void)
{
	struct text *all = 0, *yours = 0;

	for (const struct image *image = images; *image->name; image++)
		add_name(&all, image->name);
	for (struct wire *wire = wires; wire < wires + WIRES; wire++) {
		int image = is_image(wire->how, wire->now) && !(wire->how & EVENT);

		if (image)
			add_name(&all, wire->name);
		if (image || wire->made)
			add_name(&yours, wire->name);
	}
	wire_set(programs, (union value){ .text = all });
	wire_set(names, (union value){ .text = yours });
	settle();
}

void system_changed(struct wire *wire)
{
	changed = 1;
	for (struct program *program = 0; (program = program_each(program));)
		program->stale |= !strcmp(program->image, wire->name);
}

static void tell_gone(char *name)
{
	wire_text(wire_make("view", TEXT | EVENT), name, strlen(name));
	settle();
}

static void forget_program(char *name)
{
	tell_gone(name);
	log_statement(&(struct statement){ 'q', name, "", "", 0, 0 });
}

static void refresh(void)
{
	char name[NAME], image[NAME];

	changed = 0;
	for (struct program *program = 0; (program = program_each(program));)
		if (program->stale && *program->name) {
			memcpy(name, program->name, NAME);
			memcpy(image, program->image, NAME);
			program_end(program);
			if (!spawn(name, image))
				forget_program(name);
		}
	list();
}

void system_stop(struct program *program)
{
	char name[NAME];
	int first = program->first;

	memcpy(name, program->name, NAME);
	program_end(program);
	if (!*name)
		return;
	if (first)
		tell_gone(name);
	else
		forget_program(name);
}

void system_start(void)
{
	op = end_make("op", IN | TEXT | EVENT, "system", 0);
	end_make("reply", OUT | TEXT | EVENT, "system", 0);
	trouble = end_make("trouble", OUT | TEXT | EVENT, "system", 0)->wire;
	opened = end_make("open", IN | TEXT | EVENT, "system", 0);
	closed = end_make("close", IN | TEXT | EVENT, "system", 0);
	visited = end_make("visit", IN | TEXT | EVENT, "system", 0);
	lost = end_make("lost", OUT | INT | LEVEL, "system", 0)->wire;
	programs = end_make("programs", OUT | TEXT | LEVEL, "system", 0)->wire;
	names = end_make("names", OUT | TEXT | LEVEL, "system", 0)->wire;
	table = end_make("wires", OUT | TEXT | LEVEL, "system", 0)->wire;
	silk = end_make("silk", OUT | TEXT | LEVEL, "system", 0)->wire;
	wire_text(end_make("help", OUT | TEXT | LEVEL, "system", 0)->wire, help, strlen(help));
	spawn("wm", "wm")->first = 1;
	list();
}

void system_tick(void)
{
	if (!booting)
		wire_set(table, (union value){ .text = say_wires() });
	if (ticks % HERTZ == 0)
		wire_set(silk, (union value){ .text = say_silk() });
	wire_number(lost, losses);
	settle();
	if (late && !job && !booting) {
		wire_text(trouble, late, strlen(late));
		late = 0;
		settle();
	}
}

static int is_name(char *name)
{
	char *s = name;

	while ((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || *s == '_' || (s > name && member(*s, ".0123456789")))
		s++;
	return !*s && s > name && s - name < NAME;
}

static void forget(struct wire *wire)
{
	wire->made = 0;
	wire->how &= ~KEPT;
	wire_tidy(wire);
}

struct wire *system_target(char *name, int type)
{
	struct wire *wire = wire_find(name);
	u64 length;

	if (wire && (wire->how & TEXT) != type)
		fail(name, type ? " is a number" : " is a text", "");
	else if (wire)
		return wire;
	else if (!is_name(name))
		fail("bad name ", name, "");
	else if (find_image(name, &length) || program_find(name))
		fail(name, " is a program", "");
	else if (!(wire = wire_make(name, type | KEPT)))
		fail("too many wires", "", "");
	else {
		wire->made = 1;
		if (log_value(wire))
			return wire;
		forget(wire);
		fail("disk full", "", "");
	}
	return 0;
}

static int save(int kind, char *name, char *other)
{
	return log_statement(&(struct statement){ kind, name, other, "", 0, 0 }) ? DONE : fail("disk full", "", "");
}

static int release(struct wire *wire)
{
	int result;

	rule_drop(wire);
	result = save('f', wire->name, "");
	if (wire->how & KEPT && !log_value(wire))
		result = fail("disk full", "", "");
	wire_tidy(wire);
	return result;
}

static int cut(char *name)
{
	struct wire *wire = wire_find(name);
	struct rule *rule = wire ? rule_using(wire) : 0;
	struct program *program = program_find(name);

	if (!wire)
		return fail("no wire ", name, "");
	if (!wire->made)
		return rule_of(wire) ? release(wire) : fail(name, " is not yours", "");
	if (rule)
		return fail(rule->target->name, " needs ", name);
	if (program)
		system_stop(program);
	rule_drop(wire);
	forget(wire);
	return save('u', name, "");
}

static int launch(char *name, char *image)
{
	struct program *program = spawn(name, image);

	if (!program)
		return fail("out of memory", "", "");
	if (save('o', name, image) == DONE)
		return DONE;
	system_stop(program);
	return FAILED;
}

static char *viewer(struct wire *wire)
{
	return !(wire->how & TEXT) ? "plot" : wire->made && !rule_of(wire) ? "nib" : "show";
}

static int open(char *name)
{
	struct wire *wire = wire_find(name);
	u64 length;

	if (program_find(name))
		return DONE;
	if (find_image(name, &length))
		return launch(name, name);
	if (!wire && !(wire = system_target(name, TEXT)))
		return FAILED;
	return launch(name, viewer(wire));
}

static void close(char *name)
{
	struct program *program = program_find(name);
	struct wire *wire = wire_find(name);

	if (!program || program->first)
		return;
	system_stop(program);
	if (wire && wire->made && wire->how & TEXT && !wire->now.text && !rule_of(wire) && !rule_using(wire))
		cut(name);
}

static int arrange(void)
{
	int result = DONE;
	u64 length;

	while (end_next(closed)) {
		close((char *)closed->reading.text->bytes);
		list();
	}
	while (end_next(visited)) {
		char *name = (char *)visited->reading.text->bytes;

		if (wire_find(name) || find_image(name, &length))
			wire_text(opened->wire, name, strlen(name));
		settle();
	}
	while (result == DONE && end_next(opened)) {
		char *name = (char *)opened->reading.text->bytes;

		result = open(name);
		if (result == FAILED)
			tell_gone(name);
		list();
	}
	return result;
}

static int set(char *name, int type, union value value)
{
	int new = !wire_find(name), result = DONE;
	struct wire *wire = system_target(name, type);

	if (!wire)
		return FAILED;
	if (rule_of(wire)) {
		result = release(wire);
		wire = system_target(name, type);
		if (!wire)
			return FAILED;
	}
	wire_set(wire, value_hold(type, value));
	settle();
	if (new && late)
		cut(name);
	return result == DONE ? arrange() : result;
}

static struct end *private(const char *name)
{
	for (int i = 0; i < awaited->count; i++)
		if (!strcmp(awaited->ends[i]->wire->name, name))
			return awaited->ends[i];
	return 0;
}

static void dismiss(void)
{
	program_end(awaited);
	awaited = 0;
}

static int hire(char *name, const u8 *bytes, u64 length, int arguments)
{
	next = run.depth - arguments;
	refused = asked = fed = 0;
	plain = is_plain(bytes, length);
	awaited = program_start("", name, bytes, length);
	return awaited ? WAITING : fail("out of memory", "", "");
}

static int take_answer(char *image, int arguments)
{
	struct end *wrong = private(" trouble");
	union value value = { 0 };
	int i = 0, type = TEXT;

	if (refused)
		return FAILED;
	if (wrong && wrong->wire->now.text)
		return fail((char *)wrong->wire->now.text->bytes, "", "");
	if (next < run.depth && !plain)
		return fail("too many values for ", image, "");
	while (i < awaited->count && awaited->ends[i]->how & IN)
		i++;
	if (i < awaited->count) {
		type = awaited->ends[i]->wire->how & TEXT;
		value = value_hold(type, awaited->answer);
	} else if (!live) {
		return fail(image, " has no answer", "");
	}
	dismiss();
	pop(&run, arguments);
	return push(&run, type, value);
}

static int employ(char *name, const u8 *bytes, u64 length)
{
	int top = run.depth;

	if (!awaited) {
		live = 1;
		return hire(name, bytes, length, 0);
	}
	if (take_answer(name, 0) == FAILED)
		return FAILED;
	say_value(run.stack[top].type, run.stack[top].is);
	return DONE;
}

static int show(char *name)
{
	struct wire *wire = wire_find(name);
	struct text *text;
	u64 length;
	const u8 *image = find_image(name, &length);
	int result;

	if (is_plain(image, length))
		return employ(name, image, length);
	if (image || (!wire && program_find(name))) {
		text = text_make(name, strlen(name));
		result = set("open", TEXT, (union value){ .text = text });
		text_free(text);
		return result;
	}
	if (!wire)
		return fail("no wire ", name, "");
	if (value_size(wire->how, wire->now) > LONGEST)
		return fail(name, " is a picture", "");
	say_value(wire->how & TEXT, wire->now);
	return DONE;
}

static int join(void)
{
	struct wire *old = wire_find(statement.name), *wire;

	if (rule_add(&statement, &run, job) == DONE)
		return DONE;
	wire = wire_find(statement.name);
	if (wire && !old)
		forget(wire);
	return FAILED;
}

static int restore(char *name, int type, union value value)
{
	struct wire *wire = wire_make(name, type | KEPT);

	if (wire)
		wire_set(wire, value_hold(type, value));
	return DONE;
}

static int reopen(char *name, char *image)
{
	struct program *program = program_find(name) ? 0 : spawn(name, image);

	if (!program && !program_find(name) && wire_find(name))
		program = spawn(name, viewer(wire_find(name)));
	if (!program)
		return FAILED;
	program_hold(program);
	return DONE;
}

static int begin(char *name, int arguments)
{
	u64 length;
	const u8 *image = find_image(name, &length);
	struct wire *wire = wire_find(name);

	if (arguments > run.depth)
		return fail("bad op", "", "");
	if (!image && wire && !arguments)
		return push(&run, wire->how & TEXT, value_hold(wire->how, wire->now));
	if (!image)
		return fail("no program ", name, "");
	live = statement.kind == 'p' && run.at == run.end && run.depth == arguments;
	return hire(name, image, length, arguments);
}

void system_give(struct end *end)
{
	struct wire *shared = wire_find(end->wire->name + 1);
	int how = end->wire->how, given = next < run.depth;
	union value value = { 0 };

	if (given && (how & TEXT) != run.stack[next].type) {
		fail(awaited->image, how & TEXT ? " wants a text for " : " wants a number for ", end->wire->name + 1);
		refused = 1;
	} else if (given) {
		value = run.stack[next++].is;
	} else if (shared && shared->how == how && !(how & EVENT)) {
		value = shared->now;
	}
	wire_set(end->wire, value_hold(how, value));
	settle();
	end->fresh = given && !(how & EVENT);
	if (given && how & EVENT) {
		wire_text(end->wire, "\4", 1);
		settle();
		fed = 1;
	}
}

int system_call(struct run *caller)
{
	u8 *call = caller->at - 1;
	int arguments = caller->at < caller->end ? *caller->at++ : 0, result;
	char *name = (char *)caller->at;

	caller->at += strlen(name) + 1;
	if (!caller->once)
		return fail(name, "() only runs at the prompt", "");
	result = awaited ? take_answer(name, arguments) : begin(name, arguments);
	if (result == WAITING)
		caller->at = call;
	return result;
}

static int end_formula(char *name)
{
	struct wire *wire = wire_find(name);

	return wire ? release(wire) : DONE;
}

static int match(char *start)
{
	u64 n = strlen(start);

	for (const struct image *image = images; *image->name; image++)
		if (!memcmp(image->name, start, n)) {
			say((char *)image->name);
			say(" ");
		}
	for (struct wire *wire = wires; wire < wires + WIRES; wire++)
		if (*wire->name > ' ' && !memcmp(wire->name, start, n)) {
			say(wire->name);
			say(" ");
		}
	unfinished = 0;
	return DONE;
}

static int perform(void)
{
	int type = run.stack[0].type;
	union value value = run.stack[0].is;

	switch (statement.kind) {
	case 'p':
		if (is_image(type, value))
			return employ(*statement.name ? statement.name : "program", value.text->bytes, value.text->length);
		say_value(type, value);
		return DONE;
	case 's': return show(statement.name);
	case '=': return set(statement.name, type, value);
	case 'w': return join();
	case 'u': return cut(statement.name);
	case 'r': return booting ? restore(statement.name, type, value) : DONE;
	case 'o': return booting ? reopen(statement.name, statement.other) : FAILED;
	case 'q': close(statement.name); return DONE;
	case 'f': return end_formula(statement.name);
	case 'n': return match(statement.name);
	}
	return fail("bad op", "", "");
}

static char *string(u8 *end)
{
	char *s = (char *)at;

	if (at > end)
		return "";
	at += strlen(s) + 1;
	return s;
}

static int read_statement(void)
{
	u8 *end = job->bytes + job->length;
	u32 length;

	statement.kind = *at++;
	statement.name = string(end);
	statement.other = string(end);
	if (end - at < (long)sizeof length)
		return fail("bad op", "", "");
	memcpy(&length, at, sizeof length);
	at += sizeof length;
	if (end - at < length)
		return fail("bad op", "", "");
	run = (struct run){ .at = at, .end = at + length };
	run.once = statement.kind != 'w';
	statement.code = at;
	statement.end = at += length;
	statement.source = string(end);
	running = 1;
	return DONE;
}

static int advance(void)
{
	int result = running ? DONE : read_statement();

	if (result == DONE && statement.code < statement.end)
		result = evaluate(&run);
	if (result == DONE)
		result = perform();
	if (result == WAITING)
		return result;
	pop(&run, run.depth);
	running = 0;
	settle();
	list();
	if (late && result == DONE) {
		result = fail(late, "", "");
		late = 0;
	}
	return result;
}

static void finish(int result)
{
	if (awaited)
		dismiss();
	if (asked)
		unfinished = 0;
	live = asked = 0;
	pop(&run, run.depth);
	running = 0;
	text_free(job);
	job = 0;
	if (!booting)
		say_line();
	if (!booting)
		say_end(result == FAILED && wrong ? (char *)wrong->bytes : "");
}

static int told_to(char kind)
{
	return op->count && op->queue[op->first % QUEUE].text->bytes[0] == kind;
}

static int wants_line(void)
{
	struct end *input = private(" input");

	if (awaited->state != ASLEEP || !input || fed)
		return 0;
	if (!asked) {
		say_reply(ASK);
		asked = 1;
	} else if (told_to('i')) {
		end_next(op);
		wire_text(input->wire, op->reading.text->bytes + 1, op->reading.text->length - 1);
		settle();
		asked = unfinished = 0;
	}
	return 1;
}

static int listens(void)
{
	for (int i = 0; i < awaited->count; i++)
		if (awaited->ends[i]->how & IN && *awaited->ends[i]->wire->name != ' ')
			return awaited->state == ASLEEP;
	return 0;
}

static int busy(void)
{
	if (awaited && (awaited->state == READY || awaited->state == PAUSED || wants_line() || listens()))
		return 1;
	return turns - since < PATIENCE && program_busy();
}

static int crowded(char *name)
{
	for (struct end *end = wire_find(name)->ends; end; end = end->next)
		if (end->count > QUEUE / 2)
			return 1;
	return 0;
}

static void stream(void)
{
	if (crowded("reply") || crowded("print"))
		program_hold(awaited);
	else
		program_resume(awaited);
	if (ticks - told < LAG)
		return;
	told = ticks;
	say_reply(MORE);
}

void system_save(void)
{
	for (struct wire *wire = wires; wire < wires + WIRES; wire++)
		if (wire->made || (wire->how & KEPT && wire->now.number))
			log_value(wire);
	for (struct program *program = 0; (program = program_each(program));)
		if (*program->name && !program->first)
			save('o', program->name, program->image);
	for (struct rule *rule = rules; rule < rules + rule_count; rule++)
		log_statement(&rule->is);
}

static int replay(void)
{
	struct program *shell = program_find("sh");
	int new;

	if (!shell) {
		for (u64 i = 0; i < sizeof first / sizeof *first && program_find("wm")->state == ASLEEP; i++)
			spawn(first[i][0], first[i][1])->first = 1;
		return 0;
	}
	if (shell->state != ASLEEP)
		return 0;
	job = log_next();
	if (job)
		return 1;
	booting = 0;
	new = log_open();
	rule_refresh();
	for (struct program *program = 0; (program = program_each(program));)
		program_resume(program);
	wire_set(silk, (union value){ .text = say_silk() });
	if (new)
		say("welcome to netlist.\n");
	say_end("");
	return 0;
}

static int next_job(void)
{
	if (!booting || !replay()) {
		do
			if (!end_next(op))
				return 0;
		while (member(op->reading.text->bytes[0], "xi"));
		job = text_hold(op->reading.text);
	}
	at = job->bytes;
	return 1;
}

static void collect(void)
{
	for (struct program *program = 0; (program = program_each(program));)
		if (program->state == EXITED && *program->name)
			system_stop(program);
}

void system_run(void)
{
	int result, over;

	collect();
	if (changed && !booting)
		refresh();
	if (arrange() == FAILED)
		system_error(text_hold(wrong));
	if (awaited && live)
		stream();
	for (int i = 0; i < SHARE; i++) {
		if (awaited && awaited->state == FREE) {
			awaited = 0;
			finish(FAILED);
		} else if (awaited && told_to('x')) {
			finish(DONE);
		}
		if (busy() || (!job && !next_job()))
			return;
		over = !running && at >= job->bytes + job->length;
		result = over ? DONE : advance();
		if (over || result == FAILED)
			finish(result);
		since = turns;
	}
}

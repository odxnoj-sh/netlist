#include "net.h"

enum { LINE = 1024, HISTORY = 4096, DEEP = 24 };
enum { STOP = 3, FINISH = 4, CLEAR = 12, WIPE = 21, CANCEL = 24, ESCAPE = 27, CONTROL = 4, MASK = 0xC0, REST = 0x80 };

static const struct {
	char word[9], kind;
} keywords[] = {
	{ "wire", 'w' }, { "cut", 'u' }, { "open", 'o' }, { "close", 'c' }, { "run", 'r' },
};

static int trouble, reply, typed, serial, printed, op, asked, ran, history, opened;
static char line[LINE], past[HISTORY + LINE], input[LONGEST], text[LONGEST + 1], out[LONGEST], requests[LONGEST];
static int length, spot, stem, escape, digit, held, outs, busy, asker, asking;
static long head, tail, asks, recalled = -1;

static char *at, wrong[2 * LINE], ops[LONGEST];
static int size, deep;

static void flush(void)
{
	if (outs > asker)
		put(asker ? ran : printed, out, outs);
	outs = asker;
}

static void show(char *bytes, long n)
{
	while (n-- > 0) {
		if (outs == sizeof out)
			flush();
		out[outs++] = *bytes++;
	}
}

static void tell(const char *s)
{
	show((char *)s, strlen(s));
}

static void refuse(char *a, char *b)
{
	if (*wrong)
		return;
	memcpy(wrong, a, strlen(a));
	memcpy(wrong + strlen(a), b, strlen(b) + 1);
}

static void emit(const void *bytes, u64 n)
{
	if (size + n > sizeof ops) {
		refuse("line too long", "");
		return;
	}
	memcpy(ops + size, bytes, n);
	size += n;
}

static void emit_byte(char c)
{
	emit(&c, 1);
}

static void emit_name(char *name)
{
	emit(name, strlen(name) + 1);
}

static int open(void)
{
	emit("\0\0\0", sizeof(u32));
	return size;
}

static void close(int start)
{
	u32 n = size - start;

	memcpy(ops + start - sizeof n, &n, sizeof n);
}

static int is_digit(char c)
{
	return c >= '0' && c <= '9';
}

static int is_letter(char c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static void space(void)
{
	while (*at == ' ' || *at == '\t')
		at++;
}

static int eat(char *s)
{
	space();
	if (memcmp(at, s, strlen(s)))
		return 0;
	at += strlen(s);
	return 1;
}

static void want(char *s)
{
	if (!eat(s))
		refuse("expected ", s);
}

static int name(char *to)
{
	int n = 0;

	space();
	if (is_letter(*at))
		while (is_letter(*at) || is_digit(*at) || *at == '.') {
			if (n == NAME - 1) {
				refuse("name too long", "");
				break;
			}
			to[n++] = *at++;
		}
	to[n] = 0;
	return n;
}

static void want_name(char *to)
{
	if (!name(to))
		refuse("expected a name", "");
}

static char keyword(void)
{
	char *start = at, word[NAME];

	name(word);
	for (u64 i = 0; i < sizeof keywords / sizeof *keywords; i++)
		if (!strcmp(keywords[i].word, word))
			return keywords[i].kind;
	at = start;
	return 0;
}

static void expression(void);

static void quote(char *bytes, u32 n)
{
	emit_byte('t');
	emit(&n, sizeof n);
	emit(bytes, n);
}

static int list(char *close)
{
	int n = 0;

	if (eat(close))
		return 0;
	do {
		expression();
		n++;
	} while (eat(","));
	want(close);
	return n;
}

static int hex(char c)
{
	return is_digit(c) ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

static char escaped(void)
{
	char c = at[1];

	if (!c)
		return *at;
	at++;
	if (c == 'x' && hex(at[1]) >= 0 && hex(at[2]) >= 0) {
		at += 2;
		return hex(at[-1]) << 4 | hex(*at);
	}
	return c == 'n' ? '\n' : c == 't' ? '\t' : c;
}

static void string(void)
{
	int start;

	emit_byte('t');
	start = open();
	for (at++; *at && *at != '"'; at++)
		emit_byte(*at == '\\' ? escaped() : *at);
	if (*at)
		at++;
	else
		refuse("unclosed string", "");
	close(start);
}

static void integer(void)
{
	const u64 most = 1ul << 63;
	u64 n = 0;

	for (; is_digit(*at); at++) {
		if (n > (most - (*at - '0')) / 10)
			refuse("number too big", "");
		n = n * 10 + *at - '0';
	}
	emit_byte('i');
	emit(&n, sizeof n);
}

static int is_value(void)
{
	space();
	return is_letter(*at) || is_digit(*at) || member(*at, "\"({");
}

static int is_pipe(void)
{
	space();
	return *at == '|' && at[1] != '|';
}

static void atom(int leads);

static int arguments(void)
{
	int n = 0;

	if (eat("("))
		return list(")");
	for (; !*wrong && is_value(); n++)
		atom(0);
	return n;
}

static void call(char *word, int count)
{
	emit_byte('c');
	emit_byte(count);
	emit_name(word);
}

static void atom(int leads)
{
	char word[NAME];

	space();
	if (eat("(")) {
		expression();
		want(")");
	} else if (eat("{")) {
		int n = list("}");

		emit_byte('j');
		emit_byte(n);
	} else if (*at == '"') {
		string();
	} else if (is_digit(*at)) {
		integer();
	} else if (name(word) && (*at == '(' || (leads && (is_value() || is_pipe())))) {
		call(word, arguments());
	} else if (*word) {
		emit_byte('w');
		emit_name(word);
	} else {
		refuse("expected a value", "");
	}
}

static void unary(void)
{
	if (++deep > DEEP) {
		refuse("too deep", "");
	} else if (eat("!")) {
		unary();
		emit_byte('!');
	} else if (eat("-")) {
		unary();
		emit_byte('~');
	} else {
		atom(1);
	}
	deep--;
}

static const struct {
	char text[3], code;
	int rank;
} operators[] = {
	{ "||", '|', 1 }, { "&&", '&', 2 }, { "==", '=', 3 }, { "!=", 'n', 3 },
	{ "<=", 'l', 4 }, { ">=", 'g', 4 }, { "<", '<', 4 }, { ">", '>', 4 },
	{ "+", '+', 5 }, { "-", '-', 5 }, { "*", '*', 6 }, { "/", '/', 6 }, { "%", '%', 6 },
};

static int operator(int rank)
{
	const int count = sizeof operators / sizeof *operators;

	for (int i = 0; i < count; i++)
		if (operators[i].rank >= rank && eat((char *)operators[i].text))
			return i;
	return -1;
}

static void binary(int rank)
{
	int i;

	unary();
	while (!*wrong && (i = operator(rank)) >= 0) {
		binary(operators[i].rank + 1);
		emit_byte(operators[i].code);
	}
}

static void expression(void)
{
	if (*wrong)
		return;
	binary(1);
	if (!*wrong && eat("?")) {
		expression();
		want(":");
		expression();
		emit_byte('?');
	}
	while (!*wrong && is_pipe()) {
		char word[NAME];
		int n;

		at++;
		want_name(word);
		n = arguments();
		emit_byte('u');
		emit_byte(n);
		call(word, n + 1);
	}
}

static char begin(char first[NAME])
{
	char *start = at, kind = keyword();

	if (kind && name(first)) {
		if (kind == 'w')
			want("=");
		return kind;
	}
	at = start;
	if (name(first)) {
		if (eat("=") && *at != '=')
			return '=';
		at = start;
		name(first);
		space();
		if (!*at || *at == ';')
			return 's';
	}
	*first = 0;
	at = start;
	return 'p';
}

static void statement(void)
{
	char first[NAME] = "", *start = at, kind = begin(first);
	int code, window = member(kind, "oc");

	emit_byte(window ? '=' : kind == 'r' ? 'p' : kind);
	emit_name(window ? kind == 'o' ? "open" : "close" : first);
	emit_byte(0);
	code = open();
	deep = 0;
	if (window) {
		quote(first, strlen(first));
	} else if (kind == 'r') {
		emit_byte('w');
		emit_name(first);
		call("cc", 1);
	} else if (!member(kind, "su")) {
		expression();
	}
	close(code);
	space();
	if (*at && *at != ';')
		refuse("unexpected ", at);
	while (at > start && at[-1] == ' ')
		at--;
	emit(start, kind == 'w' ? at - start : 0);
	emit_byte(0);
}

static void compile(char *from)
{
	at = from;
	size = 0;
	*wrong = 0;
	if (strlen(from) >= LINE)
		refuse("line too long", "");
	while (!*wrong) {
		while (eat(";"))
			;
		if (!*at)
			break;
		statement();
	}
}

static int cells(int from, int to)
{
	int n = 0;

	for (; from < to; from++)
		n += (line[from] & MASK) != REST;
	return n;
}

static void back(int n)
{
	while (n--)
		tell("\b");
}

static int beside(int i, int step)
{
	do
		i += step;
	while (i > 0 && i < length && (line[i] & MASK) == REST);
	return i;
}

static void go(int to)
{
	if (to < spot)
		back(cells(to, spot));
	else
		show(line + spot, to - spot);
	spot = to;
}

static void insert(char c)
{
	if (length == LINE - 1)
		return;
	memmove(line + spot + 1, line + spot, length - spot);
	line[spot] = c;
	length++;
	show(line + spot, length - spot);
	spot++;
	back(cells(spot, length));
}

static void erase(void)
{
	int end = spot;

	if (!spot)
		return;
	go(beside(spot, -1));
	memmove(line + spot, line + end, length - end);
	length -= end - spot;
	show(line + spot, length - spot);
	tell(" ");
	back(cells(spot, length) + 1);
}

static void replace(char *with)
{
	go(length);
	while (length > stem)
		erase();
	while (*with && *with != '\n')
		insert(*with++);
}

static void remember(void)
{
	long n = read(history, past, HISTORY), last = n - length - 1, cut = 0;

	line[length] = '\n';
	if (!length || (last >= 0 && !memcmp(past + last, line, length + 1) && (!last || past[last - 1] == '\n')))
		return;
	memcpy(past + n, line, length + 1);
	n += length + 1;
	while (n - cut > HISTORY)
		while (past[cut++] != '\n')
			;
	put(history, past + cut, n - cut);
}

static void recall(int step)
{
	long n = read(history, past, HISTORY), next = recalled < 0 ? n : recalled;

	stem = recalled < 0 ? length : stem;
	past[n] = 0;
	do {
		if (next == (step < 0 ? 0 : n))
			return;
		if (step < 0)
			for (next--; next && past[next - 1] != '\n'; next--)
				;
		else
			while (past[next++] != '\n')
				;
	} while (next < n && memcmp(past + next, line, stem));
	replace(next < n ? past + next + stem : "");
	recalled = next < n ? next : -1;
}

static int is_part(int i)
{
	return is_letter(line[i]) || is_digit(line[i]) || line[i] == '.' || line[i] < 0;
}

static int word_left(void)
{
	int i = spot;

	while (i && !is_part(i - 1))
		i--;
	while (i && is_part(i - 1))
		i--;
	return i;
}

static int word_right(void)
{
	int i = spot;

	while (i < length && !is_part(i))
		i++;
	while (i < length && is_part(i))
		i++;
	return i;
}

static void move(char c)
{
	int by_word = held & CONTROL;
	int left = by_word ? word_left() : spot ? beside(spot, -1) : 0;
	int right = by_word ? word_right() : spot < length ? beside(spot, 1) : spot;

	switch (c) {
	case 'A': recall(-1); return;
	case 'B': recall(1); return;
	case 'C': go(right); break;
	case 'D': go(left); break;
	case 'H': go(0); break;
	case 'F': go(length); break;
	case '3':
		recalled = -1;
		if (spot < length) {
			go(beside(spot, 1));
			erase();
		}
	}
}

static void prompt(void)
{
	tell("> ");
	show(line, length);
	back(cells(spot, length));
}

static void stop(void)
{
	put(op, "x", 1);
	head = tail;
	if (asking)
		tell("\n");
	asking = length = spot = 0;
}

static void gather(int from)
{
	long n = read(from, text, LONGEST);

	for (long i = 0; i < n && tail < LONGEST; i++)
		if (busy && (text[i] == STOP || text[i] == CANCEL))
			stop();
		else
			input[tail++] = text[i];
}

static void complain(void)
{
	show(text, read(trouble, text, LONGEST));
	tell("\n");
}

static void hear(void)
{
	if (asks > LONGEST - PAGE)
		return;
	requests[asks + read(asked, requests + asks, PAGE - 1)] = 0;
	asks += strlen(requests + asks) + 1;
}

static void key(char c);

static void hear_reply(void)
{
	long n = read(reply, text, sizeof text) - 1;

	if (n < 0)
		return;
	if (text[n] == OVER) {
		text[n < LINE ? n : LINE] = 0;
		refuse(text, "");
		busy = 0;
		return;
	}
	show(text, n);
	if (text[n] == MORE)
		return;
	asking = !asker;
	if (asking)
		put(opened, "console", 7);
	else
		put(op, "i\4", 2);
}

static void run(void)
{
	flush();
	put(op, ops, size);
	for (busy = 1; busy;) {
		int ticked = wait();

		if (ticked == typed || ticked == serial)
			gather(ticked);
		else if (ticked == asked)
			hear();
		else if (ticked == trouble)
			complain();
		else if (ticked == reply)
			hear_reply();
		while (asking && head < tail)
			key(input[head++]);
		if (head == tail)
			head = tail = 0;
		if (!asker)
			flush();
	}
}

static void perform(void)
{
	if (!*wrong && size)
		run();
	if (*wrong) {
		tell(wrong);
		tell("\n");
	}
}

static void serve(void)
{
	char *command = requests;
	long n = strlen(requests) + 1;

	while (*command && *command++ != '\n')
		;
	for (char *c = command; *c; c++)
		*c = *c == '\n' ? ';' : *c;
	asker = outs = command - requests;
	memcpy(out, requests, asker);
	compile(command);
	asks -= n;
	memmove(requests, requests + n, asks);
	perform();
	put(ran, out, outs);
	asker = outs = 0;
}

static void complete(void)
{
	int from = spot, had, common = 0, count = 0;
	char *names = text, *next;

	while (from && is_part(from - 1))
		from--;
	had = spot - from;
	if (asking || !had)
		return;
	flush();
	size = 0;
	emit_byte('n');
	emit(line + from, had);
	emit("\0\0\0\0\0\0", 7);
	asker = outs = 1;
	run();
	memcpy(names, out + 1, outs - 1);
	names[outs - 1] = 0;
	asker = outs = 0;
	for (char *at = names; *at; at = next + 1) {
		for (next = at; *next != ' '; next++)
			;
		common = count++ ? common : next - at;
		while (memcmp(names, at, common))
			common--;
	}
	for (int i = had; i < common; i++)
		insert(names[i]);
	if (count == 1) {
		insert(' ');
	} else if (count && common == had) {
		tell("\n");
		tell(names);
		tell("\n");
		prompt();
	}
}

static void send_line(void)
{
	size = 0;
	emit_byte('i');
	emit(line, length);
	emit_byte('\n');
	put(op, ops, size);
	asking = length = spot = 0;
}

static void enter(void)
{
	tell("\n");
	if (asking) {
		send_line();
		return;
	}
	remember();
	line[length] = 0;
	length = spot = 0;
	compile(line);
	perform();
	prompt();
}

static void press(char c)
{
	recalled = -1;
	switch (c) {
	case '\n': enter(); break;
	case '\b': erase(); break;
	case '\t': complete(); break;
	case FINISH:
		if (asking && !length) {
			put(op, "i\4", 2);
			asking = 0;
			tell("\n");
		}
		break;
	case STOP:
		length = spot = 0;
		tell("\n");
		prompt();
		break;
	case CLEAR:
		tell("\f");
		prompt();
		break;
	case WIPE:
	case CANCEL:
		stem = 0;
		replace("");
		break;
	default:
		if (c < 0 || (c >= ' ' && c < 127))
			insert(c);
	}
}

static void key(char c)
{
	if (escape == 2 && (is_digit(c) || c == ';')) {
		held = digit ? c - '1' : 0;
		digit = digit ? digit : c;
	} else if (escape == 2) {
		escape = 0;
		move(c == '~' ? digit : c);
	} else if (escape || c == ESCAPE) {
		escape = c == ESCAPE ? 1 : c == '[' ? 2 : 0;
		digit = held = 0;
	} else {
		press(c);
	}
}

int main(void)
{
	typed = wire("typed", IN | TEXT | EVENT);
	serial = wire("serial", IN | TEXT | EVENT);
	reply = wire("reply", IN | TEXT | EVENT);
	trouble = wire("trouble", IN | TEXT | EVENT);
	asked = wire("run", IN | TEXT | EVENT);
	history = wire("history", IN | OUT | TEXT | LEVEL | KEPT);
	op = wire("op", OUT | TEXT | EVENT);
	printed = wire("print", OUT | TEXT | EVENT);
	ran = wire("ran", OUT | TEXT | EVENT);
	opened = wire("open", OUT | TEXT | EVENT);
	size = 0;
	run();
	prompt();
	for (;;) {
		int ticked;

		while (head < tail)
			key(input[head++]);
		head = tail = 0;
		flush();
		if (asks)
			serve();
		if (head < tail || asks)
			continue;
		ticked = wait();
		if (ticked == typed || ticked == serial) {
			gather(ticked);
		} else if (ticked == asked) {
			hear();
		} else if (ticked == trouble) {
			tell("\n");
			complain();
			prompt();
		}
	}
}

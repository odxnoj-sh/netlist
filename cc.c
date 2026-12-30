#include "net.h"

enum { WORD = 64, SYMBOLS = 3000, TYPES = 3000, MEMBERS = 2000, PARAMETERS = 3000, PATCHES = 8000, CASES = 500, MACROS = 1000, LATER = 200 };
enum { NESTED = 64, MOST_VALUES = 32, MOVES = 200, EXPANSION = 4 * LONGEST, INCLUDED = 2 * LONGEST };
enum { END, NUMBER, STRING, NAMED, SIGN };
enum { NONE, CHAR, BYTE, SHORT, HALF, INTEGER, UNSIGNED, LONG, ULONG, FLOAT, DOUBLE, BOOL, HOLE, SIMPLE };
enum { SCALAR, POINTER, ARRAY, RECORD, UNION, ROUTINE };
enum { CONSTANT, LOCAL, DATA, BLANK, FUNCTION, ABSOLUTE, MEMORY, HELD, VALUE, ALIAS, TAG };
enum { BLANK_SIZE = 1, MAIN_CALL = 14, REGISTERS = 6, ROOM = 48000, MOST = 1 << 30, STACK = 1 << 20, PAINT = 1, SPAN = 1 << 26 };

struct type {
	int kind, to, first, known, spreads;
	long count, size, align;
};

struct part {
	char name[WORD];
	int owner, type, bits, shift;
	long at;
};

struct symbol {
	char name[WORD];
	int kind, type, ready, link;
	long at;
};

struct parameter {
	char name[WORD];
	int type;
};

struct item {
	int kind, type, addressed, bits, shift;
	long at;
};

struct patch {
	int kind, line, wide;
	long at, to;
};

struct move {
	long from, size, to;
};

struct label {
	long value, at;
};

struct spot {
	char name[WORD];
	int line;
	long at, jumps;
};

struct macro {
	char name[WORD];
	const char *body, *names;
	int count, spreads, busy;
};

struct level {
	const char *left, *file;
	struct macro *macro;
	int line, is_file;
	long expanded;
};

struct slice {
	const char *at;
	long length;
};

struct mark {
	long codes, datas;
	int patches;
};

double read_real(const char **at);

#define LIBRARY(X) \
	X(printf) X(fprintf) X(sprintf) X(snprintf) X(vfprintf) X(snprintf_at) X(scanf) X(fscanf) X(sscanf) X(puts) X(fputs) X(putchar) \
	X(fputc) X(getchar) X(fgetc) X(ungetc) X(gets) X(fgets) X(fflush) X(fopen) X(fclose) X(fread) X(fwrite) X(fseek) \
	X(ftell) X(feof) X(perror) X(standard_file) X(standard_error) X(failed) \
	X(malloc) X(calloc) X(realloc) X(free) X(rand) X(srand) X(abs) X(labs) X(atoi) X(atol) X(atof) X(strtol) \
	X(strtoul) X(strtod) X(qsort) X(bsearch) X(atexit) X(abort) X(getenv) \
	X(time) X(clock) X(localtime) X(mktime) X(strftime) X(asctime) X(ctime) X(sleep) \
	X(strcpy) X(strncpy) X(strcat) X(strncat) X(strncmp) X(strcasecmp) X(strncasecmp) X(strchr) X(strrchr) X(strstr) \
	X(strtok) X(strdup) X(strspn) X(strcspn) X(strpbrk) X(memchr) X(strerror) \
	X(isdigit) X(isxdigit) X(isupper) X(islower) X(isalpha) X(isalnum) X(isspace) X(isblank) X(ispunct) X(isprint) \
	X(isgraph) X(iscntrl) X(toupper) X(tolower) X(setjmp) X(longjmp) \
	X(sqrt) X(fabs) X(floor) X(ceil) X(trunc) X(round) X(rint) X(fmod) X(sin) X(cos) X(tan) X(asin) X(acos) X(atan) \
	X(atan2) X(exp) X(exp2) X(log) X(log2) X(log10) X(pow) X(sinh) X(cosh) X(tanh) X(cbrt) X(hypot) X(ldexp) \
	X(frexp) X(modf) X(fmin) X(fmax)

#define DECLARE(name) void name();
#define ENTRY(name) { #name, name },

LIBRARY(DECLARE)
void leave(int code);

static const struct {
	char name[16];
	void *at;
} library[] = {
	{ "exit", leave },
	{ "wire", wire }, { "get", get }, { "put", put }, { "wait", wait }, { "grow", grow }, { "exit", exit },
	{ "read", read }, { "mine", mine }, { "title", title }, { "place", place }, { "listed", listed }, { "parse", parse },
	{ "scrolled", scrolled }, { "visit", visit }, { "holds", holds }, { "is_code", is_code }, { "days", days },
	{ "memcpy", memcpy }, { "memmove", memmove }, { "memset", memset }, { "memcmp", memcmp },
	{ "strlen", strlen }, { "strcmp", strcmp }, { "member", member }, { "digits", digits }, { "decimal", decimal },
	LIBRARY(ENTRY)
};

static const struct {
	char text[4], code;
	int rank;
} operators[] = {
	{ "||", 'O', 1 }, { "&&", 'A', 2 }, { "|", '|', 3 }, { "^", '^', 4 }, { "&", '&', 5 },
	{ "==", '=', 6 }, { "!=", 'n', 6 }, { "<", '<', 7 }, { ">", '>', 7 }, { "<=", 'l', 7 }, { ">=", 'g', 7 },
	{ "<<", 'L', 8 }, { ">>", 'R', 8 }, { "+", '+', 9 }, { "-", '-', 9 },
	{ "*", '*', 10 }, { "/", '/', 10 }, { "%", '%', 10 },
};

static const u16 pops[REGISTERS] = { 0x5F, 0x5E, 0x5A, 0x59, 0x4158, 0x4159 };

static const char signs[][4] = {
	"...", "<<=", ">>=", "==", "!=", "<=", ">=", "&&", "||", "<<", ">>", "->", "++", "--",
	"+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=",
};

static const char idle_words[][14] = {
	"const", "volatile", "extern", "register", "inline", "static", "typedef", "restrict", "auto", "_Noreturn",
	"__inline", "__restrict", "__const", "__extension__", "_Thread_local",
};

static const char type_words[][9] = {
	"void", "char", "short", "int", "long", "unsigned", "signed", "float", "double", "_Bool", "struct", "union", "enum",
};

extern const char header[], standard[], image[], library_end[], standard_end[];

static char source[LONGEST + 8], word[WORD], string[LONGEST], message[256], running[WORD];
static const char *at, *file;
static u64 lowest;
static long number, length;
static int letters;
static int token, number_type, line, here, before, stopped;

static struct type types[TYPES];
static struct part parts[MEMBERS];
static struct symbol symbols[SYMBOLS];
static char later[LATER][WORD];
static struct parameter parameters[PARAMETERS];
static struct patch patches[PATCHES];
static struct move moves[MOVES];
static struct label labels[CASES];
static struct spot spots[CASES];
static struct macro macros[MACROS];
static struct level levels[NESTED];
static char expansion[EXPANSION], spelling[EXPANSION], included[INCLUDED];
static int type_count, part_count, symbol_count, patch_count, move_count, label_count, later_count, globals, spot_count, parameter_count, macro_count;
static int nested, bottom, groups, testing, scope, outmost, inside, looping, switching, fixed, alias, external, returns, sized, aligned;

static u8 code[LONGEST], data[LONGEST];
static long expanded, protected, spelled, copied;
static long codes, given, datas, blanks, frame, deepest, whole, stretched, breaks, continues, other;
static struct item it;

static void note(const char *s)
{
	long n = strlen(message), more = strlen(s);

	if (n + more < (long)sizeof message)
		memcpy(message + n, s, more + 1);
}

static void stop(int where, const char *a, const char *b)
{
	char digits[24];

	if (stopped)
		return;
	stopped = 1;
	token = END;
	*message = 0;
	if (file) {
		note(file);
		note(":");
	}
	note(decimal(digits + sizeof digits, where));
	note(": ");
	note(a);
	note(b);
	note("\n");
}

static void full(void)
{
	stop(here, "program too big", "");
}

static int is_letter(char c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static int digit(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	return c >= 'A' && c <= 'F' ? c - 'A' + 10 : 99;
}

static int is_part(char c)
{
	return is_letter(c) || digit(c) < 10;
}

static int is_blank(char c)
{
	return c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v';
}

static int is_broken(const char *s)
{
	return *s == '\\' && s[1] == '\n';
}

static void skip_line(void)
{
	for (; *at && *at != '\n'; at++) {
		if (at[0] == '/' && at[1] == '*') {
			for (at += 2; *at && (at[0] != '*' || at[1] != '/'); at++)
				line += *at == '\n';
		} else if (is_broken(at)) {
			line++;
			at++;
		}
		if (!*at)
			return;
	}
}

static void skip_comment(void)
{
	for (at += 2; *at && (at[0] != '*' || at[1] != '/'); at++)
		line += *at == '\n';
	if (*at)
		at += 2;
}

static void skip_blanks(void)
{
	for (;;) {
		if (is_blank(*at)) {
			at++;
		} else if (is_broken(at)) {
			line++;
			at += 2;
		} else if (at[0] == '/' && at[1] == '*') {
			skip_comment();
		} else {
			return;
		}
	}
}

static const char *past_blanks(const char *s)
{
	while (is_blank(*s) || is_broken(s))
		s += 1 + (*s == '\\');
	return s;
}

static const char *past_piece(const char *s)
{
	char first = *s++;

	if (first == '"' || first == '\'') {
		while (*s && *s != '\n' && *s != first)
			s += 1 + (*s == '\\' && s[1]);
		return s + (*s == first);
	}
	if (is_part(first) || first == PAINT || (first == '.' && digit(*s) < 10))
		while (is_part(*s) || (*s == '.' && digit(first) < 10))
			s++;
	else if (first == '/' && *s == '*') {
		for (s++; *s && (s[0] != '*' || s[1] != '/'); s++)
			;
		return *s ? s + 2 : s;
	} else if (first == '/' && *s == '/')
		while (*s && *s != '\n')
			s++;
	else if (first == '\\' && *s == '\n')
		s++;
	return s;
}

static int is_gap(const char *s)
{
	return is_blank(*s) || is_broken(s) || *s == '\n' || (*s == '/' && (s[1] == '/' || s[1] == '*'));
}

static struct macro *find_macro(const char *name)
{
	for (struct macro *macro = macros + macro_count; macro-- > macros;)
		if (!strcmp(macro->name, name))
			return macro;
	return 0;
}

static void write(const char *from, long n)
{
	if (expanded + n >= EXPANSION) {
		full();
		return;
	}
	memcpy(expansion + expanded, from, n);
	expanded += n;
}

static void enter(const char *text, struct macro *macro, long base)
{
	struct level *level = levels + nested;

	if (nested == NESTED) {
		full();
		return;
	}
	nested++;
	*level = (struct level){ .left = at, .macro = macro, .line = line, .expanded = base, .file = file };
	if (macro)
		macro->busy = 1;
	at = text;
}

static void leave_level(void)
{
	struct level *level = levels + --nested;

	at = level->left;
	line = level->line;
	file = level->file;
	if (level->macro)
		level->macro->busy = 0;
	expanded = level->expanded > protected ? level->expanded : protected;
}

static void read_name(void);
static void next(void);
static long constant(void);

static void add_macro(void)
{
	struct macro *macro;

	skip_blanks();
	if (!is_letter(*at))
		stop(line, "expected a name", "");
	read_name();
	if (stopped)
		return;
	macro = find_macro(word);
	if (!macro && macro_count == MACROS) {
		full();
		return;
	}
	macro = macro ? macro : macros + macro_count++;
	memset(macro, 0, sizeof *macro);
	memcpy(macro->name, word, WORD);
	if (*at == '(') {
		macro->names = ++at;
		for (; *at && *at != ')' && *at != '\n'; at++) {
			macro->count += !macro->count && !is_blank(*at);
			macro->count += *at == ',';
			macro->spreads |= *at == '.';
		}
		at += *at == ')';
	}
	macro->body = past_blanks(at);
}

static void drop_macro(void)
{
	struct macro *macro;

	skip_blanks();
	read_name();
	macro = find_macro(word);
	if (macro)
		*macro->name = 0;
}

static int decide(void)
{
	long base = expanded, n;
	const char *start = expansion + expanded, *end;
	struct item kept = it;
	int floor = bottom, kept_before = before, kept_here = here;

	while (*at && *at != '\n' && !stopped) {
		end = past_piece(at);
		if (is_gap(at)) {
			line += is_broken(at);
			write(" ", 1);
		} else if (end - at == 7 && !memcmp(at, "defined", 7)) {
			int closed;

			at = end;
			skip_blanks();
			closed = *at == '(';
			at += closed;
			skip_blanks();
			read_name();
			skip_blanks();
			end = at + closed;
			write(find_macro(word) ? " 1 " : " 0 ", 3);
		} else {
			write(at, end - at);
		}
		at = end;
	}
	write("", 1);
	enter(start, 0, base);
	if (stopped)
		return 0;
	bottom = nested;
	testing++;
	next();
	n = constant();
	if (token != END)
		stop(line, "bad #if", "");
	testing--;
	bottom = floor;
	if (!stopped)
		leave_level();
	it = kept;
	before = kept_before;
	here = kept_here;
	return n != 0;
}

static int is_word(const char *s)
{
	return !strcmp(word, s);
}

static void skip_group(int chosen)
{
	for (int level = 0; !stopped;) {
		skip_line();
		if (!*at) {
			stop(line, "no #endif", "");
			return;
		}
		at++;
		line++;
		skip_blanks();
		if (*at != '#')
			continue;
		at++;
		skip_blanks();
		if (!is_letter(*at))
			continue;
		read_name();
		if (is_word("if") || is_word("ifdef") || is_word("ifndef")) {
			level++;
		} else if (is_word("endif") && !level--) {
			groups--;
			return;
		} else if (!level && !chosen && (is_word("else") || (is_word("elif") && decide()))) {
			return;
		}
	}
}

static int include(void)
{
	char name[NAME];
	int n = 0, from;
	long got;

	skip_blanks();
	if (*at != '"')
		return 0;
	for (at++; *at && *at != '"' && *at != '\n' && n < NAME - 1; at++)
		name[n++] = *at;
	name[n] = 0;
	skip_line();
	from = wire(name, IN | TEXT | LEVEL | GLOBAL);
	got = copied + LONGEST + WORD < INCLUDED && from >= 0 ? read(from, included + copied + n + 1, LONGEST) : 0;
	if (got <= 0) {
		stop(line, "no ", name);
		return 1;
	}
	memcpy(included + copied, name, n + 1);
	enter(included + copied + n + 1, 0, expanded);
	if (stopped)
		return 1;
	levels[nested - 1].is_file = 1;
	file = included + copied;
	copied += n + 1 + got;
	included[copied++] = 0;
	line = 1;
	return 1;
}

static void direct(void)
{
	at++;
	skip_blanks();
	*word = 0;
	if (is_letter(*at))
		read_name();
	if (is_word("define")) {
		add_macro();
	} else if (is_word("undef")) {
		drop_macro();
	} else if (is_word("include")) {
		if (include())
			return;
	} else if (is_word("if") || is_word("ifdef") || is_word("ifndef")) {
		int wanted = !is_word("ifndef"), plain = is_word("if"), is;

		if (!plain) {
			skip_blanks();
			read_name();
		}
		is = plain ? decide() : (find_macro(word) != 0) == wanted;
		groups++;
		if (!is)
			skip_group(0);
	} else if (is_word("else") || is_word("elif") || is_word("endif")) {
		if (!groups)
			stop(line, "no #if", "");
		if (is_word("endif"))
			groups--;
		else
			skip_group(1);
	} else if (is_word("error")) {
		char text[WORD];
		int n = 0;

		skip_blanks();
		while (at[n] && at[n] != '\n' && n < WORD - 1) {
			text[n] = at[n];
			n++;
		}
		text[n] = 0;
		stop(line, text, "");
	} else if (*word && !is_word("pragma") && !is_word("warning") && !is_word("line")) {
		stop(line, "unknown #", word);
	}
	skip_line();
}

static void skip(void)
{
	while (!stopped) {
		skip_blanks();
		if (!*at) {
			if (nested <= bottom)
				return;
			leave_level();
		} else if (*at == '\n') {
			line++;
			at++;
		} else if (*at == '#' && (!nested || levels[nested - 1].is_file)) {
			direct();
		} else if (at[0] == '/' && at[1] == '/') {
			skip_line();
		} else {
			return;
		}
	}
}

static double real_of(long bits)
{
	double x;

	memcpy(&x, &bits, sizeof x);
	return x;
}

static long bits_of(double x)
{
	long bits;

	memcpy(&bits, &x, sizeof bits);
	return bits;
}

static int is_real(int type)
{
	return type == FLOAT || type == DOUBLE;
}

static long fit(long n, int type)
{
	switch (type) {
	case CHAR: return (char)n;
	case BYTE: return (u8)n;
	case SHORT: return (short)n;
	case HALF: return (u16)n;
	case INTEGER: return (int)n;
	case UNSIGNED: return (u32)n;
	case BOOL: return n != 0;
	}
	return n;
}

static long fit_real(double x, int type)
{
	return bits_of(type == FLOAT ? (float)x : x);
}

static long read_digits(int radix, int most)
{
	u64 n = 0;

	for (; digit(*at) < radix && most; at++, most--)
		n = n * radix + digit(*at);
	return n;
}

static void read_fraction(const char *from)
{
	double x;

	at = from;
	x = read_real(&at);
	number_type = *at && member(*at, "fF") ? FLOAT : DOUBLE;
	at += *at && member(*at, "fFlL");
	number = fit_real(x, number_type);
}

static void read_hex_fraction(void)
{
	double x = number;
	int power = 0, minus;

	if (*at == '.')
		for (at++; digit(*at) < 16; at++, power -= 4)
			x = x * 16 + digit(*at);
	if (*at == 'p' || *at == 'P') {
		at++;
		minus = *at == '-';
		at += *at == '-' || *at == '+';
		power += minus ? -read_digits(10, 5) : read_digits(10, 5);
	}
	for (; power > 0; power--)
		x *= 2;
	for (; power < 0; power++)
		x /= 2;
	number_type = *at && member(*at, "fF") ? FLOAT : DOUBLE;
	at += *at && member(*at, "fFlL");
	number = fit_real(x, number_type);
}

static void read_number(void)
{
	const char *from = at;
	int radix = 10, positive = 0, wide = 0;

	if (*at == '0' && at[1])
		radix = member(at[1], "xX") ? 16 : member(at[1], "bB") ? 2 : 8;
	at += radix == 16 || radix == 2 ? 2 : 0;
	token = NUMBER;
	number = read_digits(radix, 99);
	if (radix == 16 && *at && member(*at, ".pP")) {
		read_hex_fraction();
		return;
	}
	if (*at && (*at == '.' || (radix != 16 && member(*at, "eE")) || (radix == 8 && digit(*at) < 10))) {
		read_fraction(from);
		return;
	}
	for (; *at && member(*at, "uUlL"); at++)
		if (member(*at, "uU"))
			positive = 1;
		else
			wide = 1;
	if (is_part(*at))
		stop(line, "bad number", "");
	number_type = wide ? LONG : INTEGER;
	if (positive)
		number_type++;
	while (number_type < ULONG && (fit(number, number_type) != number || (number_type % 2 && number < 0)))
		number_type += positive || (radix == 10 && number >= 0) ? 2 : 1;
}

static long read_escape(void)
{
	static const char from[] = "ntrbfave", to[] = "\n\t\r\b\f\a\v\x1b";
	char c = *at;

	if (digit(c) < 8)
		return read_digits(8, 3);
	at += c != 0;
	if (c == 'x')
		return read_digits(16, 2);
	for (int i = 0; from[i]; i++)
		if (from[i] == c)
			return to[i];
	return c;
}

static long read_wide(void)
{
	u8 c = *at++;
	int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0;
	long code = more ? c & (0x3F >> more) : c;

	for (; more && (*at & 0xC0) == 0x80; more--)
		code = code << 6 | (*at++ & 0x3F);
	return code;
}

static void add_byte(long c)
{
	if (length < LONGEST - 8)
		string[length++] = c;
}

static void add_wide(long code)
{
	int more = code >= 0x10000 ? 3 : code >= 0x800 ? 2 : code >= 0x80;

	if (letters != CHAR) {
		long size = types[letters].size;

		if ((length + 2) * size < LONGEST)
			memcpy(string + length++ * size, &code, size);
		return;
	}
	add_byte(more ? (0xFF80 >> more & 0xFF) | code >> 6 * more : code);
	while (more--)
		add_byte(0x80 | (code >> 6 * more & 0x3F));
}

static int prefix(void)
{
	int n = *at == 'u' && at[1] == '8' ? 2 : *at == 'L' || *at == 'u' || *at == 'U';

	return at[n] == '"' || at[n] == '\'' ? n : 0;
}

static void skip_prefix(void)
{
	letters = *at == 'L' ? INTEGER : *at == 'U' ? UNSIGNED : *at == 'u' && at[1] != '8' ? HALF : CHAR;
	at += prefix();
}

static void add_letter(void)
{
	if (*at == '\\' && at[1] != 'u' && at[1] != 'U') {
		at++;
		if (letters == CHAR)
			add_byte(read_escape());
		else
			add_wide(read_escape());
	} else if (*at == '\\') {
		at += 2;
		add_wide(read_digits(16, at[-1] == 'u' ? 4 : 8));
	} else if (letters == CHAR) {
		add_byte(*at++);
	} else {
		add_wide(read_wide());
	}
}

static int expand(void);

static int continues_string(void)
{
	char kept[WORD];
	const char *start;
	int level;

	for (;;) {
		skip();
		at += prefix();
		if (*at == '"')
			return 1;
		if (!is_letter(*at) || stopped)
			return 0;
		start = at;
		level = nested;
		memcpy(kept, word, WORD);
		read_name();
		if (!expand()) {
			if (nested == level)
				at = start;
			memcpy(word, kept, WORD);
			return 0;
		}
	}
}

static void read_string(void)
{
	length = 0;
	do {
		at++;
		while (*at != '"') {
			if (is_broken(at)) {
				at += 2;
				line++;
				continue;
			}
			if (!*at || *at == '\n' || (length + 3) * types[letters].size > LONGEST - 8) {
				stop(line, "unclosed string", "");
				return;
			}
			add_letter();
		}
		at++;
	} while (continues_string());
	memset(string + length * types[letters].size, 0, 4);
	token = stopped ? END : STRING;
}

static void read_quoted(void)
{
	at++;
	length = number = 0;
	if (*at != '\'')
		add_letter();
	number_type = letters == UNSIGNED ? UNSIGNED : INTEGER;
	memcpy(&number, string, types[letters].size);
	number = fit(number, letters);
	token = NUMBER;
	if (*at == '\'')
		at++;
	else
		stop(line, "unclosed character", "");
}

static void read_name(void)
{
	int n = 0;

	for (; is_part(*at); at++) {
		if (n == WORD - 1) {
			stop(line, "name too long", "");
			return;
		}
		word[n++] = *at;
	}
	word[n] = 0;
	token = NAMED;
}

static void read_sign(void)
{
	const int count = sizeof signs / sizeof *signs;
	int i = 0, n;

	while (i < count && memcmp(at, signs[i], strlen(signs[i])))
		i++;
	n = i < count ? strlen(signs[i]) : 1;
	memcpy(word, at, n);
	word[n] = 0;
	at += n;
	token = SIGN;
}

static int place_of(const char *name, long n, struct macro *macro)
{
	const char *names = macro->names;

	if (n == 11 && !memcmp(name, "__VA_ARGS__", 11))
		return macro->spreads ? macro->count - 1 : -1;
	for (int i = 0; i < macro->count; i++) {
		names = past_blanks(names);
		if (!memcmp(names, name, n) && !is_part(names[n]))
			return i;
		while (*names != ',' && *names != ')' && *names)
			names++;
		names++;
	}
	return -1;
}

static struct slice trimmed(const char *from, const char *to)
{
	while (from < to && is_gap(from))
		from = past_piece(from);
	while (to > from && (is_blank(to[-1]) || to[-1] == '\n'))
		to--;
	return (struct slice){ from, to - from };
}

static int read_values(struct macro *macro, struct slice *values)
{
	const char *start = ++at;
	int count = 0, level = 0;

	for (; *at && (level || *at != ')') && count < MOST_VALUES; at = past_piece(at)) {
		level += (*at == '(' || *at == '[' || *at == '{') - (*at == ')' || *at == ']' || *at == '}');
		if (*at == '\n' || is_broken(at))
			line++;
		if (*at != ',' || level || (macro->spreads && count == macro->count - 1))
			continue;
		values[count++] = trimmed(start, at);
		start = at + 1;
	}
	if (*at != ')' || count == MOST_VALUES) {
		stop(line, "expected )", "");
		return 0;
	}
	values[count] = trimmed(start, at++);
	count += macro->count || values[count].length;
	while (count < macro->count && macro->spreads && count == macro->count - 1)
		values[count++] = (struct slice){ start, 0 };
	if (count != macro->count)
		stop(line, "wrong count of values for ", macro->name);
	return count;
}

static void spell(const char *from, long n)
{
	if (spelled + n >= EXPANSION) {
		full();
		return;
	}
	memcpy(spelling + spelled, from, n);
	spelled += n;
}

static struct slice expand_value(struct slice raw)
{
	long base = expanded, start = spelled;
	const char *copy = expansion + expanded, *from;
	int floor = bottom;

	write(raw.at, raw.length);
	write("", 1);
	for (char *c = expansion + base; *c && !stopped; c++)
		*c = *c == '\n' ? ' ' : *c;
	enter(copy, 0, base);
	bottom = nested;
	while (!stopped) {
		skip();
		from = at;
		if (!*at)
			break;
		if (is_letter(*at)) {
			struct macro *macro;

			read_name();
			macro = find_macro(word);
			if (macro && macro->busy) {
				char paint = PAINT;

				spell(&paint, 1);
			} else if (expand()) {
				continue;
			}
			spell(word, strlen(word));
		} else {
			at = past_piece(at);
			spell(from, at - from);
		}
		if (is_gap(at) || !*at)
			spell(" ", 1);
	}
	bottom = floor;
	if (!stopped)
		leave_level();
	return (struct slice){ spelling + start, spelled - start };
}

static void quote(struct slice raw)
{
	const char *end = raw.at + raw.length, *next;

	write("\"", 1);
	for (const char *from = raw.at; from < end; from = next) {
		next = past_piece(from);
		if (is_gap(from)) {
			while (next < end && is_gap(next))
				next = past_piece(next);
			write(" ", 1);
			continue;
		}
		for (const char *c = from; c < next; c++) {
			if (*c == '"' || (*c == '\\' && member(*from, "\"'")))
				write("\\", 1);
			write(c, 1);
		}
	}
	write("\"", 1);
}

static void build(struct macro *macro, struct slice *raw, struct slice *values)
{
	const char *end;
	long start = expanded;
	int joins = 0, i;

	for (const char *from = macro->body; *from && *from != '\n' && !stopped; from = end) {
		end = past_piece(from);
		if (is_gap(from)) {
			write(" ", 1);
			continue;
		}
		if (from[0] == '#' && from[1] == '#') {
			while (expanded > start && expansion[expanded - 1] == ' ')
				expanded--;
			joins = 1;
			end = past_blanks(from + 2);
			continue;
		}
		if (*from == '#' && macro->names) {
			from = past_blanks(end);
			end = past_piece(from);
			i = place_of(from, end - from, macro);
			if (i < 0)
				stop(line, "expected a name after #", "");
			else
				quote(raw[i]);
			continue;
		}
		i = macro->names && is_letter(*from) ? place_of(from, end - from, macro) : -1;
		if (i >= 0) {
			const char *after = past_blanks(end);

			if (joins && !raw[i].length && macro->spreads && i == macro->count - 1 && expanded > start &&
				expansion[expanded - 1] == ',')
				expanded--;
			if (joins || (after[0] == '#' && after[1] == '#')) {
				write(raw[i].at, raw[i].length);
			} else {
				write(" ", 1);
				write(values[i].at, values[i].length);
				write(" ", 1);
			}
		} else {
			write(from, end - from);
		}
		joins = 0;
	}
	write("", 1);
}

static int expand(void)
{
	struct slice raw[MOST_VALUES + 1], values[MOST_VALUES + 1];
	struct macro *macro = find_macro(word);
	long base, kept = spelled;
	char name[WORD];
	int count = 0;

	if (!macro || macro->busy || stopped)
		return 0;
	if (macro->names) {
		memcpy(name, word, WORD);
		skip();
		memcpy(word, name, WORD);
		token = NAMED;
		if (*at != '(' || stopped)
			return 0;
		count = read_values(macro, raw);
	}
	base = expanded;
	for (int i = 0; i < count && !stopped; i++)
		values[i] = expand_value(raw[i]);
	build(macro, raw, values);
	spelled = kept;
	if (stopped)
		return 0;
	enter(expansion + base, macro, base);
	return !stopped;
}

static void read_token(void)
{
	skip();
	if (stopped)
		return;
	here = line;
	letters = CHAR;
	if (*at && prefix())
		skip_prefix();
	if (!*at) {
		token = END;
	} else if (is_letter(*at) && !prefix()) {
		read_name();
	} else if (*at == PAINT) {
		at++;
		read_name();
	} else if (digit(*at) < 10 || (*at == '.' && digit(at[1]) < 10)) {
		read_number();
	} else if (*at == '"') {
		read_string();
	} else if (*at == '\'') {
		read_quoted();
	} else {
		read_sign();
	}
}

static void next(void)
{
	char mark;
	int painted;

	if ((u64)&mark < lowest)
		stop(here, "too deep", "");
	before = here;
	do {
		skip();
		painted = *at == PAINT;
		read_token();
	} while (token == NAMED && !painted && expand());
	if (stopped)
		token = END;
	if (token == NAMED && is_word("__LINE__")) {
		token = NUMBER;
		number_type = INTEGER;
		number = line;
	} else if (token == NAMED && (is_word("__FILE__") || is_word("__func__") || is_word("__FUNCTION__"))) {
		const char *name = !is_word("__FILE__") ? running : file ? file : "text";

		token = STRING;
		letters = CHAR;
		length = strlen(name);
		memcpy(string, name, length + 1);
	}
}

static int is(const char *s)
{
	return (token == NAMED || token == SIGN) && !strcmp(word, s);
}

static int eat(const char *s)
{
	if (!is(s))
		return 0;
	next();
	return 1;
}

static void want(const char *s)
{
	if (!eat(s))
		stop(before, "expected ", s);
}

static int ends(const char *s)
{
	if (token == END)
		want(s);
	return token == END || eat(s);
}

static void want_name(char *to)
{
	if (token != NAMED) {
		stop(before, "expected a name", "");
		*to = 0;
		return;
	}
	memcpy(to, word, WORD);
	next();
}

static long rounded(long n, long to)
{
	return (n + to - 1) / to * to;
}

static int is_record(int type)
{
	return types[type].kind == RECORD || types[type].kind == UNION;
}

static int new_type(int kind, int to, long count, long size, long align)
{
	if (type_count == TYPES) {
		full();
		return INTEGER;
	}
	types[type_count] = (struct type){ .kind = kind, .to = to, .count = count, .size = size, .align = align };
	return type_count++;
}

static int add_type(int kind, int to, long count, long size, long align)
{
	for (int i = SIMPLE; i < type_count; i++)
		if (types[i].kind == kind && types[i].to == to && types[i].count == count)
			return i;
	return new_type(kind, to, count, size, align);
}

static int pointer_to(int type)
{
	return add_type(POINTER, type, 0, 8, 8);
}

static int array_of(int type, long count)
{
	long size = types[type].size;

	if (count < 0 || (size && count > MOST / size)) {
		stop(here, "bad size", "");
		return INTEGER;
	}
	return add_type(ARRAY, type, count, count * size, types[type].align);
}

static int target(int type)
{
	return types[type].kind == POINTER || types[type].kind == ARRAY ? types[type].to : -1;
}

static int find_global(const char *name)
{
	int i = (inside ? globals : symbol_count) - 1;

	while (i >= outmost && (symbols[i].kind == TAG || strcmp(symbols[i].name, name)))
		i--;
	return i < outmost ? -1 : i;
}

static int add_later(const char *name)
{
	int i = 0;

	while (i < later_count && strcmp(later[i], name))
		i++;
	if (i == LATER) {
		full();
		return 0;
	}
	if (i == later_count)
		memcpy(later[later_count++], name, strlen(name) + 1);
	return i;
}

static int same(int a, int b)
{
	struct type *x = types + a, *y = types + b;

	if (a == b)
		return 1;
	if (x->kind != y->kind)
		return 0;
	switch (x->kind) {
	case SCALAR: return x->size == y->size && is_real(a) == is_real(b);
	case POINTER: return !x->to || !y->to || same(x->to, y->to);
	case ARRAY: return same(x->to, y->to) && (x->count == y->count || !x->count || !y->count);
	case ROUTINE:
		if (!same(x->to, y->to) || (x->known && y->known && (x->count != y->count || x->spreads != y->spreads)))
			return 0;
		for (int i = 0; i < x->count && x->known && y->known; i++)
			if (!same(parameters[x->first + i].type, parameters[y->first + i].type))
				return 0;
		return 1;
	}
	return 0;
}

static int find(const char *name, int tag)
{
	for (int i = symbol_count - 1; i >= 0; i--)
		if ((symbols[i].kind == TAG) == tag && !strcmp(symbols[i].name, name))
			return i;
	return -1;
}

static int add_symbol(const char *name, int kind, int type, long place)
{
	struct symbol *symbol = symbols + symbol_count;

	if (find(name, kind == TAG) >= scope)
		stop(before, "already have ", name);
	if (symbol_count == SYMBOLS) {
		full();
		return 0;
	}
	memcpy(symbol->name, name, strlen(name) + 1);
	symbol->kind = kind;
	symbol->type = type;
	symbol->at = place;
	symbol->ready = 0;
	symbol->link = symbol_count;
	return symbol_count++;
}

static void emit(int n, u64 bytes)
{
	if (codes + n > LONGEST) {
		full();
		return;
	}
	while (n--)
		code[codes++] = bytes >> n * 8;
}

static void emit32(long n)
{
	for (int i = 0; i < 4; i++)
		emit(1, n >> i * 8 & 255);
}

static void set32(long place, long n)
{
	u32 small = n;

	memcpy(code + place, &small, sizeof small);
}

static long jump(int n, int opcode, long chain)
{
	emit(n, opcode);
	emit32(chain);
	return codes - 4;
}

static void land(long chain, long to)
{
	while (chain && !stopped) {
		u32 link;

		memcpy(&link, code + chain, sizeof link);
		set32(chain, to - chain - 4);
		chain = link;
	}
}

static void go(long to)
{
	emit(1, 0xE9);
	emit32(to - codes - 4);
}

static struct mark mark(void)
{
	return (struct mark){ codes, datas, patch_count };
}

static void rewind(struct mark to)
{
	if (stopped)
		return;
	memset(data + to.datas, 0, datas - to.datas);
	codes = to.codes;
	datas = to.datas;
	patch_count = to.patches;
}

static void add_patch(int kind, int wide, long place, long to)
{
	if (patch_count == PATCHES) {
		full();
		return;
	}
	patches[patch_count++] = (struct patch){ .kind = kind, .line = here, .wide = wide, .at = place, .to = to };
}

static void set_item(int kind, int type, long place)
{
	it = (struct item){ .kind = kind, .type = type, .at = place };
}

static void emit_read(int type)
{
	switch (type) {
	case CHAR: emit(3, 0x480FBE); break;
	case BYTE: case BOOL: emit(2, 0x0FB6); break;
	case SHORT: emit(3, 0x480FBF); break;
	case HALF: emit(2, 0x0FB7); break;
	case INTEGER: emit(2, 0x4863); break;
	case UNSIGNED: emit(1, 0x8B); break;
	case FLOAT: emit(3, 0xF30F5A); break;
	default: emit(2, 0x488B);
	}
}

static void emit_write(int size)
{
	if (size == 2)
		emit(1, 0x66);
	if (size == 8)
		emit(1, 0x48);
	emit(1, size == 1 ? 0x88 : 0x89);
}

static void emit_place(int reg, struct item *item)
{
	if (item->kind == LOCAL && item->at >= -128 && item->at < 128) {
		emit(2, (0x45 | reg << 3) << 8 | (item->at & 255));
	} else if (item->kind == LOCAL) {
		emit(1, 0x85 | reg << 3);
		emit32(item->at);
	} else if (item->kind == MEMORY) {
		emit(1, reg << 3);
	} else if (item->kind == ABSOLUTE) {
		emit(2, (4 | reg << 3) << 8 | 0x25);
		emit32(item->at);
	} else {
		emit(1, 5 | reg << 3);
		add_patch(item->kind, 0, codes, item->at);
		emit32(0);
	}
}

static void load_number(long n, int reg)
{
	if (n == (u32)n) {
		emit(1, 0xB8 | reg);
		emit32(n);
	} else if (n == (int)n) {
		emit(3, 0x48C7C0 | reg);
		emit32(n);
	} else {
		emit(2, 0x48B8 | reg);
		emit32(n);
		emit32(n >> 32);
	}
}

static void load_address(struct item *item, int reg)
{
	if (item->kind == MEMORY || item->kind == VALUE) {
		if (reg == 1)
			emit(3, 0x4889C1);
		if (reg == 6)
			emit(3, 0x4889C6);
		return;
	}
	emit(2, 0x488D);
	emit_place(reg, item);
}

static void shift(int how, int reg, int by)
{
	if (!by)
		return;
	emit(3, 0x48C100 | how | reg);
	emit(1, by);
}

static void decay(struct item *item)
{
	int type = item->type;

	if (types[type].kind != ARRAY && types[type].kind != ROUTINE)
		return;
	item->type = pointer_to(types[type].kind == ARRAY ? types[type].to : type);
	if (item->kind == MEMORY || item->kind == HELD)
		item->kind = item->kind == HELD ? HELD : VALUE;
	else
		item->addressed = 1;
}

static void load(struct item *item, int reg)
{
	if (item->type == NONE || is_record(item->type)) {
		stop(before, "not a value", "");
		return;
	}
	decay(item);
	if (item->kind == HELD) {
		emit(4, 0x488B0424);
		item->kind = MEMORY;
	}
	if (item->kind == CONSTANT) {
		load_number(item->at, reg);
	} else if (item->kind == VALUE) {
		if (reg)
			emit(3, 0x4889C1);
	} else if (item->addressed) {
		load_address(item, reg);
	} else {
		emit_read(item->type);
		emit_place(item->type == FLOAT ? 0 : reg, item);
		if (item->type == FLOAT)
			emit(5, 0x66480F7EC0 | reg);
	}
	if (item->bits) {
		shift(0xE0, reg, 64 - item->bits - item->shift);
		shift(item->type % 2 && item->type != BOOL ? 0xF8 : 0xE8, reg, 64 - item->bits);
		if (item->bits < 32)
			item->type = INTEGER;
	}
	item->bits = item->addressed = 0;
	item->kind = VALUE;
}

static void extend(int from, int to, int reg)
{
	if (to == NONE || to == from || types[to].size == 8)
		return;
	if (types[from].size < types[to].size && (from % 2 == 0 || to % 2))
		return;
	emit_read(to);
	emit(1, 0xC0 | reg * 9);
}

static void test(int type)
{
	emit(3, is_real(type) ? 0x4801C0 : 0x4885C0);
}

static void round_float(int type)
{
	if (type == FLOAT)
		emit(8, 0xF20F5AC0F30F5AC0);
}

static void to_real(int from, int to)
{
	if (from == ULONG) {
		emit(5, 0x4885C07917);
		emit(6, 0x4889C248D1E8);
		emit(6, 0x83E2014809D0);
		emit(5, 0xF2480F2AC0);
		emit(6, 0xF20F58C0EB05);
	}
	emit(5, 0xF2480F2AC0);
	round_float(to);
	emit(5, 0x66480F7EC0);
}

static void from_real(int to)
{
	emit(5, 0x66480F6EC0);
	if (to == ULONG) {
		emit(2, 0x48BA);
		emit(8, 0x000000000000E043);
		emit(5, 0x66480F6ECA);
		emit(6, 0x660F2EC17307);
		emit(7, 0xF2480F2CC0EB0E);
		emit(4, 0xF20F5CC1);
		emit(5, 0xF2480F2CC0);
		emit(5, 0x480FBAF83F);
		return;
	}
	emit(5, 0xF2480F2CC0);
	extend(LONG, to, 0);
}

static void cast(int from, int to, int reg)
{
	if (is_real(from) == is_real(to) && !(from == DOUBLE && to == FLOAT)) {
		if (!is_real(from))
			extend(from, to, reg);
		return;
	}
	if (reg)
		emit(2, 0x4891);
	if (!is_real(from)) {
		to_real(from, to);
	} else if (is_real(to)) {
		emit(5, 0x66480F6EC0);
		round_float(to);
		emit(5, 0x66480F7EC0);
	} else {
		from_real(to);
	}
	if (reg)
		emit(2, 0x4891);
}

static long cast_constant(long n, int from, int to)
{
	double x = real_of(n);

	if (to == BOOL)
		return is_real(from) ? x != 0 : n != 0;
	if (is_real(to))
		return fit_real(is_real(from) ? x : from == ULONG ? (double)(u64)n : (double)n, to);
	if (is_real(from))
		return fit(to == ULONG && x >= 9223372036854775808.0 ? (long)(u64)x : (long)x, to);
	return fit(n, to);
}

static void flag(int condition)
{
	emit(3, 0x0F90C0 | condition << 8);
	emit(3, 0x0FB6C0);
	set_item(VALUE, INTEGER, 0);
}

static void convert(int type)
{
	if (is_record(type)) {
		if (it.type != type)
			stop(before, "types do not match", "");
		return;
	}
	if (type == NONE) {
		set_item(VALUE, NONE, 0);
		return;
	}
	decay(&it);
	if (it.kind == CONSTANT) {
		it.at = cast_constant(it.at, it.type, type);
	} else if (type == BOOL) {
		load(&it, 0);
		test(it.type);
		flag(5);
	} else if (!it.addressed || types[type].size != 8 || is_real(type)) {
		load(&it, 0);
		cast(it.type, type, 0);
	}
	it.type = type;
}

static int is_nothing(struct item *item)
{
	return item->kind == CONSTANT && !item->at;
}

static void accept(int type)
{
	int wanted, given;

	decay(&it);
	wanted = target(type);
	given = target(it.type);
	if (it.type == NONE && type != NONE)
		stop(before, "not a value", "");
	else if (wanted >= 0 && given < 0 && !is_nothing(&it))
		stop(before, "expected a pointer", "");
	else if (wanted < 0 && given >= 0 && type != BOOL && type != NONE)
		stop(before, is_real(type) ? "expected a number" : "expected an int", "");
	else if (wanted > 0 && given > 0 && !same(wanted, given))
		stop(before, "types do not match", "");
	else
		convert(type);
}

static int common(int a, int b)
{
	a = a < INTEGER || a == BOOL ? INTEGER : a;
	b = b < INTEGER || b == BOOL ? INTEGER : b;
	return a > b ? a : b;
}

static int promote(void)
{
	decay(&it);
	if (target(it.type) >= 0 || is_real(it.type))
		stop(before, "expected an int", "");
	if (it.bits)
		load(&it, 0);
	convert(common(it.type, INTEGER));
	return it.type;
}

static int compares(char op)
{
	return member(op, "=n<>lg");
}

static long fold_real(char op, double a, double b, int type)
{
	switch (op) {
	case '+': return fit_real(a + b, type);
	case '-': return fit_real(a - b, type);
	case '*': return fit_real(a * b, type);
	case '/': return fit_real(a / b, type);
	case '=': return a == b;
	case 'n': return a != b;
	case '<': return a < b;
	case '>': return a > b;
	case 'l': return a <= b;
	case 'g': return a >= b;
	}
	stop(before, "expected an int", "");
	return 0;
}

static long fold(char op, long a, long b, int type)
{
	int positive = type % 2 == 0;
	u64 x = a, y = b;

	if (!b && member(op, "/%"))
		stop(before, "division by zero", "");
	switch (op) {
	case '+': return x + y;
	case '-': return x - y;
	case '*': return x * y;
	case '/': return !b ? 0 : positive ? (long)(x / y) : b == -1 ? (long)-x : a / b;
	case '%': return !b ? 0 : positive ? (long)(x % y) : b == -1 ? 0 : a % b;
	case '&': return a & b;
	case '|': return a | b;
	case '^': return a ^ b;
	case 'L': return x << (y & 63);
	case 'R': return positive ? (long)(x >> (y & 63)) : a >> (y & 63);
	case '=': return a == b;
	case 'n': return a != b;
	case '<': return positive ? x < y : a < b;
	case '>': return positive ? x > y : a > b;
	case 'l': return positive ? x <= y : a <= b;
	case 'g': return positive ? x >= y : a >= b;
	}
	return 0;
}

static int condition(char op, int positive)
{
	switch (op) {
	case '=': return 4;
	case 'n': return 5;
	case '<': return positive ? 2 : 12;
	case 'g': return positive ? 3 : 13;
	case 'l': return positive ? 6 : 14;
	}
	return positive ? 7 : 15;
}

static void operate_real(char op, int type)
{
	emit(5, 0x66480F6EC0);
	emit(5, 0x66480F6EC9);
	switch (op) {
	case '+': emit(4, 0xF20F58C1); break;
	case '-': emit(4, 0xF20F5CC1); break;
	case '*': emit(4, 0xF20F59C1); break;
	case '/': emit(4, 0xF20F5EC1); break;
	case '=':
		emit(4, 0x660F2EC1);
		emit(8, 0x0F9BC00F94C120C8);
		emit(3, 0x0FB6C0);
		return;
	case 'n':
		emit(4, 0x660F2EC1);
		emit(8, 0x0F9AC00F95C108C8);
		emit(3, 0x0FB6C0);
		return;
	case '<': case 'l':
		emit(4, 0x660F2EC8);
		flag(op == '<' ? 7 : 3);
		return;
	case '>': case 'g':
		emit(4, 0x660F2EC1);
		flag(op == '>' ? 7 : 3);
		return;
	default: stop(before, "expected an int", "");
	}
	round_float(type);
	emit(5, 0x66480F7EC0);
}

static void operate(char op, int type)
{
	int positive = type % 2 == 0;

	if (is_real(type)) {
		operate_real(op, type);
		return;
	}
	switch (op) {
	case '+': emit(3, 0x4801C8); break;
	case '-': emit(3, 0x4829C8); break;
	case '*': emit(4, 0x480FAFC1); break;
	case '&': emit(3, 0x4821C8); break;
	case '|': emit(3, 0x4809C8); break;
	case '^': emit(3, 0x4831C8); break;
	case 'L': emit(3, type == INTEGER || type == UNSIGNED ? 0x90D3E0 : 0x48D3E0); break;
	case 'R': emit(3, type == UNSIGNED ? 0x90D3E8 : type == INTEGER ? 0x90D3F8 : positive ? 0x48D3E8 : 0x48D3F8); break;
	case '/': emit(5, positive ? 0x31D248F7F1 : 0x489948F7F9); break;
	case '%':
		operate('/', type);
		emit(3, 0x4889D0);
		break;
	default:
		emit(3, 0x4839C8);
		flag(condition(op, positive));
	}
}

static void scale(int reg, int type)
{
	if (types[type].size == 1)
		return;
	if (!types[type].size)
		stop(before, "no size", "");
	emit(3, 0x4869C0 | reg * 9);
	emit32(types[type].size);
}

static long hold(void)
{
	if (it.kind != VALUE && it.kind != MEMORY)
		return 0;
	load(&it, 0);
	emit(1, 0x50);
	return codes;
}

static void fetch(struct item *left, long held)
{
	if (held && held == codes) {
		codes--;
		load(&it, 1);
	} else if (held) {
		load(&it, 1);
		emit(1, 0x58);
	} else {
		load(&it, 1);
		load(left, 0);
	}
}

static void subtract(int type)
{
	operate('-', ULONG);
	if (types[type].size > 1) {
		load_number(types[type].size, 1);
		operate('/', LONG);
	}
	set_item(VALUE, LONG, 0);
}

static int match(struct item *left, char op)
{
	int to = target(left->type), from = target(it.type), type = ULONG;

	if (to < 0 && from < 0) {
		type = common(left->type, op == 'L' || op == 'R' ? INTEGER : it.type);
		cast(left->type, type, 0);
		if (op != 'L' && op != 'R')
			cast(it.type, type, 1);
		else if (is_real(it.type))
			stop(before, "expected an int", "");
	} else if (to >= 0 && from < 0 && (op == '+' || op == '-') && !is_real(it.type)) {
		scale(1, to);
		type = left->type;
	} else if (to < 0 && op == '+' && !is_real(left->type)) {
		scale(0, from);
		type = it.type;
	} else if (!compares(op)) {
		stop(before, "bad operands", "");
	}
	return type;
}

static int moves_place(struct item *left, char op)
{
	int to = target(left->type);

	return left->addressed && left->kind != FUNCTION && (op == '+' || op == '-') && to >= 0 && types[to].size &&
		it.kind == CONSTANT && target(it.type) < 0 && !is_real(it.type);
}

static void combine(struct item *left, char op, long held)
{
	int a, b, shifts = op == 'L' || op == 'R', type;

	decay(left);
	decay(&it);
	if (left->type == NONE || it.type == NONE)
		stop(before, "not a value", "");
	if (moves_place(left, op)) {
		left->at += (op == '+' ? it.at : -it.at) * types[target(left->type)].size;
		it = *left;
		return;
	}
	a = left->type;
	b = it.type;
	if (left->kind == CONSTANT && it.kind == CONSTANT && a < SIMPLE && b < SIMPLE) {
		type = common(a, shifts ? INTEGER : b);
		if (shifts && is_real(b))
			stop(before, "expected an int", "");
		if (is_real(type))
			it.at = fold_real(op, real_of(cast_constant(left->at, a, type)), real_of(cast_constant(it.at, b, type)), type);
		else
			it.at = fold(op, fit(left->at, type), shifts ? it.at : fit(it.at, type), type);
		it.type = compares(op) ? INTEGER : type;
		if (!is_real(it.type))
			it.at = fit(it.at, it.type);
		return;
	}
	if (compares(op) && (target(a) < 0) != (target(b) < 0) && !is_nothing(target(a) < 0 ? left : &it))
		stop(before, "bad operands", "");
	fetch(left, held);
	if (op == '-' && target(a) >= 0 && target(b) >= 0) {
		subtract(target(a));
		return;
	}
	type = match(left, op);
	operate(op, type);
	if (member(op, "+-*L") && !is_real(type))
		extend(ULONG, type, 0);
	if (op == 'R' && (type == INTEGER || type == UNSIGNED))
		extend(ULONG, type, 0);
	set_item(VALUE, compares(op) ? INTEGER : type, 0);
}

static void assignment(void);

static void expression(void)
{
	do
		assignment();
	while (eat(","));
}

static void check(void)
{
	load(&it, 0);
	test(it.type);
}

static void invert(void)
{
	decay(&it);
	if (it.kind == CONSTANT) {
		set_item(CONSTANT, INTEGER, !cast_constant(it.at, it.type, BOOL));
		return;
	}
	check();
	flag(4);
}

static int aim(struct item *to)
{
	int kind = types[it.type].kind;

	if (it.kind == VALUE || it.kind == CONSTANT || it.kind == FUNCTION || it.addressed || kind == ARRAY || kind == ROUTINE)
		stop(before, "cannot be set", "");
	*to = it;
	if (it.kind != MEMORY)
		return 0;
	emit(1, 0x50);
	return 1;
}

static void store_bits(struct item *to, int held)
{
	u64 mask = to->bits == 64 ? ~0ul : (1ul << to->bits) - 1;

	if (held) {
		emit(1, 0x5E);
	} else {
		emit(2, 0x488D);
		emit_place(6, to);
	}
	load_number(mask, 1);
	emit(4, 0x4821C850);
	shift(0xE0, 0, to->shift);
	emit_read(to->type);
	emit(1, 0x16);
	load_number(~(mask << to->shift), 1);
	emit(6, 0x4821CA4809C2);
	emit_write(types[to->type].size);
	emit(2, 0x1658);
	if (to->type % 2 && to->type != BOOL) {
		shift(0xE0, 0, 64 - to->bits);
		shift(0xF8, 0, 64 - to->bits);
	}
}

static void store(struct item *to, int held)
{
	load(&it, 0);
	if (to->bits) {
		store_bits(to, held);
		return;
	}
	if (to->type == FLOAT) {
		emit(3, 0x4889C2);
		emit(5, 0x66480F6EC0);
		emit(8, 0xF20F5AC0660F7EC0);
	}
	if (held)
		emit(1, 0x59);
	emit_write(types[to->type].size);
	if (held)
		emit(1, 1);
	else
		emit_place(0, to);
	if (to->type == FLOAT)
		emit(3, 0x4889D0);
}

static void copy_bytes(long size)
{
	emit(1, 0xB9);
	emit32(size);
	emit(2, 0xF3A4);
}

static void copy(struct item *to, int held)
{
	if (it.type != to->type) {
		stop(before, "types do not match", "");
		return;
	}
	load_address(&it, 6);
	if (held)
		emit(1, 0x5F);
	else
		load_address(to, 7);
	emit(1, 0x57);
	copy_bytes(types[to->type].size);
	emit(1, 0x58);
	set_item(MEMORY, to->type, 0);
}

static void put_into(struct item *to, int held)
{
	if (is_record(to->type)) {
		copy(to, held);
	} else {
		accept(to->type);
		store(to, held);
	}
}

static void change(struct item *to, char op, int held)
{
	struct item old = *to;

	if (held)
		old.kind = HELD;
	combine(&old, op, 0);
	if (target(to->type) >= 0)
		it.type = to->type;
	convert(to->type);
	store(to, held);
}

static void step(char op, int after)
{
	struct item to, new;
	int held = aim(&to);
	long mark;

	set_item(CONSTANT, INTEGER, 1);
	change(&to, op, held);
	if (!after)
		return;
	mark = hold();
	new = it;
	set_item(CONSTANT, INTEGER, 1);
	combine(&new, op == '+' ? '-' : '+', mark);
	convert(to.type);
}

static void reserve_local(struct item *place, long size)
{
	frame = rounded(frame + size, 8);
	deepest = frame > deepest ? frame : deepest;
	if (frame > MOST)
		full();
	place->kind = LOCAL;
	place->at = -frame;
}

static void push_from(long offset)
{
	emit(3, 0xFFB424);
	emit32(offset);
}

static int read_call_values(struct type *type, int slots)
{
	int count = 0;

	if (eat(")"))
		return slots;
	do {
		assignment();
		if (count < type->count)
			accept(parameters[type->first + count].type);
		else if (type->known && !type->spreads)
			stop(before, "too many values", "");
		if (is_record(it.type))
			load_address(&it, 0);
		else
			load(&it, 0);
		emit(1, 0x50);
		count++;
	} while (eat(","));
	want(")");
	if (type->known && count < type->count)
		stop(before, "too few values", "");
	return slots + count;
}

static void call(void)
{
	int symbol = it.kind == FUNCTION ? it.at : -1, extra = 0, slots = 0, gives;
	struct item result = { 0 };
	struct type *type;

	if (symbol < 0) {
		load(&it, 0);
		emit(1, 0x50);
		extra = 1;
	}
	type = types + (target(it.type) < 0 ? NONE : target(it.type));
	if (type->kind != ROUTINE) {
		stop(before, "not a function", "");
		return;
	}
	gives = type->to;
	if (is_record(gives)) {
		result.type = gives;
		reserve_local(&result, types[gives].size);
		load_address(&result, 0);
		emit(1, 0x50);
		slots = 1;
	}
	if (type->spreads) {
		int named = slots + type->count, all = read_call_values(type, slots);

		for (int i = 0; i < named; i++)
			push_from((all - 1) * 8);
		emit(4, 0x488D8424);
		emit32((all - 1) * 8);
		emit(1, 0x50);
		slots = named + 1;
		extra += all;
	} else {
		slots = read_call_values(type, slots);
	}
	if (slots <= REGISTERS) {
		for (int i = slots; i-- > 0;)
			emit(pops[i] > 255 ? 2 : 1, pops[i]);
	} else {
		for (int i = 0; i < REGISTERS; i++) {
			emit(1, pops[i] > 255 ? 0x4C : 0x48);
			emit(3, 0x8B8424 | (pops[i] & 7) << 11);
			emit32((slots - 1 - i) * 8);
		}
		extra += slots;
	}
	if (symbol >= 0) {
		emit(1, 0xE8);
		add_patch(FUNCTION, 0, codes, symbol);
		emit32(0);
	} else {
		emit(3, 0xFF9424);
		emit32((extra - 1) * 8);
	}
	if (extra) {
		emit(3, 0x4881C4);
		emit32(extra * 8);
	}
	if (is_record(gives)) {
		it = result;
		return;
	}
	if (!is_real(gives))
		extend(ULONG, gives, 0);
	set_item(VALUE, gives, 0);
}

static long add_string(void)
{
	long size = types[letters].size, start = rounded(datas, size);

	if (start + (length + 1) * size > LONGEST) {
		full();
		return 0;
	}
	memcpy(data + start, string, (length + 1) * size);
	datas = start + (length + 1) * size;
	return start;
}

static int is_type(void);
static int read_type(void);
static long constant(void);
static void unary(void);
static void literal(int type);

static void follow(void)
{
	int type;

	decay(&it);
	type = target(it.type);
	if (type < 0) {
		stop(before, "not a pointer", "");
	} else if (types[type].kind == ROUTINE) {
		return;
	} else if (it.addressed) {
		it.addressed = 0;
		it.type = type;
	} else if (it.kind == CONSTANT) {
		set_item(ABSOLUTE, type, it.at);
	} else {
		load(&it, 0);
		set_item(MEMORY, type, 0);
	}
}

static void take_value(void)
{
	int type;

	want("(");
	unary();
	step('-', 1);
	want(",");
	type = read_type();
	want(")");
	it.type = pointer_to(is_record(type) ? pointer_to(type) : type);
	follow();
	if (is_record(type))
		follow();
}

static void select_type(void)
{
	struct mark start = mark();
	int type, chosen = 0;
	struct item found = { 0 };

	want("(");
	assignment();
	decay(&it);
	type = it.type;
	rewind(start);
	while (eat(",")) {
		int other = is("default"), matches = 0;

		if (other)
			next();
		else
			matches = read_type() == type;
		want(":");
		start = mark();
		assignment();
		if (matches || (other && !chosen)) {
			found = it;
			if (matches && chosen)
				stop(before, "already matched", "");
			chosen = matches ? 2 : 1;
			if (matches)
				break;
		}
		rewind(start);
	}
	for (int level = 0; !stopped && (level || !is(")")); next()) {
		level += is("(") - is(")");
		if (token == END)
			want(")");
	}
	want(")");
	if (!chosen)
		stop(before, "no match", "");
	it = found;
}

static void primary(void)
{
	int symbol;

	if (token == NUMBER) {
		set_item(CONSTANT, number_type, number);
		next();
	} else if (token == STRING) {
		set_item(DATA, array_of(letters, length + 1), add_string());
		next();
	} else if (eat("va_arg")) {
		take_value();
	} else if (eat("_Generic")) {
		select_type();
	} else if (token == NAMED && testing) {
		set_item(CONSTANT, INTEGER, 0);
		next();
	} else if (token == NAMED) {
		symbol = find(word, 0);
		if (symbol < 0 || symbols[symbol].kind == ALIAS) {
			stop(here, "unknown name ", word);
			return;
		}
		next();
		if (symbols[symbol].kind == FUNCTION) {
			set_item(FUNCTION, pointer_to(symbols[symbol].type), symbols[symbol].link);
			it.addressed = 1;
		} else {
			set_item(symbols[symbol].kind, symbols[symbol].type, symbols[symbol].at);
		}
	} else {
		stop(before, "expected a value", "");
	}
}

static void index(void)
{
	struct item left;
	long held;

	decay(&it);
	held = hold();
	left = it;
	expression();
	want("]");
	decay(&it);
	if (target(left.type) < 0 && target(it.type) < 0)
		stop(before, "not an array", "");
	combine(&left, '+', held);
	follow();
}

static int find_part(int type, const char *name, long *place)
{
	for (int i = 0; i < part_count; i++) {
		int found = i;

		if (parts[i].owner != type)
			continue;
		if (!*parts[i].name && is_record(parts[i].type))
			found = find_part(parts[i].type, name, place);
		else if (strcmp(parts[i].name, name))
			continue;
		if (found < 0)
			continue;
		*place += parts[i].at;
		return found;
	}
	return -1;
}

static int read_member(int type, long *place)
{
	int i = token == NAMED && is_record(type) ? find_part(type, word, place) : -1;

	if (i < 0) {
		stop(here, "no member ", token == NAMED ? word : "");
		return 0;
	}
	next();
	return i;
}

static void select(void)
{
	long place = 0;
	int i = read_member(it.type, &place);

	if (stopped)
		return;
	it.type = parts[i].type;
	it.bits = parts[i].bits;
	it.shift = parts[i].shift;
	if (it.kind != MEMORY) {
		it.at += place;
	} else if (place) {
		emit(2, 0x4805);
		emit32(place);
	}
}

static void postfix(void)
{
	for (;;) {
		if (eat("(")) {
			call();
		} else if (eat("[")) {
			index();
		} else if (eat(".")) {
			select();
		} else if (eat("->")) {
			follow();
			select();
		} else if (eat("++")) {
			step('+', 1);
		} else if (eat("--")) {
			step('-', 1);
		} else {
			return;
		}
	}
}

static void negate(char op)
{
	int type;

	unary();
	if (op == '-' && is_real(it.type)) {
		type = it.type;
		if (it.kind == CONSTANT) {
			it.at ^= 1l << 63;
			return;
		}
		load(&it, 0);
		emit(5, 0x480FBAF83F);
		set_item(VALUE, type, 0);
		return;
	}
	type = promote();
	if (it.kind == CONSTANT) {
		it.at = fit(op == '-' ? -(u64)it.at : ~(u64)it.at, type);
		return;
	}
	load(&it, 0);
	emit(3, op == '-' ? 0x48F7D8 : 0x48F7D0);
	extend(ULONG, type, 0);
}

static void set_size(int type)
{
	if (types[type].kind == POINTER && types[type].count) {
		set_item(LOCAL, ULONG, types[type].count);
		return;
	}
	if (!types[type].size && types[type].kind != RECORD)
		stop(before, "no size", "");
	set_item(CONSTANT, ULONG, types[type].size);
}

static void measure(int aligned)
{
	struct mark start = mark();
	int type;

	if (eat("(")) {
		if (is_type()) {
			type = read_type();
			want(")");
			if (is("{")) {
				literal(type);
				postfix();
				type = it.type;
				rewind(start);
			}
		} else {
			expression();
			want(")");
			postfix();
			type = it.type;
		}
	} else {
		unary();
		type = it.type;
	}
	rewind(start);
	if (aligned)
		set_item(CONSTANT, ULONG, types[type].align);
	else
		set_size(type);
}

static void address(void)
{
	unary();
	if (it.kind == FUNCTION || (types[it.type].kind == POINTER && it.addressed && types[target(it.type)].kind == ROUTINE))
		return;
	if (it.kind == VALUE || it.kind == CONSTANT || it.addressed || it.bits)
		stop(before, "has no address", "");
	it.type = pointer_to(it.type);
	if (it.kind == MEMORY)
		it.kind = VALUE;
	else if (it.kind == ABSOLUTE)
		it.kind = CONSTANT;
	else
		it.addressed = 1;
}

static void group(void)
{
	int type;

	if (!is_type()) {
		expression();
		want(")");
		postfix();
		return;
	}
	type = read_type();
	want(")");
	if (is("{")) {
		literal(type);
		postfix();
		return;
	}
	unary();
	decay(&it);
	if (type != NONE && it.type == NONE)
		stop(before, "not a value", "");
	convert(type);
}

static void unary(void)
{
	if (eat("(")) {
		group();
	} else if (eat("*")) {
		unary();
		follow();
	} else if (eat("&")) {
		address();
	} else if (eat("!")) {
		unary();
		invert();
	} else if (eat("-")) {
		negate('-');
	} else if (eat("~")) {
		negate('~');
	} else if (eat("+")) {
		unary();
		if (!is_real(it.type))
			promote();
	} else if (eat("++")) {
		unary();
		step('+', 0);
	} else if (eat("--")) {
		unary();
		step('-', 0);
	} else if (eat("sizeof")) {
		measure(0);
	} else if (is("_Alignof") || is("alignof")) {
		next();
		measure(1);
	} else {
		primary();
		postfix();
	}
}

static void binary(int rank);

static void logic(int rank)
{
	int any = rank == 1;
	struct mark start;
	long over;

	decay(&it);
	if (it.kind == CONSTANT) {
		int known = cast_constant(it.at, it.type, BOOL) == any;

		start = mark();
		binary(rank + 1);
		decay(&it);
		if (known) {
			rewind(start);
			set_item(CONSTANT, INTEGER, any);
		} else if (it.kind == CONSTANT) {
			set_item(CONSTANT, INTEGER, cast_constant(it.at, it.type, BOOL));
		} else {
			check();
			flag(5);
		}
		return;
	}
	check();
	over = jump(2, any ? 0x0F85 : 0x0F84, 0);
	binary(rank + 1);
	check();
	land(over, codes);
	flag(5);
}

static int operator(int rank)
{
	const int count = sizeof operators / sizeof *operators;

	for (int i = 0; i < count; i++)
		if (operators[i].rank >= rank && is(operators[i].text))
			return i;
	return -1;
}

static void binary(int rank)
{
	struct item left;
	long held;
	int i;

	unary();
	while ((i = operator(rank)) >= 0) {
		next();
		if (operators[i].rank < 3) {
			logic(operators[i].rank);
			continue;
		}
		held = hold();
		left = it;
		binary(operators[i].rank + 1);
		combine(&left, operators[i].code, held);
	}
}

static int shared_type(struct item *a, struct item *b)
{
	int to = target(a->type), from = target(b->type);

	if (a->type == b->type || is_record(a->type) || is_record(b->type))
		return a->type;
	if (a->type == NONE || b->type == NONE)
		return NONE;
	if (to < 0 && from < 0)
		return common(a->type, b->type);
	if (to < 0 || (is_nothing(a) && from >= 0))
		return b->type;
	if (from < 0 || is_nothing(b))
		return a->type;
	return to == NONE ? a->type : from == NONE ? b->type : a->type;
}

static void settle_branch(int type)
{
	if (is_record(type)) {
		if (it.type != type)
			stop(before, "types do not match", "");
		load_address(&it, 0);
		set_item(MEMORY, type, 0);
		return;
	}
	convert(type);
	if (type != NONE)
		load(&it, 0);
}

static void conditional(void)
{
	struct item first;
	struct mark start;
	long over, end;
	int type;

	binary(1);
	if (!is("?"))
		return;
	decay(&it);
	next();
	if (it.kind == CONSTANT) {
		int yes = cast_constant(it.at, it.type, BOOL);

		start = mark();
		expression();
		decay(&it);
		first = it;
		if (!yes)
			rewind(start);
		start = mark();
		want(":");
		conditional();
		decay(&it);
		type = shared_type(&first, &it);
		if (yes) {
			rewind(start);
			it = first;
		}
		if (!is_record(type))
			convert(type);
		return;
	}
	check();
	over = jump(2, 0x0F84, 0);
	expression();
	decay(&it);
	first = it;
	want(":");
	end = jump(1, 0xE9, 0);
	land(over, codes);
	conditional();
	decay(&it);
	type = shared_type(&first, &it);
	settle_branch(type);
	over = jump(1, 0xE9, 0);
	land(end, codes);
	it = first;
	settle_branch(type);
	land(over, codes);
}

static char assigns(void)
{
	int n = strlen(word);

	if (token != SIGN || word[n - 1] != '=' || (n == 2 && member(*word, "=!<>")))
		return 0;
	return n == 3 ? *word == '<' ? 'L' : 'R' : *word;
}

static void assignment(void)
{
	struct item to;
	char op;
	int held;

	conditional();
	op = assigns();
	if (!op)
		return;
	next();
	held = aim(&to);
	assignment();
	if (op == '=')
		put_into(&to, held);
	else
		change(&to, op, held);
}

static long constant(void)
{
	conditional();
	if (it.kind != CONSTANT || is_real(it.type))
		stop(before, "not constant", "");
	return it.at;
}

static int is_idle(void)
{
	if (is("_Alignas") || is("__attribute__"))
		return 1;
	for (u64 i = 0; i < sizeof idle_words / sizeof *idle_words; i++)
		if (is(idle_words[i]))
			return 1;
	return 0;
}

static int is_type(void)
{
	int symbol;

	if (token != NAMED)
		return 0;
	symbol = find(word, 0);
	if (symbol >= 0)
		return symbols[symbol].kind == ALIAS;
	for (u64 i = 0; i < sizeof type_words / sizeof *type_words; i++)
		if (is_word(type_words[i]))
			return 1;
	return is_idle();
}

static void skip_word(void)
{
	int aligns = is("_Alignas"), level = 0;

	if (!aligns && !is("__attribute__")) {
		next();
		return;
	}
	next();
	if (aligns) {
		want("(");
		aligned = is_type() ? types[read_type()].align : constant();
		want(")");
		return;
	}
	do {
		level += is("(") - is(")");
		if (is("packed") || is("__packed__"))
			stop(here, "no packed structs", "");
		next();
	} while (level > 0 && token != END);
}

static void skip_idle(void)
{
	while (is_idle())
		skip_word();
}

static int read_declarator(int type, char *name);
static int read_base(void);

static int read_parameters(int gives)
{
	struct parameter found[MOST_VALUES];
	int count = 0, spreads = 0, known = 1, type;

	if (eat(")")) {
		type = new_type(ROUTINE, gives, 0, 1, 1);
		return type;
	}
	if (token == NAMED && !is_type()) {
		known = 0;
		do {
			want_name(found[count].name);
			found[count++].type = INTEGER;
		} while (eat(",") && count < MOST_VALUES);
	} else {
		do {
			spreads = eat("...");
			if (spreads)
				break;
			type = read_declarator(read_base(), found[count].name);
			if (type == NONE && !count && is(")"))
				break;
			if (types[type].kind == ARRAY)
				type = pointer_to(types[type].to);
			if (types[type].kind == ROUTINE)
				type = pointer_to(type);
			if (type == NONE || (is_record(type) && !types[type].size))
				stop(before, "bad parameter ", found[count].name);
			found[count++].type = type;
		} while (eat(",") && count < MOST_VALUES);
	}
	want(")");
	if (parameter_count + count > PARAMETERS) {
		full();
		return INTEGER;
	}
	type = new_type(ROUTINE, gives, count, 1, 1);
	types[type].first = parameter_count;
	types[type].known = known;
	types[type].spreads = spreads;
	memcpy(parameters + parameter_count, found, count * sizeof *found);
	parameter_count += count;
	return type;
}

static int read_dimension(int type);

static int read_rest(int type)
{
	want("]");
	return eat("[") ? read_dimension(type) : type;
}

static int stretch(int type)
{
	struct item size = { .type = ULONG };

	if (!inside || fixed)
		stop(before, "not constant", "");
	convert(ULONG);
	load(&it, 0);
	reserve_local(&size, 8);
	emit_write(8);
	emit_place(0, &size);
	type = read_rest(type);
	if (types[type].kind == POINTER && types[type].count)
		stop(before, "not constant", "");
	emit_read(ULONG);
	emit_place(0, &size);
	scale(0, type);
	emit_write(8);
	emit_place(0, &size);
	return new_type(POINTER, type, size.at, 8, 8);
}

static int read_dimension(int type)
{
	long count = 0;

	while (eat("static") || is_idle())
		skip_idle();
	if (!is("]")) {
		conditional();
		if (it.kind != CONSTANT && !sized)
			return stretch(type);
		if (it.kind == CONSTANT)
			count = it.at;
	}
	return array_of(read_rest(type), count);
}

static int read_suffix(int type)
{
	int outer = sized;

	if (eat("["))
		return read_dimension(type);
	if (!eat("("))
		return type;
	sized = 1;
	type = read_parameters(type);
	sized = outer;
	return type;
}

static int filled(int type, int with)
{
	struct type *old = types + type;
	int to;

	if (type == HOLE)
		return with;
	if (old->kind != POINTER && old->kind != ARRAY && old->kind != ROUTINE)
		return type;
	to = filled(old->to, with);
	if (old->kind == POINTER)
		return pointer_to(to);
	if (old->kind == ARRAY)
		return array_of(to, old->count);
	type = new_type(ROUTINE, to, old->count, 1, 1);
	types[type].first = old->first;
	types[type].known = old->known;
	types[type].spreads = old->spreads;
	return type;
}

static int is_wrapped(void)
{
	const char *next = past_blanks(at);

	return is("(") && (*next == '*' || *next == '(' || *next == '[' || (is_letter(*next) && !sized));
}

static int read_declarator(int type, char *name)
{
	int inner;

	skip_idle();
	while (eat("*")) {
		type = pointer_to(type);
		skip_idle();
	}
	*name = 0;
	if (is_wrapped()) {
		next();
		inner = read_declarator(HOLE, name);
		want(")");
		return filled(inner, read_suffix(type));
	}
	if (token == NAMED)
		want_name(name);
	return read_suffix(type);
}

static long add_part(int owner, const char *name, int type, int bits, long used)
{
	struct part *part = parts + part_count;
	long size = types[type].size * 8, align = (aligned > types[type].align ? aligned : types[type].align) * 8;

	if (!size && types[type].kind != ARRAY)
		stop(before, "no size for ", name);
	if (part_count == MEMBERS || stopped) {
		full();
		return used;
	}
	if (bits > size || (bits >= 0 && (is_real(type) || type >= HOLE)))
		stop(before, "bad size", "");
	if (types[owner].kind == UNION)
		used = 0;
	if (!bits)
		return rounded(used, align);
	if (bits < 0 || used % size + bits > size)
		used = rounded(used, align);
	memcpy(part->name, name, WORD);
	part->owner = owner;
	part->type = type;
	part->bits = bits > 0 ? bits : 0;
	part->at = bits < 0 ? used / 8 : used / size * types[type].size;
	part->shift = bits < 0 ? 0 : used % size;
	if (*name || bits < 0) {
		part_count++;
		types[owner].count++;
	}
	if (align / 8 > types[owner].align)
		types[owner].align = align / 8;
	return used + (bits < 0 ? size : bits);
}

static void read_parts(int type)
{
	char name[WORD];
	long used = 0, most = 0;

	while (!ends("}")) {
		int from = read_base();

		do {
			int part = from, bits = -1;

			*name = 0;
			if (!is(":"))
				part = read_declarator(from, name);
			if (eat(":"))
				bits = constant();
			if (*name && bits < 0) {
				long place = 0;

				if (find_part(type, name, &place) >= 0)
					stop(before, "already have ", name);
			}
			used = add_part(type, name, part, bits, used);
			most = used > most ? used : most;
		} while (eat(","));
		want(";");
	}
	types[type].size = rounded(rounded(most, 8) / 8, types[type].align);
}

static int read_record(int kind)
{
	char name[WORD] = "";
	int symbol = -1, type;

	if (token == NAMED) {
		want_name(name);
		symbol = find(name, 1);
	}
	if (symbol < scope && symbol >= 0 && (is("{") || is(";")))
		symbol = -1;
	if (symbol < 0) {
		type = new_type(kind, 0, 0, 0, 1);
		if (*name)
			add_symbol(name, TAG, type, 0);
	} else {
		type = symbols[symbol].type;
	}
	if (eat("{")) {
		if (types[type].known)
			stop(before, "already have ", name);
		types[type].known = 1;
		read_parts(type);
	}
	return type;
}

static int read_enum(void)
{
	char name[WORD];
	long n = 0;

	if (token == NAMED)
		next();
	if (!eat("{"))
		return INTEGER;
	while (!ends("}")) {
		want_name(name);
		if (eat("="))
			n = constant();
		add_symbol(name, CONSTANT, n == (int)n ? INTEGER : LONG, n);
		n++;
		if (!is("}"))
			want(",");
	}
	return INTEGER;
}

static int read_plain(void)
{
	int type = INTEGER, positive = 0;

	while (is_type()) {
		if (is_idle()) {
			fixed |= is("static");
			external |= is("extern");
			alias |= is("typedef");
			skip_word();
			continue;
		}
		if (is("unsigned"))
			positive = 1;
		else if (is("void"))
			type = NONE;
		else if (is("char"))
			type = CHAR;
		else if (is("short"))
			type = SHORT;
		else if (is("long"))
			type = type == DOUBLE ? DOUBLE : LONG;
		else if (is("float"))
			type = FLOAT;
		else if (is("double"))
			type = DOUBLE;
		else if (is("_Bool"))
			type = BOOL;
		else if (!is("int") && !is("signed"))
			break;
		next();
	}
	return type + (positive && type < FLOAT);
}

static int read_base(void)
{
	int type, symbol;

	aligned = 0;
	while (is_idle()) {
		fixed |= is("static");
		alias |= is("typedef");
		external |= is("extern");
		skip_word();
	}
	if (!is_type()) {
		stop(here, "expected a type", "");
		return INTEGER;
	}
	symbol = find(word, 0);
	if (symbol >= 0) {
		type = symbols[symbol].type;
		next();
	} else if (eat("struct")) {
		type = read_record(RECORD);
	} else if (eat("union")) {
		type = read_record(UNION);
	} else if (eat("enum")) {
		type = read_enum();
	} else {
		type = read_plain();
	}
	while (is_idle()) {
		fixed |= is("static");
		alias |= is("typedef");
		skip_word();
	}
	return type;
}

static int read_type(void)
{
	char name[WORD];
	int outer_fixed = fixed, outer_alias = alias, outer_external = external, outer = sized, type;

	sized = 1;
	type = read_declarator(read_base(), name);
	sized = outer;
	fixed = outer_fixed;
	alias = outer_alias;
	external = outer_external;
	return type;
}

struct aim {
	int kind, pending, bits, shift;
	long longest;
};

static void initialise(struct aim *aim, int type, long place);

static void initialise_letters(struct aim *aim, int type, long place)
{
	struct item to = { .kind = aim->kind };
	long count = types[type].count ? types[type].count : length + 1;

	if (length > count)
		stop(here, "string too long", "");
	aim->longest = types[type].count ? aim->longest : length + 1;
	for (long i = 0; i < length * types[letters].size && !stopped; i++) {
		to.at = place + i;
		if (aim->kind == DATA) {
			data[to.at] = string[i];
			continue;
		}
		emit(1, 0xC6);
		emit_place(0, &to);
		emit(1, (u8)string[i]);
	}
	next();
}

static int follows_value(int braced)
{
	if (!is(","))
		return 0;
	skip();
	if (*at == '}' || (!braced && (*at == '.' || *at == '[')))
		return braced && *at == '}' ? (next(), 0) : 0;
	next();
	return 1;
}

static int next_part(int type, int i)
{
	while (i < part_count && parts[i].owner != type)
		i++;
	return i;
}

static void initialise_parts(struct aim *aim, int type, long place, int braced)
{
	int i = next_part(type, 0);

	do {
		long inner = place;

		if (braced && is("}"))
			return;
		if (eat(".")) {
			i = read_member(type, &inner);
			if (!is(".") && !is("["))
				want("=");
		} else if (i < part_count) {
			inner += parts[i].at;
		}
		if (i == part_count) {
			stop(here, "too many values", "");
			return;
		}
		aim->bits = parts[i].bits;
		aim->shift = parts[i].shift;
		initialise(aim, parts[i].type, inner);
		i = next_part(type, i + 1);
		while (i < part_count && !*parts[i].name && !is_record(parts[i].type))
			i = next_part(type, i + 1);
		if (!braced && (i == part_count || types[type].kind == UNION))
			return;
	} while (follows_value(braced));
}

static void initialise_elements(struct aim *aim, int type, long place, int braced)
{
	int element = types[type].to;
	long count = types[type].count, i = 0, last;

	do {
		if (braced && is("}"))
			return;
		last = i;
		if (eat("[")) {
			i = last = constant();
			want("]");
			if (!is(".") && !is("["))
				want("=");
		}
		if (i < 0 || (count && last >= count)) {
			stop(here, "too many values", "");
			return;
		}
		initialise(aim, element, place + i * types[element].size);
		i++;
		if (!count && i > aim->longest)
			aim->longest = i;
		if (!braced && i == count)
			return;
	} while (follows_value(braced));
}

static void initialise_data(struct aim *aim, int type, long place)
{
	decay(&it);
	if (it.kind == CONSTANT) {
		accept(type);
		if (type == FLOAT) {
			float small = real_of(it.at);

			memcpy(data + place, &small, sizeof small);
		} else if (aim->bits) {
			u64 mask = aim->bits == 64 ? ~0ul : (1ul << aim->bits) - 1, all = 0;

			memcpy(&all, data + place, types[type].size);
			all = (all & ~(mask << aim->shift)) | ((u64)it.at & mask) << aim->shift;
			memcpy(data + place, &all, types[type].size);
		} else {
			memcpy(data + place, &it.at, types[type].size);
		}
	} else if (types[type].size == 8 && it.addressed && it.kind != LOCAL) {
		accept(type);
		add_patch(it.kind, 1, place, it.at);
	} else {
		stop(before, "not constant", "");
	}
}

static int takes_letters(int type)
{
	int to = types[type].to;

	return token == STRING && types[type].kind == ARRAY && to < SIMPLE && types[to].size == types[letters].size;
}

static void initialise(struct aim *aim, int type, long place)
{
	int bits = aim->bits, shifted = aim->shift;
	struct type *is_a = types + type;
	int groups = is_a->kind == ARRAY || is_record(type);

	aim->bits = aim->shift = 0;
	if (!aim->pending && groups && is("{")) {
		next();
		if (takes_letters(type)) {
			initialise_letters(aim, type, place);
			eat(",");
		} else if (is_a->kind == ARRAY) {
			initialise_elements(aim, type, place, 1);
		} else {
			initialise_parts(aim, type, place, 1);
		}
		want("}");
		return;
	}
	if (!aim->pending && takes_letters(type)) {
		initialise_letters(aim, type, place);
		return;
	}
	if (!aim->pending && !groups && eat("{")) {
		aim->bits = bits;
		aim->shift = shifted;
		if (is("}"))
			set_item(CONSTANT, INTEGER, 0);
		else
			assignment();
		aim->pending = 1;
		initialise(aim, type, place);
		eat(",");
		want("}");
		return;
	}
	if (is_a->kind == ARRAY) {
		initialise_elements(aim, type, place, 0);
		return;
	}
	if (groups && is(".")) {
		initialise_parts(aim, type, place, 0);
		return;
	}
	if (!aim->pending) {
		assignment();
		aim->pending = 1;
	}
	if (groups && it.type != type) {
		initialise_parts(aim, type, place, 0);
		return;
	}
	aim->pending = 0;
	if (aim->kind == LOCAL) {
		struct item to = { .kind = LOCAL, .type = type, .at = place, .bits = bits, .shift = shifted };

		put_into(&to, 0);
	} else {
		aim->bits = bits;
		aim->shift = shifted;
		initialise_data(aim, type, place);
		aim->bits = aim->shift = 0;
	}
}

static long count_values(int type)
{
	struct level kept[NESTED];
	const char *start = at, *kept_file = file;
	int from = line, outer = nested, kept_here = here, kept_before = before, kept_groups = groups;
	long guard = protected, high = expanded;
	struct mark begin = mark();
	struct aim aim = { .kind = LOCAL };
	struct item it_was = it;

	if (token == STRING)
		return length + 1;
	if (!is("{")) {
		stop(here, "expected ", "{");
		return 0;
	}
	memcpy(kept, levels, nested * sizeof *kept);
	protected = expanded;
	initialise(&aim, type, 0);
	if (stopped)
		return 0;
	while (nested > outer)
		leave_level();
	rewind(begin);
	for (int i = 0; i < macro_count; i++)
		macros[i].busy = 0;
	memcpy(levels, kept, outer * sizeof *kept);
	nested = outer;
	for (int i = 0; i < nested; i++)
		if (levels[i].macro)
			levels[i].macro->busy = 1;
	protected = guard;
	expanded = high;
	groups = kept_groups;
	at = start;
	file = kept_file;
	line = from;
	here = kept_here;
	before = kept_before;
	it = it_was;
	token = SIGN;
	memcpy(word, "{", 2);
	return aim.longest;
}

static void clear(struct item *place, long size)
{
	emit(2, 0x488D);
	emit_place(7, place);
	emit(1, 0xB9);
	emit32(size);
	emit(4, 0x31C0F3AA);
}

static void reserve(struct item *place, int valued)
{
	struct type *type = types + place->type;
	long align = aligned > type->align ? aligned : type->align;

	if (inside && !fixed) {
		reserve_local(place, type->size);
	} else if (valued) {
		place->kind = DATA;
		place->at = rounded(datas, align);
		datas = place->at + type->size;
	} else {
		place->kind = BLANK;
		place->at = rounded(blanks, align);
		blanks = place->at + type->size;
	}
	if (datas > LONGEST || blanks > MOST)
		full();
}

static void fill(struct item *place)
{
	struct aim aim = { .kind = place->kind };

	if (place->kind == LOCAL && types[place->type].kind != SCALAR && types[place->type].kind != POINTER)
		clear(place, types[place->type].size);
	initialise(&aim, place->type, place->at);
}

static void literal(int type)
{
	struct item place = { 0 };

	if (types[type].kind == ARRAY && !types[type].count)
		type = array_of(types[type].to, count_values(type));
	place.type = type;
	reserve(&place, 1);
	if (!stopped)
		fill(&place);
	it = place;
}

static void stretch_variable(const char *name, int type)
{
	struct item pointer = { .type = type }, size = { .kind = LOCAL, .type = ULONG, .at = types[type].count };

	reserve_local(&pointer, 8);
	add_symbol(name, LOCAL, type, pointer.at);
	if (stretched) {
		struct item outer = { .kind = LOCAL, .type = ULONG, .at = stretched };

		emit(2, 0x488B);
		emit_place(0, &outer);
	} else {
		emit(3, 0x488D85);
		emit32(whole);
		whole = codes - 4;
	}
	emit(2, 0x482B);
	emit_place(0, &size);
	emit(4, 0x4883E0F0);
	emit(3, 0x4889C4);
	emit_write(8);
	emit_place(0, &pointer);
	stretched = pointer.at;
}

static void add_move(struct symbol *symbol, struct item *place)
{
	if (move_count == MOVES) {
		full();
		return;
	}
	moves[move_count++] = (struct move){ symbol->at, types[symbol->type].size, place->at };
}

static void declare_later(const char *name, int type)
{
	int found = find_global(name);
	struct symbol *known = symbols + found;

	if (found >= 0 && (known->kind == FUNCTION || !same(known->type, type)))
		stop(before, "already have ", name);
	else if (inside && found >= 0)
		add_symbol(name, known->kind, known->type, known->at);
	else if (found < 0)
		add_symbol(name, BLANK, type, MOST + add_later(name) * (long)SPAN);
	else if (types[type].size)
		known->type = type;
}

static void variable(const char *name, int type)
{
	int valued = eat("="), found = inside ? -1 : find_global(name);
	struct symbol *known = symbols + found;
	struct item place = { 0 };

	if (types[type].kind == POINTER && types[type].count) {
		stretch_variable(name, type);
		return;
	}
	if (external && !valued) {
		declare_later(name, type);
		return;
	}
	if (valued && types[type].kind == ARRAY && !types[type].count)
		type = array_of(types[type].to, count_values(type));
	if (type == NONE || !types[type].size)
		stop(before, "no size for ", name);
	if (found >= 0 && ((known->kind != DATA && known->kind != BLANK) || !same(known->type, type) || (valued && known->kind == DATA)))
		stop(before, "already have ", name);
	if (stopped || (found >= 0 && !valued && known->at < MOST))
		return;
	place.type = type;
	reserve(&place, valued);
	if (found < 0) {
		add_symbol(name, place.kind, type, place.at);
	} else {
		if (known->at < MOST)
			add_move(known, &place);
		known->kind = place.kind;
		known->type = type;
		known->at = place.at;
	}
	if (valued && !stopped)
		fill(&place);
}

static void statement(void);
static void declaration(void);

static long read_condition(long chain)
{
	want("(");
	expression();
	want(")");
	check();
	return jump(2, 0x0F84, chain);
}

static void branch(void)
{
	long over = read_condition(0), end;

	statement();
	if (!eat("else")) {
		land(over, codes);
		return;
	}
	end = jump(1, 0xE9, 0);
	land(over, codes);
	statement();
	land(end, codes);
}

static void repeat_while(void)
{
	long top = codes;

	breaks = read_condition(0);
	statement();
	land(continues, top);
	go(top);
}

static void repeat_do(void)
{
	long top = codes;

	statement();
	land(continues, codes);
	want("while");
	breaks = read_condition(breaks);
	want(";");
	go(top);
}

static void repeat_for(void)
{
	long top, again, start;

	want("(");
	if (is_type()) {
		declaration();
	} else {
		if (!is(";"))
			expression();
		want(";");
	}
	top = codes;
	if (!is(";")) {
		expression();
		check();
		breaks = jump(2, 0x0F84, 0);
	}
	want(";");
	start = jump(1, 0xE9, 0);
	again = codes;
	if (!is(")"))
		expression();
	want(")");
	go(top);
	land(start, codes);
	statement();
	land(continues, again);
	go(again);
}

static void loop(void)
{
	long outer_breaks = breaks, outer_continues = continues;

	breaks = continues = 0;
	looping++;
	if (eat("while"))
		repeat_while();
	else if (eat("do"))
		repeat_do();
	else if (eat("for"))
		repeat_for();
	looping--;
	land(breaks, codes);
	breaks = outer_breaks;
	continues = outer_continues;
}

static void choose(void)
{
	long outer_breaks = breaks, outer_other = other, start;
	int outer = switching, first = label_count;

	breaks = other = 0;
	want("(");
	expression();
	want(")");
	switching = promote();
	load(&it, 0);
	start = jump(1, 0xE9, 0);
	statement();
	breaks = jump(1, 0xE9, breaks);
	land(start, codes);
	for (int i = first; i < label_count; i++) {
		load_number(labels[i].value, 1);
		emit(3, 0x4839C8);
		land(jump(2, 0x0F84, 0), labels[i].at);
	}
	if (other)
		go(other);
	land(breaks, codes);
	label_count = first;
	switching = outer;
	breaks = outer_breaks;
	other = outer_other;
}

static void add_label(long value)
{
	if (label_count == CASES) {
		full();
		return;
	}
	labels[label_count].value = fit(value, switching);
	labels[label_count++].at = codes;
}

static struct spot *read_spot(void)
{
	struct spot *spot = spots;

	while (spot < spots + spot_count && strcmp(spot->name, word))
		spot++;
	if (spot == spots + CASES) {
		full();
		return spots;
	}
	if (spot == spots + spot_count) {
		spot_count++;
		spot->line = here;
		spot->at = spot->jumps = 0;
	}
	want_name(spot->name);
	return spot;
}

static int read_label(void)
{
	if (token == NAMED && !is("default") && !is("case")) {
		skip_blanks();
		if (*at != ':')
			return 0;
		struct spot *spot = read_spot();

		if (spot->at)
			stop(before, "already have ", spot->name);
		spot->at = codes;
		next();
		return 1;
	}
	if (!is("case") && !is("default"))
		return 0;
	if (!switching)
		stop(here, "not in a switch", "");
	if (eat("case")) {
		add_label(constant());
	} else {
		next();
		other = codes;
	}
	want(":");
	return 1;
}

static long leave_loop(long chain, int allowed)
{
	if (!allowed)
		stop(before, "not in a loop", "");
	want(";");
	return jump(1, 0xE9, chain);
}

static void jump_to_spot(void)
{
	struct spot *spot = read_spot();

	spot->jumps = jump(1, 0xE9, spot->jumps);
	want(";");
}

static void give_record(void)
{
	if (it.type != returns) {
		stop(before, "types do not match", "");
		return;
	}
	load_address(&it, 6);
	emit(4, 0x488B7DF8);
	copy_bytes(types[returns].size);
	emit(4, 0x488B45F8);
}

static void give_back(void)
{
	if (!is(";")) {
		expression();
		if (is_record(returns)) {
			give_record();
		} else if (returns != NONE) {
			accept(returns);
			load(&it, 0);
		} else if (it.type != NONE) {
			stop(before, "returns nothing", "");
		}
	}
	want(";");
	emit(2, 0xC9C3);
}

static void insist(void)
{
	long n;

	want("(");
	n = constant();
	if (eat(",")) {
		if (!n)
			stop(before, "assert: ", string);
		next();
	}
	if (!n)
		stop(before, "assert", "");
	want(")");
	want(";");
}

static void statement(void)
{
	int outer = scope, first = symbol_count;
	long kept = frame, outer_stretched = stretched;

	scope = symbol_count;
	while (read_label())
		;
	if (eat("{")) {
		while (!ends("}"))
			if (token == NAMED && (skip_blanks(), *at != ':') && is_type())
				declaration();
			else
				statement();
	} else if (eat("if")) {
		branch();
	} else if (is("while") || is("do") || is("for")) {
		loop();
	} else if (eat("switch")) {
		choose();
	} else if (eat("goto")) {
		jump_to_spot();
	} else if (eat("return")) {
		give_back();
	} else if (eat("break")) {
		breaks = leave_loop(breaks, looping || switching);
	} else if (eat("continue")) {
		continues = leave_loop(continues, looping);
	} else if (is("_Static_assert") || is("static_assert")) {
		next();
		insist();
	} else if (!is("}")) {
		if (!is(";"))
			expression();
		want(";");
	}
	symbol_count = first;
	scope = outer;
	frame = kept;
	stretched = outer_stretched;
}

static void take_parameter(const char *name, int type, long place)
{
	struct item from = { .kind = LOCAL, .type = pointer_to(type), .at = place }, to = { .type = type };

	if (is_record(type)) {
		reserve_local(&to, types[type].size);
		load(&from, 0);
		emit(3, 0x4889C6);
		load_address(&to, 7);
		copy_bytes(types[type].size);
		place = to.at;
	} else if (type == FLOAT) {
		from.type = DOUBLE;
		it = from;
		load(&it, 0);
		it.type = FLOAT;
		from.type = FLOAT;
		store(&from, 0);
	}
	if (*name)
		add_symbol(name, LOCAL, type, place);
}

static void define(int symbol)
{
	struct symbol *function = symbols + symbol;
	struct type *type = types + function->type;
	int hidden = is_record(type->to), slots = hidden + type->count + (type->spreads != 0);
	long room;

	if (function->ready)
		stop(before, "already have ", function->name);
	function->ready = 1;
	function->at = codes;
	memcpy(running, function->name, WORD);
	returns = type->to;
	frame = deepest = (slots < REGISTERS ? slots : REGISTERS) * 8;
	whole = stretched = 0;
	emit(4, 0x554889E5);
	for (int i = 0; i < slots && i < REGISTERS; i++)
		emit(pops[i] > 255 ? 2 : 1, pops[i] - 8);
	emit(3, 0x4881EC);
	emit32(0);
	room = codes - 4;
	inside = 1;
	spot_count = 0;
	scope = globals = symbol_count;
	for (int i = 0; i < slots - hidden; i++) {
		int at = i + hidden, last = i == type->count;
		long place = at < REGISTERS ? -8 * (at + 1) : 16 + (slots - 1 - at) * 8;

		take_parameter(last ? "__values" : parameters[type->first + i].name,
			last ? pointer_to(LONG) : parameters[type->first + i].type, place);
	}
	statement();
	inside = 0;
	for (int i = 0; i < spot_count; i++) {
		if (!spots[i].at)
			stop(spots[i].line, "no label ", spots[i].name);
		land(spots[i].jumps, spots[i].at);
	}
	emit(4, 0x31C0C9C3);
	deepest = rounded(deepest, 16);
	set32(room, deepest - (slots < REGISTERS ? slots : REGISTERS) * 8);
	while (whole && !stopped) {
		u32 link;

		memcpy(&link, code + whole, sizeof link);
		set32(whole, -deepest);
		whole = link;
	}
	symbol_count = scope;
	scope = outmost;
	*running = 0;
}

static void read_old_parameters(int type)
{
	struct type *function = types + type;
	char name[WORD];

	while (is_type() && !stopped) {
		int from = read_base();

		do {
			int part = read_declarator(from, name), i = 0;

			if (types[part].kind == ARRAY)
				part = pointer_to(types[part].to);
			while (i < function->count && strcmp(parameters[function->first + i].name, name))
				i++;
			if (i == function->count)
				stop(before, "unknown name ", name);
			else
				parameters[function->first + i].type = part;
		} while (eat(","));
		want(";");
	}
}

static int function(const char *name, int type)
{
	int found = find_global(name), known = found >= 0;

	if (!inside && !types[type].known && types[type].count)
		read_old_parameters(type);
	if (known && (symbols[found].kind != FUNCTION || !same(symbols[found].type, type)))
		stop(before, "types do not match for ", name);
	if (inside) {
		int own = add_symbol(name, FUNCTION, type, 0);

		symbols[own].link = known ? found : SYMBOLS + add_later(name);
		return 0;
	}
	if (!known)
		found = add_symbol(name, FUNCTION, type, 0);
	else if (!symbols[found].ready && (types[type].known || is("{")))
		symbols[found].type = type;
	if (!is("{"))
		return 0;
	define(found);
	return 1;
}

static void declaration(void)
{
	char name[WORD];
	int from, type, is_alias;

	if (is("_Static_assert") || is("static_assert")) {
		next();
		insist();
		return;
	}
	if (eat(";"))
		return;
	fixed = alias = external = 0;
	from = read_base();
	if (eat(";"))
		return;
	is_alias = alias;
	do {
		int kept = fixed, kept_external = external;

		type = read_declarator(from, name);
		alias = 0;
		fixed = kept;
		external = kept_external;
		if (!*name) {
			stop(before, "expected a name", "");
		} else if (is_alias) {
			int found = find(name, 0);

			if (found < scope || symbols[found].kind != ALIAS || !same(symbols[found].type, type))
				add_symbol(name, ALIAS, type, 0);
		} else if (types[type].kind == ROUTINE) {
			if (function(name, type))
				return;
		} else {
			variable(name, type);
		}
		fixed = kept;
		external = kept_external;
	} while (eat(","));
	want(";");
}

static void read_text(const char *text)
{
	at = text;
	file = 0;
	line = here = 1;
	next();
	while (token != END)
		declaration();
	if (groups)
		stop(line, "no #endif", "");
}

static long offset_of(const char *name)
{
	for (u64 i = 0; i < sizeof library / sizeof *library; i++)
		if (!strcmp(library[i].name, name) && (const char *)library[i].at - image < given)
			return (const char *)library[i].at - image;
	return 0;
}

static long locate(int kind, long to, int from, long data_at, long blank_at)
{
	const char *name;
	int found;

	if (kind == BLANK && to >= MOST) {
		name = later[(to - MOST) / SPAN];
		found = find_global(name);
		if (found >= 0 && symbols[found].kind != FUNCTION && symbols[found].at < MOST)
			return locate(symbols[found].kind, symbols[found].at + (to - MOST) % SPAN, from, data_at, blank_at);
		stop(from, "no variable ", name);
		return 0;
	}
	if (kind == BLANK) {
		for (int i = 0; i < move_count; i++)
			if (to >= moves[i].from && to < moves[i].from + moves[i].size)
				return data_at + moves[i].to + to - moves[i].from;
		return blank_at + to;
	}
	if (kind == DATA)
		return data_at + to;
	name = to < SYMBOLS ? symbols[to].name : later[to - SYMBOLS];
	found = to < SYMBOLS ? to : find_global(name);
	if (found >= 0 && symbols[found].ready)
		return symbols[found].at;
	to = offset_of(name);
	if (!to)
		stop(from, "no function ", name);
	return to;
}

static void call_to(long to)
{
	emit(1, 0xE8);
	emit32(to - codes - 4);
}

static long begin(struct symbol *main)
{
	struct type *type = types + main->type;
	int counts = type->count && parameters[type->first].type == INTEGER;
	long start = codes;

	if (!code[PLAIN] && !counts)
		return main->at;
	if (code[PLAIN]) {
		emit(1, 0xBF);
		emit32(STACK);
		call_to(offset_of("grow"));
		emit(5, 0x4885C07407);
		emit(3, 0x488DA0);
		emit32(STACK);
		emit(3, 0x4889DF);
	}
	emit(8, 0x6A00574889E6BF01);
	emit(3, 0);
	call_to(main->at);
	if (code[PLAIN]) {
		emit(2, 0x89C7);
		call_to(offset_of("exit"));
	}
	emit(5, 0x4883C410C3);
	return start;
}

static long join(void)
{
	int main = find("main", 0);
	long data_at, blank_at, to, start = 0;

	if (main < 0 || !symbols[main].ready)
		stop(line, "no function main", "");
	else
		start = begin(symbols + main);
	while (codes % 16)
		emit(1, 0);
	data_at = codes;
	blank_at = rounded(data_at + datas, PAGE);
	if (data_at + datas > LONGEST)
		full();
	for (int i = 0; i < patch_count && !stopped; i++) {
		to = locate(patches[i].kind, patches[i].to, patches[i].line, data_at, blank_at);
		if (patches[i].wide) {
			to += (long)image;
			memcpy(data + patches[i].at, &to, sizeof to);
		} else {
			set32(patches[i].at, to - patches[i].at - 4);
		}
	}
	if (stopped)
		return 0;
	memcpy(code + data_at, data, datas);
	set32(BLANK_SIZE, blanks);
	set32(MAIN_CALL, start - MAIN_CALL - 4);
	return data_at + datas;
}

static int is_plain(const char *s)
{
	for (; *s; s += *s == '\n') {
		s = past_blanks(s);
		if (*s == '#' && !memcmp(past_blanks(s + 1), "include", 7) && *past_blanks(past_blanks(s + 1) + 7) == '<')
			return 1;
		while (*s && *s != '\n')
			s++;
	}
	return 0;
}

static long compile(void)
{
	int plain = is_plain(source);

	codes = given = (plain ? standard_end : library_end) - image;
	memcpy(code, image, codes);
	code[PLAIN] = plain;
	memset(data, 0, sizeof data);
	datas = blanks = expanded = protected = spelled = copied = 0;
	type_count = part_count = symbol_count = patch_count = move_count = label_count = later_count = parameter_count = 0;
	macro_count = nested = bottom = groups = testing = sized = 0;
	scope = outmost = inside = looping = switching = stopped = 0;
	*message = *running = 0;
	for (int i = 0; i < SIMPLE; i++) {
		long size = i == FLOAT ? 4 : i == DOUBLE ? 8 : i && i < FLOAT ? 1 << (i - 1) / 2 : 1;

		new_type(SCALAR, 0, 0, size, size);
	}
	read_text(header);
	scope = outmost = symbol_count;
	if (plain)
		read_text(standard);
	scope = outmost = symbol_count;
	read_text(source);
	return join();
}

static void press(int go, char *clicked)
{
	char *at = message;
	long number;

	if (!clicked || !parse(&clicked) || !*message)
		return;
	number = parse(&at);
	put(go, &number, sizeof number);
}

int main(char *me)
{
	static char view[sizeof message + 2 * NAME], input[PAGE];
	char mark;
	int in = wire("text", IN | TEXT | LEVEL);
	int click = wire("click", IN | TEXT | EVENT);
	int out = wire("program", OUT | TEXT | LEVEL);
	int errors = wire("errors", OUT | TEXT | LEVEL);
	int go = wire("go", OUT | INT | EVENT);
	int window = wire("view", OUT | TEXT | EVENT);

	lowest = (u64)&mark - ROOM;
	for (int ticked = in;; ticked = wait()) {
		char size[NAME], *s = message;
		long n, shown = title(view, me);

		if (ticked == click) {
			input[read(click, input, sizeof input - 1)] = 0;
			press(go, mine(input, me));
			continue;
		}
		n = read(in, source, LONGEST);
		source[n] = 0;
		*message = 0;
		if ((u8)*source == PROGRAM)
			memcpy(code, source, n);
		else
			n = !*me || is_code(source, n) ? compile() : 0;
		put(errors, message, strlen(message));
		if (!*me && *message)
			put(wire("trouble", OUT | TEXT | EVENT), message, strlen(message) - 1);
		if (n)
			put(out, code, n);
		if (n) {
			s = decimal(size + sizeof size, n);
		} else if (!*message) {
			view[shown++] = DIM;
			s = me;
		}
		memcpy(view + shown, s, strlen(s));
		shown += strlen(s);
		if (n)
			memcpy(view + shown, " bytes", 6);
		put(window, view, shown + (n ? 6 : 0));
		if (!*me)
			return 0;
	}
}

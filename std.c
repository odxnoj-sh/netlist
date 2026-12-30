#include "net.h"

enum { ROOM = 512, NONE = -2, EOF = -1, FINISH = 4, HUGE = 1 << 30, CHUNK = 16 * PAGE, FILES = 16, DIGITS = 1100, BILLION = 1000000000 };

struct file {
	char name[NAME], *text;
	int writes, changed, ended, pushed;
	long at, length, room;
};

struct sink {
	char text[ROOM], *to;
	struct file *file;
	u64 room, length;
};

struct source {
	const char *text;
	struct file *file;
};

struct block {
	u64 size;
	struct block *next;
};

struct tm {
	int second, minute, hour, day, month, year, weekday, yearday, summer;
};

static struct block *blocks;
static struct file files[FILES] = { { .pushed = NONE } };
static void (*endings[32])(void);
static int ending_count, error;
static u64 seed = 1;
static char *rest;
static const char week[] = "SundayMondayTuesdayWednesdayThursdayFridaySaturday";
static const char year[] = "JanuaryFebruaryMarchAprilMayJuneJulyAugustSeptemberOctoberNovemberDecember";

void *realloc(void *old, u64 n);
void free(void *old);
int isdigit(int c);
char *strchr(char *s, int c);

static double real_of(u64 bits)
{
	double x;

	memcpy(&x, &bits, sizeof x);
	return x;
}

static u64 bits_of(double x)
{
	u64 bits;

	memcpy(&bits, &x, sizeof bits);
	return bits;
}

struct file *standard_file(int which)
{
	return files + which;
}

int *standard_error(void)
{
	return &error;
}

static void send(struct file *file, const char *text, u64 n)
{
	if (!n)
		return;
	if (file < files + 3) {
		put(wire("print", OUT | TEXT | EVENT), (char *)text, n);
		return;
	}
	if (!file->writes)
		return;
	if (file->at + (long)n > file->room) {
		file->room = (file->at + n) * 2;
		file->text = realloc(file->text, file->room);
	}
	memcpy(file->text + file->at, text, n);
	file->at += n;
	file->length = file->at > file->length ? file->at : file->length;
	file->changed = 1;
}

static void add(struct sink *sink, char c)
{
	u64 at = sink->length++;

	if (!sink->to) {
		sink->text[at % ROOM] = c;
		if (sink->length % ROOM == 0)
			send(sink->file, sink->text, ROOM);
	} else if (at + 1 < sink->room) {
		sink->to[at] = c;
	}
}

static void fill(struct sink *sink, char c, long n)
{
	while (n-- > 0)
		add(sink, c);
}

static long count(const char **at, long **values)
{
	long n = 0;

	if (**at == '*') {
		(*at)++;
		return (int)*(*values)--;
	}
	while (**at >= '0' && **at <= '9')
		n = n * 10 + *(*at)++ - '0';
	return n;
}

static int real_digits(double x, char *to, int *point)
{
	static u32 words[128];
	u64 bits = bits_of(x), carry;
	int power = (bits >> 52 & 2047) - 1075, count = 2, n = 0;
	char number[NAME], *s;

	bits &= (1ul << 52) - 1;
	if (power == -1075)
		power++;
	else
		bits |= 1ul << 52;
	while (bits && !(bits & 1)) {
		bits >>= 1;
		power++;
	}
	*point = 1;
	if (!bits)
		return 0;
	words[0] = bits % BILLION;
	words[1] = bits / BILLION;
	for (int left = power < 0 ? -power : power; left > 0;) {
		int most = power < 0 ? 13 : 29, turn = left < most ? left : most;
		u64 by = 1;

		for (int i = 0; i < turn; i++)
			by *= power < 0 ? 5 : 2;
		carry = 0;
		for (int i = 0; i < count; i++) {
			carry += words[i] * by;
			words[i] = carry % BILLION;
			carry /= BILLION;
		}
		for (; carry; carry /= BILLION)
			words[count++] = carry % BILLION;
		left -= turn;
	}
	while (count > 1 && !words[count - 1])
		count--;
	for (int i = count; i-- > 0;) {
		s = digits(number + sizeof number, words[i], 10);
		for (int left = 9 - strlen(s); left > 0 && i < count - 1; left--)
			to[n++] = '0';
		while (*s)
			to[n++] = *s++;
	}
	*point = power < 0 ? n + power : n;
	while (n && to[n - 1] == '0')
		n--;
	return n;
}

static int round_digits(char *digits, int n, int *point, long keep)
{
	int up;

	if (keep >= n)
		return n;
	if (keep < 0)
		return 0;
	up = digits[keep] > '5' || (digits[keep] == '5' && (n > keep + 1 || (keep && (digits[keep - 1] - '0') % 2)));
	n = keep;
	if (up) {
		while (n && digits[n - 1] == '9')
			n--;
		if (n) {
			digits[n - 1]++;
		} else {
			digits[n++] = '1';
			++*point;
		}
	}
	while (n && digits[n - 1] == '0')
		n--;
	return n;
}

static char *write_real(char *to, double x, char how, long most, int marked)
{
	static char digits[DIGITS];
	char capital = how < 'a' ? 'a' - 'A' : 0;
	int point, n, power;

	how += capital;
	if (x != x || x > 1.7976931348623157e308) {
		memcpy(to, x != x ? "nan" : "inf", 4);
		for (int i = 0; i < 3; i++)
			to[i] -= capital;
		return to + 3;
	}
	most = most < 0 ? 6 : most;
	n = real_digits(x, digits, &point);
	if (how == 'g')
		most += !most;
	n = round_digits(digits, n, &point, how == 'f' ? point + most : how == 'e' ? most + 1 : most);
	power = n ? point - 1 : 0;
	if (how == 'g') {
		how = power < -4 || power >= most ? 'e' : 'f';
		most = how == 'e' ? most - 1 : most - 1 - power;
		if (!marked && most > (how == 'e' ? n - 1 : n - point))
			most = how == 'e' ? n - 1 : n - point;
		most = most < 0 ? 0 : most;
	}
	if (how == 'e')
		point = 1;
	for (int i = point > 0 ? 0 : -1; i < (point > 0 ? point : 0); i++)
		*to++ = i >= 0 && i < n ? digits[i] : '0';
	if (most || marked)
		*to++ = '.';
	for (long i = point; i < point + most; i++)
		*to++ = i >= 0 && i < n ? digits[i] : '0';
	if (how == 'e') {
		*to++ = 'e' - capital;
		*to++ = power < 0 ? '-' : '+';
		power = power < 0 ? -power : power;
		if (power > 99)
			*to++ = '0' + power / 100;
		*to++ = '0' + power / 10 % 10;
		*to++ = '0' + power % 10;
	}
	return to;
}

static int format(struct sink *sink, const char *at, long *values)
{
	static char reals[ROOM + 400];

	for (; *at; at++) {
		char number[NAME], *s = number + sizeof number, before[3] = "";
		int left = 0, zero = 0, plus = 0, wide = 0, is_number = 1, marked = 0, small = 0;
		long width, most = -1, value, n;

		if (*at != '%') {
			add(sink, *at);
			continue;
		}
		for (at++; *at && member(*at, "-0+ #"); at++) {
			left |= *at == '-';
			zero |= *at == '0';
			marked |= *at == '#';
			plus = *at == '+' || *at == ' ' ? *at : plus;
		}
		width = count(&at, &values);
		if (*at == '.') {
			at++;
			most = count(&at, &values);
		}
		for (; *at && member(*at, "hlzjtL"); at++)
			if (*at == 'h')
				small++;
			else
				wide = 1;
		if (!*at)
			break;
		if (*at == 'n') {
			*(int *)*values-- = sink->length;
			continue;
		}
		if (!member(*at, "diuxXopcsfFeEgG")) {
			if (*at != '%')
				add(sink, '%');
			add(sink, *at);
			continue;
		}
		value = *values--;
		if (*at == 'd' || *at == 'i') {
			value = wide ? value : small > 1 ? (char)value : small ? (short)value : (int)value;
			before[0] = value < 0 ? '-' : plus;
			s = digits(s, value < 0 ? -(u64)value : (u64)value, 10);
		} else if (member(*at, "fFeEgG")) {
			before[0] = value < 0 ? '-' : plus;
			value &= ~(1ul << 63);
			s = reals;
			*write_real(s, real_of(value), *at, most < ROOM ? most : ROOM, marked) = 0;
			zero &= isdigit(*s);
			most = -1;
		} else if (*at == 's') {
			s = value ? (char *)value : "(null)";
			is_number = 0;
		} else if (*at == 'c') {
			*--s = 0;
			*--s = value;
			is_number = 0;
		} else {
			value = wide || *at == 'p' ? value : small > 1 ? (u8)value : small ? (u16)value : (u32)value;
			s = digits(s, value, *at == 'u' ? 10 : *at == 'o' ? 8 : 16);
			for (char *c = s; *at == 'X' && *c; c++)
				*c -= *c >= 'a' ? 'a' - 'A' : 0;
			if (*at == 'p' || (marked && value && member(*at, "xXo")))
				memcpy(before, *at == 'X' ? "0X" : "0x", *at == 'o' ? 1 : 3);
		}
		for (n = *at == 'c'; *at != 'c' && (is_number || most < 0 || n < most) && s[n]; n++)
			;
		if (is_number && !most && !value && *at != 'p')
			n = 0;
		if (*at == 's' || *at == 'c')
			before[0] = 0;
		if (width < 0) {
			left = 1;
			width = -width;
		}
		width -= n + strlen(before);
		if (is_number && most > n)
			width -= most - n;
		zero &= is_number && most < 0;
		if (!left && !zero)
			fill(sink, ' ', width);
		for (char *c = before; *c; c++)
			add(sink, *c);
		if (!left && zero)
			fill(sink, '0', width);
		if (is_number)
			fill(sink, '0', most - n);
		for (long i = 0; i < n; i++)
			add(sink, s[i]);
		if (left)
			fill(sink, ' ', width);
	}
	if (!sink->to)
		send(sink->file, sink->text, sink->length % ROOM);
	else if (sink->room)
		sink->to[sink->length < sink->room ? sink->length : sink->room - 1] = 0;
	return sink->length;
}

int vfprintf(struct file *file, const char *from, long *values)
{
	struct sink sink;

	sink.to = 0;
	sink.file = file;
	sink.length = 0;
	return format(&sink, from, values);
}

int fprintf(struct file *file, const char *from, long *values)
{
	return vfprintf(file, from, values);
}

int printf(const char *from, long *values)
{
	return vfprintf(files + 1, from, values);
}

int snprintf_at(char *to, u64 room, const char *from, long *values)
{
	struct sink sink;
	char none;

	sink.to = to ? to : &none;
	sink.room = to ? room : 0;
	sink.length = 0;
	return format(&sink, from, values);
}

int snprintf(char *to, u64 room, const char *from, long *values)
{
	return snprintf_at(to, room, from, values);
}

int sprintf(char *to, const char *from, long *values)
{
	return snprintf_at(to, HUGE, from, values);
}

int fputs(const char *s, struct file *file)
{
	send(file, s, strlen(s));
	return 0;
}

int fputc(int c, struct file *file)
{
	char byte = c;

	send(file, &byte, 1);
	return (u8)c;
}

int putchar(int c)
{
	return fputc(c, files + 1);
}

int puts(const char *s)
{
	fputs(s, files + 1);
	return putchar('\n');
}

int fflush(struct file *file)
{
	if (file && file->changed)
		put(wire(file->name, OUT | TEXT | LEVEL | KEPT | GLOBAL), file->text, file->length);
	if (file)
		file->changed = 0;
	return 0;
}

struct file *fopen(const char *name, const char *how)
{
	struct file *file = files + 3;
	int writes = *how != 'r' || strchr((char *)how, '+'), from;
	long n;

	while (file < files + FILES && *file->name)
		file++;
	error = 2;
	if (file == files + FILES || strlen(name) >= NAME || !*name)
		return 0;
	from = *how == 'w' ? -1 : wire((char *)name, IN | TEXT | LEVEL | GLOBAL);
	if (from < 0 && *how == 'r')
		return 0;
	memset(file, 0, sizeof *file);
	file->pushed = NONE;
	file->writes = writes;
	if (from >= 0) {
		file->text = realloc(0, LONGEST);
		file->room = LONGEST;
		if (!file->text)
			return 0;
		while ((n = get(from, file->text + file->length, LONGEST - file->length)) > 0)
			file->length += n;
	}
	if (writes && wire((char *)name, OUT | TEXT | LEVEL | KEPT | GLOBAL) < 0)
		return 0;
	file->changed = *how == 'w';
	file->at = *how == 'a' ? file->length : 0;
	memcpy(file->name, name, strlen(name) + 1);
	error = 0;
	return file;
}

int fclose(struct file *file)
{
	if (!file || file < files + 3)
		return 0;
	fflush(file);
	free(file->text);
	memset(file, 0, sizeof *file);
	return 0;
}

void leave(int code)
{
	(void)code;
	while (ending_count)
		endings[--ending_count]();
	for (int i = 3; i < FILES; i++)
		fflush(files + i);
	exit();
}

void abort(void)
{
	send(files, "aborted\n", 8);
	exit();
}

int atexit(void (*f)(void))
{
	if (ending_count == sizeof endings / sizeof *endings)
		return 1;
	endings[ending_count++] = f;
	return 0;
}

char *getenv(const char *name)
{
	(void)name;
	return 0;
}

int fgetc(struct file *file)
{
	int in, c = file->pushed;
	u8 byte = FINISH;

	file->pushed = NONE;
	if (c != NONE)
		return c;
	if (file != files) {
		file->ended |= file->at >= file->length;
		return file->ended ? EOF : (u8)file->text[file->at++];
	}
	in = wire("input", IN | TEXT | EVENT);
	while (!file->ended && get(in, &byte, 1) < 1)
		wait();
	file->ended |= byte == FINISH;
	return file->ended ? EOF : byte;
}

int getchar(void)
{
	return fgetc(files);
}

int ungetc(int c, struct file *file)
{
	if (c != EOF) {
		file->pushed = c;
		file->ended = 0;
	}
	return c;
}

int feof(struct file *file)
{
	return file->ended && file->pushed == NONE;
}

char *fgets(char *to, int room, struct file *file)
{
	int n = 0, c = 0;

	while (n < room - 1 && c != '\n' && (c = fgetc(file)) != EOF)
		to[n++] = c;
	to[n] = 0;
	return n ? to : 0;
}

char *gets(char *to)
{
	int n = 0, c;

	while ((c = getchar()) != '\n' && c != EOF)
		to[n++] = c;
	to[n] = 0;
	return n || c != EOF ? to : 0;
}

u64 fread(void *to, u64 size, u64 count, struct file *file)
{
	u64 n = 0;
	int c;

	while (n < size * count && (c = fgetc(file)) != EOF)
		((char *)to)[n++] = c;
	return size ? n / size : 0;
}

u64 fwrite(const void *from, u64 size, u64 count, struct file *file)
{
	send(file, from, size * count);
	return count;
}

int fseek(struct file *file, long to, int from)
{
	to += from == 1 ? file->at - (file->pushed != NONE) : from == 2 ? file->length : 0;
	if (file < files + 3 || to < 0 || to > file->length)
		return -1;
	file->at = to;
	file->ended = 0;
	file->pushed = NONE;
	return 0;
}

long ftell(struct file *file)
{
	return file < files + 3 ? -1 : file->at - (file->pushed != NONE);
}

char *strerror(int code)
{
	return code == 0 ? "no error" : code == 2 ? "no such name" : code == 33 ? "out of domain" : code == 34 ? "out of range" : "error";
}

void perror(const char *s)
{
	if (s && *s) {
		fputs(s, files);
		fputs(": ", files);
	}
	puts(strerror(error));
}

void failed(const char *what, int line)
{
	char number[NAME];

	fputs(decimal(number + sizeof number, line), files);
	fputs(": assert ", files);
	puts(what);
	exit();
}

int isdigit(int c)
{
	return c >= '0' && c <= '9';
}

int isxdigit(int c)
{
	return isdigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

int isupper(int c)
{
	return c >= 'A' && c <= 'Z';
}

int islower(int c)
{
	return c >= 'a' && c <= 'z';
}

int isalpha(int c)
{
	return isupper(c) || islower(c);
}

int isalnum(int c)
{
	return isalpha(c) || isdigit(c);
}

int isspace(int c)
{
	return c == ' ' || (c >= '\t' && c <= '\r');
}

int ispunct(int c)
{
	return c > ' ' && c <= '~' && !isalnum(c);
}

int isblank(int c)
{
	return c == ' ' || c == '\t';
}

int isprint(int c)
{
	return c >= ' ' && c <= '~';
}

int isgraph(int c)
{
	return c > ' ' && c <= '~';
}

int iscntrl(int c)
{
	return (c >= 0 && c < ' ') || c == 127;
}

int toupper(int c)
{
	return islower(c) ? c - 'a' + 'A' : c;
}

int tolower(int c)
{
	return isupper(c) ? c - 'A' + 'a' : c;
}

static int next(struct source *from)
{
	if (from->file)
		return fgetc(from->file);
	return *from->text ? (u8)*from->text++ : EOF;
}

static void put_back(struct source *from, int c)
{
	if (from->file)
		ungetc(c, from->file);
	else if (c != EOF)
		--from->text;
}

static int next_past(struct source *from)
{
	int c;

	do
		c = next(from);
	while (isspace(c));
	return c;
}

static void store(long to, long n, int size)
{
	if (size == 1)
		*(char *)to = n;
	else if (size == 2)
		*(short *)to = n;
	else if (size == 4)
		*(int *)to = n;
	else if (size == 8)
		*(long *)to = n;
}

static int value_of(int c)
{
	return isdigit(c) ? c - '0' : isalpha(c) ? tolower(c) - 'a' + 10 : 99;
}

static int scan_number(struct source *from, long to, long width, int size, int radix)
{
	int c = next_past(from), minus = c == '-', any = 0;
	long n = 0;

	if (c == '-' || c == '+') {
		c = next(from);
		width--;
	}
	if (c == '0' && radix != 10 && width-- > 0) {
		c = next(from);
		any = 1;
		if ((c == 'x' || c == 'X') && radix != 8) {
			c = next(from);
			width--;
			radix = 16;
		} else if (!radix) {
			radix = 8;
		}
	}
	radix = radix ? radix : 10;
	for (; value_of(c) < radix && width-- > 0; c = next(from), any = 1)
		n = n * radix + value_of(c);
	put_back(from, c);
	if (any)
		store(to, minus ? -n : n, size);
	return any;
}

static long double power_of_ten(int n)
{
	long double x = 1, by = 10;

	for (; n; n >>= 1, by *= by)
		if (n & 1)
			x *= by;
	return x;
}

double read_real(const char **from)
{
	const char *at = *from;
	int power = 0, any = 0, past = 0;
	long double x;
	u64 n = 0;

	for (; isdigit(*at) || (*at == '.' && !past); at++) {
		if (*at == '.') {
			past = 1;
			continue;
		}
		any = 1;
		if (n < 1000000000000000000) {
			n = n * 10 + *at - '0';
			power -= past;
		} else {
			power += !past;
		}
	}
	if (!any)
		return 0;
	if ((*at == 'e' || *at == 'E') && isdigit(at[1 + (at[1] == '-' || at[1] == '+')])) {
		int minus = at[1] == '-', more = 0;

		for (at += 1 + (at[1] == '-' || at[1] == '+'); isdigit(*at); at++)
			more = more < 10000 ? more * 10 + *at - '0' : more;
		power += minus ? -more : more;
	}
	*from = at;
	x = n;
	if (!n)
		return 0;
	if (power < -4900) {
		x /= power_of_ten(4900);
		power += 4900;
	}
	return power < 0 ? x / power_of_ten(-power) : x * power_of_ten(power);
}

u64 strtod(const char *s, char **end)
{
	const char *at = s, *from;
	int minus;
	double x;

	while (isspace(*at))
		at++;
	minus = *at == '-';
	at += *at == '-' || *at == '+';
	from = at;
	if (!memcmp(from, "inf", 3) || !memcmp(from, "nan", 3)) {
		x = *from == 'i' ? __builtin_inf() : __builtin_nan("");
		at += 3;
	} else {
		x = read_real(&at);
	}
	if (end)
		*end = (char *)(at == from ? s : at);
	return bits_of(minus ? -x : x);
}

u64 atof(const char *s)
{
	return strtod(s, 0);
}

static int scan_real(struct source *from, long to, long width, int size)
{
	char text[64], *end;
	int n = 0, c = next_past(from);
	double x;
	float small;

	for (; n < 63 && width-- > 0 && (isdigit(c) || member(c == EOF ? 0 : c, ".eE") ||
		((c == '-' || c == '+') && (!n || tolower(text[n - 1]) == 'e'))); c = next(from))
		text[n++] = c;
	put_back(from, c);
	text[n] = 0;
	x = real_of(strtod(text, &end));
	small = x;
	if (end == text)
		return 0;
	if (size == 8)
		memcpy((void *)to, &x, sizeof x);
	else if (size)
		memcpy((void *)to, &small, sizeof small);
	return 1;
}

static int is_in(int c, const char *set, long length)
{
	for (long i = 0; i < length; i++)
		if (set[i] == c || (i + 2 < length && set[i + 1] == '-' && c >= (u8)set[i] && c <= (u8)set[i + 2]))
			return 1;
	return 0;
}

static int scan_text(struct source *from, char *to, long width, const char *set, long length)
{
	int c = set ? next(from) : next_past(from), n = 0, other = set && *set == '^';

	for (; c != EOF && width-- > 0; c = next(from)) {
		if (set ? is_in(c, set + other, length - other) == other : isspace(c))
			break;
		if (to)
			to[n] = c;
		n++;
	}
	put_back(from, c);
	if (to && n)
		to[n] = 0;
	return n;
}

static int scan(struct source *from, const char *at, long *values)
{
	int found = 0, done = 0, all = 1;

	for (; *at && !done; at++) {
		int size = 4, skipped, c;
		const char *set = 0;
		long width, to;

		if (isspace(*at) || *at != '%') {
			c = isspace(*at) ? next_past(from) : next(from);
			if (isspace(*at) || c != *at)
				put_back(from, c);
			done = !isspace(*at) && c != *at;
			continue;
		}
		at++;
		skipped = *at == '*';
		at += skipped;
		width = count(&at, &values);
		width = width ? width : *at == 'c' ? 1 : HUGE;
		for (; *at && member(*at, "hlzjtL"); at++)
			size = *at == 'h' ? size / 2 : 8;
		to = skipped || *at == '%' ? 0 : *values--;
		if (*at && member(*at, "diuxXop")) {
			size = *at == 'p' ? 8 : size;
			done = !scan_number(from, to, width, skipped ? 0 : size,
				*at == 'i' ? 0 : *at == 'o' ? 8 : *at == 'd' || *at == 'u' ? 10 : 16);
		} else if (*at && member(*at, "fFeEgG")) {
			done = !scan_real(from, to, width, skipped ? 0 : size);
		} else if (*at == 's') {
			done = !scan_text(from, (char *)to, width, 0, 0);
		} else if (*at == '[') {
			set = ++at;
			at += *at == '^';
			at += *at == ']';
			while (*at && *at != ']')
				at++;
			done = !scan_text(from, (char *)to, width, set, at - set);
		} else if (*at == 'c') {
			for (long i = 0; i < width && !done; i++) {
				c = next(from);
				done = c == EOF;
				if (!done && to)
					((char *)to)[i] = c;
			}
		} else {
			done = next_past(from) != *at;
			skipped = 1;
		}
		all &= done;
		found += !done && !skipped;
		if (!*at)
			break;
	}
	if (found || !all)
		return found;
	done = next(from);
	put_back(from, done);
	return done == EOF ? EOF : 0;
}

int fscanf(struct file *file, const char *at, long *values)
{
	struct source from = { 0, file };

	return scan(&from, at, values);
}

int scanf(const char *at, long *values)
{
	return fscanf(files, at, values);
}

int sscanf(const char *text, const char *at, long *values)
{
	struct source from = { text, 0 };

	return scan(&from, at, values);
}

void free(void *old)
{
	struct block *block = (struct block *)old - 1, *before = 0, *after = blocks;

	if (!old)
		return;
	for (; after && after < block; after = after->next)
		before = after;
	block->next = after;
	if (after && (u8 *)block + block->size == (u8 *)after) {
		block->size += after->size;
		block->next = after->next;
	}
	if (!before) {
		blocks = block;
	} else if ((u8 *)before + before->size == (u8 *)block) {
		before->size += block->size;
		before->next = block->next;
	} else {
		before->next = block;
	}
}

void *malloc(u64 n)
{
	struct block **at = &blocks, *block;
	u64 size = (n + 2 * sizeof *block - 1) / sizeof *block * sizeof *block;

	if (n > HUGE)
		return 0;
	while (*at && (*at)->size < size)
		at = &(*at)->next;
	if (!*at) {
		u64 more = size < CHUNK ? CHUNK : (size + PAGE - 1) / PAGE * PAGE;

		block = grow(more);
		if (!block)
			return 0;
		block->size = more;
		free(block + 1);
		return malloc(n);
	}
	block = *at;
	*at = block->next;
	if (block->size > size) {
		struct block *left = (struct block *)((u8 *)block + size);

		left->size = block->size - size;
		left->next = block->next;
		*at = left;
		block->size = size;
	}
	return block + 1;
}

void *calloc(u64 many, u64 n)
{
	void *new = n && many > HUGE / n ? 0 : malloc(many * n);

	return new ? memset(new, 0, many * n) : 0;
}

void *realloc(void *old, u64 n)
{
	void *new = malloc(n);
	u64 size = old ? ((struct block *)old - 1)->size - sizeof(struct block) : 0;

	if (!new || !old)
		return new;
	memcpy(new, old, size < n ? size : n);
	free(old);
	return new;
}

int rand(void)
{
	seed = seed * 6364136223846793005 + 1;
	return seed >> 33;
}

void srand(unsigned from)
{
	seed = from;
}

int abs(int n)
{
	return n < 0 ? -n : n;
}

long labs(long n)
{
	return n < 0 ? -n : n;
}

u64 strtoul(const char *s, char **end, int radix)
{
	const char *at = s;
	int minus, any = 0;
	u64 n = 0;

	while (isspace(*at))
		at++;
	minus = *at == '-';
	at += *at == '-' || *at == '+';
	if ((!radix || radix == 16) && *at == '0' && (at[1] == 'x' || at[1] == 'X') && isxdigit(at[2])) {
		at += 2;
		radix = 16;
	}
	radix = radix ? radix : *at == '0' ? 8 : 10;
	for (; value_of(*at) < radix; at++, any = 1) {
		if (n > (~0ul - value_of(*at)) / radix)
			error = 34;
		n = n * radix + value_of(*at);
	}
	if (end)
		*end = (char *)(any ? at : s);
	return minus ? -n : n;
}

long strtol(const char *s, char **end, int radix)
{
	int before = error;
	u64 n, most = 1ul << 63;
	char *stop;

	error = 0;
	n = strtoul(s, &stop, radix);
	if (end)
		*end = stop;
	while (isspace(*s))
		s++;
	if (error || (*s == '-' ? -n > most : n >= most)) {
		error = 34;
		return *s == '-' ? (long)most : (long)(most - 1);
	}
	error = before;
	return n;
}

long atol(const char *s)
{
	return strtol(s, 0, 10);
}

int atoi(const char *s)
{
	return atol(s);
}

long time(long *to)
{
	char date[NAME] = "", now[NAME] = "", *at = date;
	long year, month, seconds = 0;

	read(wire("date", IN | TEXT | LEVEL | GLOBAL), date, NAME - 1);
	read(wire("time", IN | TEXT | LEVEL | GLOBAL), now, NAME - 1);
	year = parse(&at);
	month = -parse(&at);
	seconds = days(year, month, -parse(&at));
	at = now;
	for (int i = 0; i < 3; i++, at++)
		seconds = seconds * (i ? 60 : 24) + parse(&at);
	if (to)
		*to = seconds;
	return seconds;
}

long clock(void)
{
	long seconds = 0;

	get(wire("seconds", IN | LEVEL | GLOBAL), &seconds, sizeof seconds);
	return seconds * 100;
}

unsigned sleep(unsigned seconds)
{
	long now = 0, until;
	int end = wire("seconds", IN | LEVEL | GLOBAL);

	get(end, &now, sizeof now);
	for (until = now + seconds; now < until; get(end, &now, sizeof now))
		wait();
	return 0;
}

struct tm *localtime(const long *from)
{
	static struct tm tm;
	long day = *from / 86400, left = *from % 86400;

	if (left < 0) {
		left += 86400;
		day--;
	}
	tm.second = left % 60;
	tm.minute = left / 60 % 60;
	tm.hour = left / 3600;
	tm.weekday = ((day + 4) % 7 + 7) % 7;
	tm.year = 1970 + day / 366 - (day < 0);
	while (days(tm.year + 1, 1, 1) <= day)
		tm.year++;
	tm.month = 0;
	while (tm.month < 11 && days(tm.year, tm.month + 2, 1) <= day)
		tm.month++;
	tm.day = day - days(tm.year, tm.month + 1, 1) + 1;
	tm.yearday = day - days(tm.year, 1, 1);
	tm.year -= 1900;
	return &tm;
}

long mktime(struct tm *from)
{
	long month = from->month, years = 1900 + from->year + month / 12 - (month % 12 < 0), seconds;

	month = (month % 12 + 12) % 12;
	seconds = (((days(years, month + 1, 1) + from->day - 1) * 24 + from->hour) * 60 + from->minute) * 60 + from->second;
	*from = *localtime(&seconds);
	return seconds;
}

static void add_name(struct sink *sink, const char *names, int which, int most)
{
	for (; which; which--)
		do
			names++;
		while (!isupper(*names));
	do
		add(sink, *names++);
	while (--most && islower(*names));
}

static void add_number(struct sink *sink, long n, int width)
{
	char number[NAME], *s = digits(number + sizeof number, n, 10);

	fill(sink, '0', width - strlen(s));
	while (*s)
		add(sink, *s++);
}

static void add_time(struct sink *sink, const char *at, const struct tm *tm)
{
	for (; *at; at++) {
		if (*at != '%') {
			add(sink, *at);
			continue;
		}
		switch (*++at) {
		case 'Y': add_number(sink, tm->year + 1900, 0); break;
		case 'y': add_number(sink, tm->year % 100, 2); break;
		case 'm': add_number(sink, tm->month + 1, 2); break;
		case 'd': add_number(sink, tm->day, 2); break;
		case 'H': add_number(sink, tm->hour, 2); break;
		case 'I': add_number(sink, (tm->hour + 11) % 12 + 1, 2); break;
		case 'M': add_number(sink, tm->minute, 2); break;
		case 'S': add_number(sink, tm->second, 2); break;
		case 'j': add_number(sink, tm->yearday + 1, 3); break;
		case 'w': add_number(sink, tm->weekday, 0); break;
		case 'a': add_name(sink, week, tm->weekday, 3); break;
		case 'A': add_name(sink, week, tm->weekday, 0); break;
		case 'b': add_name(sink, year, tm->month, 3); break;
		case 'B': add_name(sink, year, tm->month, 0); break;
		case 'p': add_time(sink, tm->hour < 12 ? "AM" : "PM", tm); break;
		case 'F': add_time(sink, "%Y-%m-%d", tm); break;
		case 'T': case 'X': add_time(sink, "%H:%M:%S", tm); break;
		case 'R': add_time(sink, "%H:%M", tm); break;
		case 'D': case 'x': add_time(sink, "%m/%d/%y", tm); break;
		case 'e':
			fill(sink, ' ', tm->day < 10);
			add_number(sink, tm->day, 0);
			break;
		case 'c': add_time(sink, "%a %b %e %H:%M:%S %Y", tm); break;
		case 'n': add(sink, '\n'); break;
		case 't': add(sink, '\t'); break;
		case 0: return;
		default: add(sink, *at);
		}
	}
}

u64 strftime(char *to, u64 room, const char *at, const struct tm *tm)
{
	struct sink sink = { .to = to, .room = room };

	add_time(&sink, at, tm);
	if (sink.length >= room)
		return 0;
	to[sink.length] = 0;
	return sink.length;
}

char *asctime(const struct tm *tm)
{
	static char text[40];

	strftime(text, sizeof text, "%c\n", tm);
	return text;
}

char *ctime(const long *from)
{
	return asctime(localtime(from));
}

char *strncpy(char *to, const char *from, u64 n)
{
	u64 i = 0;

	for (; i < n && from[i]; i++)
		to[i] = from[i];
	for (; i < n; i++)
		to[i] = 0;
	return to;
}

char *strcpy(char *to, const char *from)
{
	return memcpy(to, from, strlen(from) + 1);
}

char *strncat(char *to, const char *from, u64 n)
{
	char *end = to + strlen(to);

	for (; n && *from; n--)
		*end++ = *from++;
	*end = 0;
	return to;
}

char *strcat(char *to, const char *from)
{
	strcpy(to + strlen(to), from);
	return to;
}

int strncmp(const char *a, const char *b, u64 n)
{
	for (; n && *a && *a == *b; n--)
		a++, b++;
	return n ? (u8)*a - (u8)*b : 0;
}

int strncasecmp(const char *a, const char *b, u64 n)
{
	for (; n && *a && tolower(*a) == tolower(*b); n--)
		a++, b++;
	return n ? tolower(*a) - tolower(*b) : 0;
}

int strcasecmp(const char *a, const char *b)
{
	return strncasecmp(a, b, ~0ul);
}

void *memchr(const void *s, int c, u64 n)
{
	const u8 *at = s;

	while (n && *at != (u8)c)
		at++, n--;
	return n ? (void *)at : 0;
}

char *strchr(char *s, int c)
{
	while (*s && *s != (char)c)
		s++;
	return *s == (char)c ? s : 0;
}

char *strrchr(char *s, int c)
{
	char *found = 0;

	do
		found = *s == (char)c ? s : found;
	while (*s++);
	return found;
}

char *strstr(char *s, const char *what)
{
	u64 n = strlen(what);

	for (; strncmp(s, what, n); s++)
		if (!*s)
			return 0;
	return s;
}

char *strtok(char *s, const char *between)
{
	char *start;

	s = s ? s : rest;
	while (s && *s && member(*s, between))
		s++;
	rest = 0;
	if (!s || !*s)
		return 0;
	for (start = s; *s && !member(*s, between); s++)
		;
	if (*s) {
		rest = s + 1;
		*s = 0;
	}
	return start;
}

static u64 span(const char *s, const char *set, int inside)
{
	u64 n = 0;

	while (s[n] && (member(s[n], set) != 0) == inside)
		n++;
	return n;
}

u64 strspn(const char *s, const char *set)
{
	return span(s, set, 1);
}

u64 strcspn(const char *s, const char *set)
{
	return span(s, set, 0);
}

char *strpbrk(char *s, const char *set)
{
	s += strcspn(s, set);
	return *s ? s : 0;
}

static void exchange(u8 *a, u8 *b, u64 n)
{
	for (; n--; a++, b++) {
		u8 kept = *a;

		*a = *b;
		*b = kept;
	}
}

void qsort(void *base, u64 count, u64 size, int (*compare)(const void *, const void *))
{
	u8 *from = base;

	for (u64 gap = count / 2; gap; gap /= 2)
		for (u64 i = gap; i < count; i++)
			for (u64 at = i; at >= gap && compare(from + at * size, from + (at - gap) * size) < 0; at -= gap)
				exchange(from + at * size, from + (at - gap) * size, size);
}

void *bsearch(const void *key, const void *base, u64 count, u64 size, int (*compare)(const void *, const void *))
{
	const u8 *from = base;

	while (count) {
		const u8 *middle = from + count / 2 * size;
		int side = compare(key, middle);

		if (!side)
			return (void *)middle;
		if (side > 0)
			from = middle + size;
		count = side > 0 ? count - count / 2 - 1 : count / 2;
	}
	return 0;
}

char *strdup(const char *s)
{
	char *new = malloc(strlen(s) + 1);

	return new ? strcpy(new, s) : 0;
}

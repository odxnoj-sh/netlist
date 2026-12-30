#include "net.h"

void *memcpy(void *to, const void *from, u64 n)
{
	u8 *t = to;
	const u8 *f = from;

	while (n--)
		*t++ = *f++;
	return to;
}

void *memmove(void *to, const void *from, u64 n)
{
	u8 *t = to;
	const u8 *f = from;

	if (t < f)
		return memcpy(to, from, n);
	while (n--)
		t[n] = f[n];
	return to;
}

void *memset(void *to, int c, u64 n)
{
	u8 *t = to;

	while (n--)
		*t++ = c;
	return to;
}

int memcmp(const void *a, const void *b, u64 n)
{
	const u8 *x = a, *y = b;

	for (; n--; x++, y++)
		if (*x != *y)
			return *x - *y;
	return 0;
}

u64 strlen(const char *s)
{
	u64 n = 0;

	while (s[n])
		n++;
	return n;
}

int strcmp(const char *a, const char *b)
{
	while (*a && *a == *b)
		a++, b++;
	return (u8)*a - (u8)*b;
}

int member(char c, const char *set)
{
	while (*set && *set != c)
		set++;
	return *set;
}

long parse(char **at)
{
	char *s = *at;
	int minus;
	long n = 0;

	while (*s == ' ')
		s++;
	minus = *s == '-';
	for (s += minus; *s >= '0' && *s <= '9'; s++)
		n = n * 10 + *s - '0';
	*at = s;
	return minus ? -n : n;
}

char *digits(char *end, u64 n, u64 base)
{
	*--end = 0;
	do
		*--end = "0123456789abcdef"[n % base];
	while (n /= base);
	return end;
}

char *decimal(char *end, long n)
{
	end = digits(end, n < 0 ? -(u64)n : (u64)n, 10);
	if (n < 0)
		*--end = '-';
	return end;
}

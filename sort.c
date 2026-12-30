#include "net.h"

static char text[LONGEST + 1], out[LONGEST + 1], *lines[LONGEST];

static int is_digit(char c)
{
	return c >= '0' && c <= '9';
}

static int compare(char *a, char *b)
{
	while (*a && *a == *b && !is_digit(*a))
		a++, b++;
	if (is_digit(*a) && is_digit(*b)) {
		long x = parse(&a), y = parse(&b);

		return x == y ? compare(a, b) : x < y ? -1 : 1;
	}
	return (u8)*a - (u8)*b;
}

int main(void)
{
	int in = wire("text", IN | TEXT | LEVEL);
	int sorted = wire("sorted", OUT | TEXT | LEVEL);
	long n = read(in, text, LONGEST), count = 0, shown = 0;

	for (long i = 0; i < n; i++) {
		if (!i || !text[i - 1])
			lines[count++] = text + i;
		if (text[i] == '\n')
			text[i] = 0;
	}
	for (long gap = count / 2; gap; gap /= 2)
		for (long i = gap; i < count; i++) {
			char *line = lines[i];
			long at = i;

			for (; at >= gap && compare(line, lines[at - gap]) < 0; at -= gap)
				lines[at] = lines[at - gap];
			lines[at] = line;
		}
	for (long i = 0; i < count; i++) {
		long length = strlen(lines[i]);

		memcpy(out + shown, lines[i], length);
		shown += length;
		out[shown++] = '\n';
	}
	put(sorted, out, shown < LONGEST ? shown : LONGEST);
}

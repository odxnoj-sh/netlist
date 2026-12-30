#include "net.h"

static char text[LONGEST + 1], view[NAME + 24];

int main(char *me)
{
	int in = wire("text", IN | TEXT | LEVEL);
	int lines = wire("lines", OUT | INT | LEVEL);
	int window = wire("view", OUT | TEXT | EVENT);

	for (;; wait()) {
		long n = 0, length = read(in, text, LONGEST), shown = title(view, me);
		char number[24], *s;

		for (long i = 0; i < length; i++)
			n += text[i] == '\n';
		n += length && text[length - 1] != '\n';
		put(lines, &n, sizeof n);
		s = decimal(number + sizeof number, n);
		memcpy(view + shown, "lines ", 6);
		memcpy(view + shown + 6, s, strlen(s));
		put(window, view, shown + 6 + strlen(s));
	}
}

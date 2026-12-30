#include "net.h"

int main(void)
{
	static char text[PAGE];
	int number = wire("number", IN | INT | LEVEL), out = wire("print", OUT | TEXT | EVENT), trouble = wire("trouble", OUT | TEXT | EVENT);
	int ask = wire("disk.ask", OUT | INT | EVENT | GLOBAL), answer = wire("disk.answer", IN | TEXT | EVENT | GLOBAL);
	long n = 0;

	get(number, &n, sizeof n);
	put(ask, &n, sizeof n);
	while (wait() != answer)
		;
	n = read(answer, text, sizeof text);
	put(text[n - 1] == '\n' ? out : trouble, text, n);
	return 0;
}

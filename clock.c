#include "net.h"

int main(char *me)
{
	char view[2 * NAME];
	long n = title(view, me);
	int time = wire("time", IN | TEXT | LEVEL);
	int window = wire("view", OUT | TEXT | EVENT);

	for (;; wait())
		put(window, view, n + read(time, view + n, NAME));
}

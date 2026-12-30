#include "net.h"

static char old[LONGEST], new[LONGEST], text[LONGEST], out[LONGEST];

int main(void)
{
	long gone = read(wire("find", IN | TEXT | LEVEL), old, LONGEST);
	long come = read(wire("with", IN | TEXT | LEVEL), new, LONGEST);
	long n = read(wire("text", IN | TEXT | LEVEL), text, LONGEST), shown = 0;

	for (long i = 0; i < n && shown < LONGEST; ) {
		int found = gone && i + gone <= n && !memcmp(text + i, old, gone);
		long more = found ? come : 1;

		if (shown + more > LONGEST)
			break;
		memcpy(out + shown, found ? new : text + i, more);
		shown += more;
		i += found ? gone : 1;
	}
	put(wire("swapped", OUT | TEXT | LEVEL), out, shown);
}

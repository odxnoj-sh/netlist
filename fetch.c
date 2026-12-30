#include "talk.h"

enum { HOPS = 5 };

int main(void)
{
	static char address[LONGEST + 1], place[ADDRESS], length[24];
	static struct site site;
	char *why = 0, *body, *size = length;
	int state = HEARING, in = wire("address", IN | TEXT | LEVEL), out = wire("print", OUT | TEXT | EVENT);
	int trouble = wire("trouble", OUT | TEXT | EVENT);

	address[read(in, address, LONGEST)] = 0;
	for (int hop = 0; !why && hop < HOPS; hop++) {
		why = site_read(address, &site);
		if (!why && !talk_start(&site))
			why = "no network";
		while (!why && state == HEARING)
			state = talk_hear(wait(), &why);
		if (state == HEARD && !*why && !site.gopher && reply[9] == '3' && *talk_field("location", place, ADDRESS)) {
			site_join(&site, address, place);
			state = HEARING;
			why = 0;
		}
	}
	body = talk_body();
	talk_field("content-length", length, sizeof length);
	if (!why)
		why = "too many redirects";
	else if (!*why && !site.gopher && reply[9] != '2')
		why = "not found";
	else if (!*why && replied + reply - body > LONGEST)
		why = "too long";
	else if (!*why && !site.gopher && parse(&size) > replied + reply - body)
		why = "cut off";
	if (*why)
		put(trouble, why, strlen(why));
	else
		put(out, body, replied + reply - body);
	return 0;
}

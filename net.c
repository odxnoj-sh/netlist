#include "net.h"

enum { ARP = 0x0608, IP = 0x0008, ICMP = 1, TCP = 6, UDP = 17, ASK_ADDRESS = 68, GIVE_ADDRESS = 67, NAMES = 53 };
enum { FIN = 1, SYN = 2, RST = 4, PUSH = 8, ACK = 16 };
enum { FRAME = 1514, HEADS = 54, SEGMENT = 1400, LINKS = 12, KEYS = 24, ROOM = 32768, REQUEST = 4096, AHEAD = 8, PIECE = 8192 };
enum { IDLE, LOOKING, OPENING, OPEN };
enum { TRIES = 6, FORGET = 60, HOSTS = 16, COOKIE = 0x63538263, LEASE = 43200 };

struct packet {
	u8 to[6], from[6];
	u16 kind;
	u8 version, service;
	u16 length, id, part;
	u8 life, protocol;
	u16 sum;
	u32 source, target;
	u8 body[FRAME - 34];
} __attribute__((packed, aligned(4)));

struct segment {
	u16 source, target;
	u32 at, next;
	u8 size, flags;
	u16 window, sum, urgent;
} __attribute__((packed));

struct question {
	u8 to[6], from[6];
	u16 kind, hardware, protocol;
	u8 sizes[2];
	u16 what;
	u8 sender[6];
	u32 source;
	u8 target[6];
	u32 wanted;
} __attribute__((packed));

static struct link {
	char key[KEYS], host[128];
	int state, tries, credit, ended;
	u16 port, own, query;
	u32 address, sent, next;
	long length, quiet, waiting;
	char *request;
	u8 *room;
} links[LINKS];

static struct {
	u32 address;
	u8 is[6];
} hosts[HOSTS];

static struct packet out, held;
static char message[LONGEST + 1], answer[PIECE + KEYS + 16];
static u8 own[6];
static u32 address, mask, gateway, resolver, offered, server, ticket;
static int ether, asked, answers, shown, host_count, held_size, lease, wait_more;

static u16 swap(u16 n)
{
	return n >> 8 | n << 8;
}

static u32 swap32(u32 n)
{
	return __builtin_bswap32(n);
}

static u32 chance(void)
{
	static u32 seed;
	u32 low, high;

	__asm__ volatile("rdtsc" : "=a"(low), "=d"(high));
	seed = (seed ^ low) * 1664525 + 1013904223 + high;
	return seed ^ seed >> 15;
}

static u32 add_up(const void *from, long n, u32 sum)
{
	const u8 *at = from;

	for (long i = 0; i < n; i++)
		sum += i % 2 ? at[i] << 8 : at[i];
	return sum;
}

static u16 fold(u32 sum)
{
	while (sum >> 16)
		sum = (sum & 0xFFFF) + (sum >> 16);
	return ~sum;
}

static u16 sum_of(struct packet *packet, long n)
{
	return fold(add_up(packet->body, n, add_up(&packet->source, 8, swap(packet->protocol) + swap(n))));
}

static u8 *find_host(u32 wanted)
{
	for (int i = 0; i < host_count && i < HOSTS; i++)
		if (hosts[i].address == wanted)
			return hosts[i].is;
	return 0;
}

static void ask_host(int what, const u8 *to, u32 wanted)
{
	struct question question = { .kind = ARP, .hardware = 0x0100, .protocol = IP, .sizes = { 6, 4 }, .what = swap(what) };

	memset(question.to, 0xFF, 6);
	if (to) {
		memcpy(question.to, to, 6);
		memcpy(question.target, to, 6);
	}
	memcpy(question.from, own, 6);
	memcpy(question.sender, own, 6);
	question.source = address;
	question.wanted = wanted;
	put(ether, &question, sizeof question);
}

static void send(int protocol, u32 target, long n)
{
	u32 hop = target == ~0u || (target & mask) == (address & mask) ? target : gateway;
	u8 *to = target == ~0u ? (u8 *)"\xFF\xFF\xFF\xFF\xFF\xFF" : find_host(hop);
	static u16 id;

	memcpy(out.from, own, 6);
	out.kind = IP;
	out.version = 0x45;
	out.service = out.part = out.sum = 0;
	out.length = swap(20 + n);
	out.id = swap(++id);
	out.life = 64;
	out.protocol = protocol;
	out.source = address;
	out.target = target;
	out.sum = fold(add_up(&out.version, 20, 0));
	if (protocol == TCP)
		((struct segment *)out.body)->sum = sum_of(&out, n);
	if (to) {
		memcpy(out.to, to, 6);
		put(ether, &out, 34 + n);
		return;
	}
	memcpy(&held, &out, 34 + n);
	held_size = 34 + n;
	ask_host(1, 0, hop);
}

static void send_udp(u32 target, u16 from, u16 to, long n)
{
	u16 heads[4] = { swap(from), swap(to), swap(n + 8), 0 };

	memcpy(out.body, heads, sizeof heads);
	send(UDP, target, n + 8);
}

static void ask_address(int kind)
{
	u8 *body = out.body + 8, *option = body + 240;
	u32 cookie = COOKIE;

	memset(body, 0, 300);
	body[0] = body[1] = 1;
	body[2] = 6;
	memcpy(body + 4, &ticket, 4);
	body[10] = 0x80;
	memcpy(body + 28, own, 6);
	memcpy(body + 236, &cookie, 4);
	*option++ = 53;
	*option++ = 1;
	*option++ = kind;
	if (kind == 3) {
		*option++ = 50;
		*option++ = 4;
		memcpy(option, &offered, 4);
		option += 4;
		*option++ = 54;
		*option++ = 4;
		memcpy(option, &server, 4);
		option += 4;
	}
	memcpy(option, "\x37\x03\x01\x03\x06\xFF", 6);
	send_udp(~0u, ASK_ADDRESS, GIVE_ADDRESS, 300);
}

static void show_address(void)
{
	char text[20], *at = text, digits[24];

	for (int i = 0; i < 4; i++) {
		char *s = decimal(digits + sizeof digits, address >> i * 8 & 255);

		memcpy(at, s, strlen(s));
		at += strlen(s);
		*at++ = '.';
	}
	put(shown, text, at - text - 1);
}

static void take_address(const u8 *body, long n)
{
	int kind = 0;
	u32 found[3] = { 0 }, from = 0;

	if (n < 240 || memcmp(body + 4, &ticket, 4) || memcmp(body + 28, own, 6))
		return;
	for (long i = 240; i + 1 < n && body[i] != 255; i += body[i] ? body[i + 1] + 2 : 1) {
		int option = body[i], size = body[i + 1];

		if (!option || i + 2 + size > n)
			continue;
		if (option == 53 && size)
			kind = body[i + 2];
		if (size >= 4 && (option == 1 || option == 3 || option == 6))
			memcpy(found + option / 3, body + i + 2, 4);
		if (option == 54 && size >= 4)
			memcpy(&from, body + i + 2, 4);
	}
	if (kind == 2) {
		memcpy(&offered, body + 16, 4);
		server = from;
		ask_address(3);
	} else if (kind == 5) {
		memcpy(&address, body + 16, 4);
		mask = found[0];
		gateway = found[1];
		resolver = found[2];
		lease = LEASE;
		show_address();
	}
}

static void tell(struct link *link, char *what, const void *data, long n)
{
	long at = strlen(link->key);

	memcpy(answer, link->key, at);
	answer[at++] = ' ';
	memcpy(answer + at, what, strlen(what));
	at += strlen(what);
	answer[at++] = '\n';
	memcpy(answer + at, data, n);
	put(answers, answer, at + n);
}

static void drop(struct link *link, char *why)
{
	tell(link, "end", why, strlen(why));
	link->state = IDLE;
}

static void send_segment(struct link *link, int flags, const void *data, long n)
{
	struct segment *segment = (struct segment *)out.body;

	*segment = (struct segment){
		.source = swap(link->own), .target = swap(link->port), .at = swap32(link->sent),
		.next = swap32(link->next), .size = 0x50, .flags = flags, .window = swap(ROOM - link->length),
	};
	memcpy(segment + 1, data, n);
	if (flags & SYN) {
		segment->size = 0x60;
		memcpy(segment + 1, "\x02\x04\x05\x78", 4);
		n = 4;
	}
	send(TCP, link->address, sizeof *segment + n);
}

static void ask_name(struct link *link)
{
	u8 *body = out.body + 8, *at = body + 12, *size = at++;

	link->query = chance();
	memset(body, 0, 12);
	memcpy(body, &link->query, 2);
	body[2] = 1;
	body[5] = 1;
	for (char *s = link->host; *s; s++)
		if (*s == '.') {
			*size = at - size - 1;
			size = at++;
		} else {
			*at++ = *s;
		}
	*size = at - size - 1;
	memcpy(at, "\0\0\1\0\1", 5);
	send_udp(resolver, link->own, NAMES, at + 5 - body);
}

static void act(struct link *link)
{
	if (link->state == LOOKING) {
		ask_name(link);
	} else if (link->state == OPENING) {
		send_segment(link, SYN, 0, 0);
	} else if (link->state == OPEN && *link->request) {
		send_segment(link, ACK | PUSH, link->request, strlen(link->request));
	}
}

static void deliver(struct link *link)
{
	long before = link->length;

	while (link->credit && link->length) {
		long n = link->length < PIECE ? link->length : PIECE;

		tell(link, "data", link->room, n);
		link->length -= n;
		memmove(link->room, link->room + n, link->length);
		link->credit--;
	}
	if (link->ended && !link->length) {
		drop(link, "");
		return;
	}
	if (before - link->length && link->state == OPEN && before > ROOM / 2)
		send_segment(link, ACK, 0, 0);
}

static const u8 *skip_name(const u8 *at, const u8 *end)
{
	while (at < end && *at && *at < 0xC0)
		at += *at + 1;
	return at + (at < end && *at ? 2 : 1);
}

static void take_name(struct link *link, const u8 *body, long n)
{
	const u8 *end = body + n, *at = body + 12;
	int count;

	if (n < 12 || memcmp(body, &link->query, 2) || link->state != LOOKING)
		return;
	count = body[6] << 8 | body[7];
	at = skip_name(at, end) + 4;
	for (; count && at < end; count--) {
		at = skip_name(at, end);
		if (at + 10 > end)
			break;
		if (at[1] == 1 && at[9] == 4 && at + 14 <= end) {
			memcpy(&link->address, at + 10, 4);
			link->state = OPENING;
			link->tries = 0;
			act(link);
			return;
		}
		at += 10 + (at[8] << 8 | at[9]);
	}
	drop(link, "no such host");
}

static void take_udp(struct packet *packet, long n)
{
	u16 heads[4];

	if (n < 8)
		return;
	memcpy(heads, packet->body, sizeof heads);
	if (swap(heads[2]) < 8 || swap(heads[2]) > n)
		return;
	n = swap(heads[2]) - 8;
	if (heads[1] == swap(ASK_ADDRESS))
		take_address(packet->body + 8, n);
	for (struct link *link = links; link < links + LINKS; link++)
		if (link->state == LOOKING && heads[1] == swap(link->own) && heads[0] == swap(NAMES) && packet->source == resolver)
			take_name(link, packet->body + 8, n);
}

static void take_data(struct link *link, struct segment *segment, long n)
{
	long head = (segment->size >> 4) * 4, late = link->next - swap32(segment->at), length = n - head;
	const u8 *data = (u8 *)segment + head;

	late = (int)late;
	if (late < 0 || late > length) {
		if (length || segment->flags & FIN)
			send_segment(link, ACK, 0, 0);
		return;
	}
	data += late;
	length -= late;
	if (length > ROOM - link->length)
		length = ROOM - link->length;
	memcpy(link->room + link->length, data, length);
	link->length += length;
	link->next += length;
	if (segment->flags & FIN && data + length == (u8 *)segment + n) {
		link->next++;
		link->ended = 1;
	}
	if (length || segment->flags & FIN) {
		send_segment(link, link->ended ? ACK | FIN : ACK, 0, 0);
		deliver(link);
	}
}

static void take_segment(struct link *link, struct segment *segment, long n)
{
	u32 next = swap32(segment->next);

	link->quiet = 0;
	if (segment->flags & RST) {
		if (link->state == OPENING ? next == link->sent + 1 : segment->at == swap32(link->next))
			drop(link, link->state == OPENING ? "refused" : "cut off");
		return;
	}
	if (link->state == OPENING) {
		if ((segment->flags & (SYN | ACK)) != (SYN | ACK) || next != link->sent + 1)
			return;
		link->state = OPEN;
		link->tries = 0;
		link->sent++;
		link->next = swap32(segment->at) + 1;
		act(link);
		return;
	}
	if (segment->flags & ACK && *link->request && next == link->sent + strlen(link->request)) {
		link->sent = next;
		*link->request = 0;
		link->tries = 0;
	}
	take_data(link, segment, n);
}

static void take_tcp(struct packet *packet, long n)
{
	struct segment *segment = (struct segment *)packet->body;

	if (n < (long)sizeof *segment || (segment->size >> 4) * 4 > n || segment->size < 0x50 || sum_of(packet, n))
		return;
	for (struct link *link = links; link < links + LINKS; link++)
		if ((link->state == OPENING || link->state == OPEN) && link->address == packet->source &&
			segment->source == swap(link->port) && segment->target == swap(link->own)) {
			take_segment(link, segment, n);
			return;
		}
}

static void take_ping(struct packet *packet, long n)
{
	if (n < 8 || packet->body[0] != 8)
		return;
	memcpy(out.body, packet->body, n);
	out.body[0] = out.body[2] = out.body[3] = 0;
	*(u16 *)(out.body + 2) = fold(add_up(out.body, n, 0));
	send(ICMP, packet->source, n);
}

static void take_host(struct question *question)
{
	if (question->what == swap(1) && question->wanted == address && address)
		ask_host(2, question->sender, question->source);
	if (question->what != swap(2) || !question->source)
		return;
	if (!find_host(question->source)) {
		hosts[host_count % HOSTS].address = question->source;
		memcpy(hosts[host_count++ % HOSTS].is, question->sender, 6);
	}
	if (held_size) {
		memcpy(held.to, question->sender, 6);
		put(ether, &held, held_size);
		held_size = 0;
	}
}

static void hear(int in)
{
	static struct packet packet;
	long n = read(in, &packet, sizeof packet), length = swap(packet.length);

	if (packet.kind == ARP && n >= (long)sizeof(struct question))
		take_host((struct question *)&packet);
	if (packet.kind != IP || n < 34 || packet.version != 0x45 || length < 20 || length + 14 > n)
		return;
	if (packet.part & 0xFF3F || fold(add_up(&packet.version, 20, 0)) || (address && packet.target != address && packet.target != ~0u))
		return;
	if (packet.protocol == UDP)
		take_udp(&packet, length - 20);
	else if (packet.protocol == TCP)
		take_tcp(&packet, length - 20);
	else if (packet.protocol == ICMP)
		take_ping(&packet, length - 20);
}

static u32 number_of(char *host)
{
	u32 all = 0;

	for (int i = 0; i < 4; i++) {
		long n = *host >= '0' && *host <= '9' ? parse(&host) : 256;

		if (n > 255 || *host != (i < 3 ? '.' : 0))
			return 0;
		host++;
		all |= n << i * 8;
	}
	return all;
}

static void begin(struct link *link, char *key, char *host, long port, char *request)
{
	char *kept = link->request;
	u8 *room = link->room;

	if (!room) {
		room = grow(ROOM + REQUEST);
		kept = (char *)room + ROOM;
	}
	memset(link, 0, sizeof *link);
	link->room = room;
	link->request = kept;
	memcpy(link->key, key, strlen(key) + 1);
	if (!room || strlen(host) >= sizeof link->host || strlen(request) > SEGMENT || port < 1 || port > 65535) {
		drop(link, "bad address");
		return;
	}
	memcpy(link->host, host, strlen(host) + 1);
	memcpy(link->request, request, strlen(request) + 1);
	link->port = port;
	link->own = 49152 + chance() % 16384;
	link->sent = chance();
	link->credit = AHEAD;
	link->address = number_of(host);
	link->state = link->address ? OPENING : LOOKING;
	if (address)
		act(link);
}

static char *word(char **at)
{
	char *start = *at;

	while (**at && **at != ' ' && **at != '\n')
		(*at)++;
	if (**at)
		*(*at)++ = 0;
	return start;
}

static void obey(void)
{
	char *at = message, *key, *what;
	struct link *link = links;

	message[read(asked, message, LONGEST)] = 0;
	key = word(&at);
	what = word(&at);
	if (!*key || strlen(key) >= KEYS)
		return;
	while (link < links + LINKS && (link->state == IDLE || strcmp(link->key, key)))
		link++;
	if (link < links + LINKS) {
		link->quiet = 0;
		if (!strcmp(what, "more")) {
			link->credit++;
			deliver(link);
		} else if (!strcmp(what, "stop")) {
			if (link->state == OPEN)
				send_segment(link, RST | ACK, 0, 0);
			link->state = IDLE;
		}
		return;
	}
	if (!strcmp(what, "more") || !strcmp(what, "stop"))
		return;
	for (link = links; link < links + LINKS && link->state != IDLE;)
		link++;
	if (link < links + LINKS) {
		long port = parse(&at);

		at += *at == '\n';
		begin(link, key, what, port, at);
	}
}

static void pass_second(void)
{
	if (lease)
		lease--;
	if (!lease && !(wait_more = (wait_more + 1) % 3)) {
		ticket = chance();
		ask_address(1);
	}
	for (struct link *link = links; link < links + LINKS; link++) {
		if (link->state == IDLE)
			continue;
		if (++link->quiet > FORGET)
			drop(link, "no answer");
		else if ((link->state != OPEN || *link->request) && ++link->tries > TRIES)
			drop(link, address ? "no answer" : "no network");
		else if (address)
			act(link);
	}
}

int main(void)
{
	char text[18], *hex = text;
	int seconds = wire("seconds", IN), in, from = wire("ether.address", IN | TEXT | LEVEL | GLOBAL);

	if (from < 0)
		return 0;
	read(from, text, sizeof text);
	for (int i = 0; i < 12; i++, hex += i % 2 ? 0 : 3)
		own[i / 2] = own[i / 2] << 4 | (hex[i % 2] > '9' ? hex[i % 2] - 'a' + 10 : hex[i % 2] - '0');
	in = wire("ether.in", IN | TEXT | EVENT);
	ether = wire("ether.out", OUT | TEXT | EVENT);
	asked = wire("net.ask", IN | TEXT | EVENT);
	answers = wire("net.answer", OUT | TEXT | EVENT);
	shown = wire("net.address", OUT | TEXT | LEVEL);
	ticket = chance();
	ask_address(1);
	for (;;) {
		int ticked = wait();

		if (ticked == in)
			hear(in);
		else if (ticked == asked)
			obey();
		else if (ticked == seconds)
			pass_second();
	}
}

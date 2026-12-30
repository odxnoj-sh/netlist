#include "net.h"

static u64 pages(u64 length)
{
	return (sizeof(struct text) + length + PAGE) / PAGE;
}

int text_add(struct text **text, const void *bytes, u64 length)
{
	struct text *old = *text, *new = old;
	u64 before = old ? old->length : 0, after = before + length;

	if (!length)
		return 1;
	if (after > (old ? LONGEST + PAGE : LARGEST))
		return 0;
	if (!old || old->refs > 1 || pages(after) > pages(before)) {
		new = take(pages(after));
		if (!new)
			return 0;
		new->refs = 1;
		if (old)
			memcpy(new->bytes, old->bytes, before);
	}
	memcpy(new->bytes + before, bytes, length);
	new->bytes[after] = 0;
	new->length = after;
	if (new != old)
		text_free(old);
	*text = new;
	return 1;
}

struct text *text_make(const void *bytes, u64 length)
{
	struct text *text = 0;

	if (!text_add(&text, bytes, length))
		lose();
	return text;
}

void text_say(struct text **text, const char *s)
{
	text_add(text, s, strlen(s));
}

void text_number(struct text **text, long n)
{
	char number[24];

	text_say(text, decimal(number + sizeof number, n));
}

struct text *text_hold(struct text *text)
{
	if (text)
		text->refs++;
	return text;
}

void text_free(struct text *text)
{
	if (text && !--text->refs)
		give(text, pages(text->length));
}

long text_compare(struct text *a, struct text *b)
{
	u64 x = a ? a->length : 0, y = b ? b->length : 0;
	int order = memcmp(a ? a->bytes : 0, b ? b->bytes : 0, x < y ? x : y);

	return order ? order : (long)x - (long)y;
}

union value value_hold(int how, union value value)
{
	if (how & TEXT)
		text_hold(value.text);
	return value;
}

void value_free(int how, union value value)
{
	if (how & TEXT)
		text_free(value.text);
}

u64 value_size(int how, union value value)
{
	if (how & TEXT)
		return value.text ? value.text->length : 0;
	return sizeof value.number;
}

#include "net.h"

enum { REST = 0x80, LEAD = 0xC0, ROOM = 16384 };
enum { LEFT = 1, RIGHT = 2, MIDDLE = 4 };
enum { WORD = 1, LINE, EVERYTHING };

extern u8 text[LONGEST], view[ROOM];
extern long length, spot, mark, top, columns, rows, shown, clicked;

long low(void);
long high(void);
long before(long at);
long after(long at);
long whole(long at);
long start_of(long at);
long end_of(long at);
long next_column(long column, u8 c);
long next_row(long from);
long row_of(long at);
long skip(long from, long n);
long at_column(long from, long column);
int is_word(long at);
long word_start(long at);
long word_end(long at);
int press(long at);
void emit(u8 c);
long draw_row(long from, long next, long cursor);

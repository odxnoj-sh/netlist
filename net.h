typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long u64;

enum { IN = 1, OUT = 2, INT = 0, TEXT = 4, LEVEL = 0, EVENT = 8, KEPT = 16, GLOBAL = 32 };
enum { NAME = 32, PAGE = 4096, LONGEST = 65536, LARGEST = 1 << 23 };
enum { INVERT = 14, DIM = 15, BOX = 16, PICK = 17, RULE = 18, PICTURE = 19 };
enum { WIDE = 12, HIGH = 24 };
enum { BLACK = 0, WHITE = 0xFFFFFF };
enum { PROGRAM = 0xBF, PLAIN = 23 };

enum { OVER, MORE, ASK };

int wire(char *name, int how);
long get(int wire, void *buf, long n);
long put(int wire, void *buf, long n);
int wait(void);
void *grow(long n);
void exit(void);

long read(int wire, void *to, long n);
char *mine(char *message, char *me);
int place(int windows, char *me, long *columns, long *rows);
int corner(int windows, char *me, long *x, long *y);
int canvas(char *me, char *view, long *n);
long title(char *to, char *me);
int listed(char *name, char *names);
long scrolled(char *typed, long top, long lines, long rows);
void visit(int wire, char *clicked);
int holds(char *text, long length, char *what);
int is_code(char *text, long length);
long days(long year, long month, long day);

void *memcpy(void *to, const void *from, u64 n);
void *memmove(void *to, const void *from, u64 n);
void *memset(void *to, int c, u64 n);
int memcmp(const void *a, const void *b, u64 n);
u64 strlen(const char *s);
int strcmp(const char *a, const char *b);
int member(char c, const char *set);
long parse(char **at);
char *digits(char *end, u64 n, u64 base);
char *decimal(char *end, long n);

enum { PATIENCE = 20, RESERVE = 1024, QUEUE = 64, WIRES = 512, ENDS = 1024, OWN = 32, RULES = 512, SOURCES = 32, DEPTH = 32 };
enum { HERTZ = 100, DISKS = 8, ITSELF = 1 << 19 };
enum { FREE, READY, ASLEEP, PAUSED, EXITED };
enum { FAILED, DONE, WAITING };

struct text {
	u32 refs, length;
	u8 bytes[];
};

union value {
	long number;
	struct text *text;
};

struct wire {
	char name[NAME];
	int how, ticked, pending, made;
	long beat;
	union value now, next;
	struct end *ends, *writer;
};

struct end {
	struct wire *wire;
	struct end *next;
	struct program *program;
	char *owner;
	int how, fresh;
	u32 first, count, at;
	union value reading, *queue;
};

struct frame {
	u64 saved[9], base, count, third, second, first, result;
	u64 vector, error, address, code, flags, stack, data;
};

struct program {
	_Alignas(16) struct frame frame;
	_Alignas(16) u8 reals[512];
	char name[NAME], image[NAME];
	int state, ticks, count, answers, first, stale;
	u64 *space, end;
	struct end *ends[OWN];
	union value answer;
};

struct statement {
	int kind;
	char *name, *other, *source;
	u8 *code, *end;
};

struct rule {
	struct statement is;
	struct text *op;
	struct wire *target, *from[SOURCES];
	int count;
};

struct disk {
	u64 sectors;
	u32 shift, pages;
};

struct partition {
	u64 type[2], id[2], first, last, attributes;
	u16 name[36];
};

struct image {
	char name[24];
	u32 at, length;
};

struct run {
	u8 *at, *end;
	int once, count, depth;
	struct wire **known, *found[SOURCES];
	struct {
		int type;
		union value is;
	} stack[DEPTH];
};

struct screen {
	volatile u32 *pixels;
	u32 width, height, stride;
	int red_first;
};

struct map {
	u64 size, entry, bytes[8192];
};

extern struct map map;
extern struct screen screen;
extern struct wire wires[WIRES];
extern struct rule rules[RULES];
extern int rule_count, booting, live, unfinished;
extern u64 ram, used, spare;
extern long turns, ticks;
extern u64 disk_blocks, itself_size;
extern const u64 disk_ours[2];
extern int disk_count;
extern u8 *itself;
extern const u8 entries[][16];
extern const struct image images[];
extern const char logo[], help[], font[];

_Noreturn void start(void);
_Noreturn void resume(struct frame *frame);
void print(char *text);

void cpu_start(void);
char *cpu_name(void);
u64 cpu_cycles(void);
_Noreturn void cpu_run(struct frame *frame, u64 *space);
_Noreturn void cpu_idle(void);
void frame_start(struct frame *frame, u64 address, u64 stack);
void cpu_reals(u8 *from);
void cpu_no_reals(u8 *reals);
u64 *space_make(void);
void *space_add(u64 *space, u64 address);
void space_free(u64 *space);
void listen(int line);
u8 port_in(u16 port);
void port_out(u16 port, u8 value);
u32 port_in32(u16 port);
void port_out32(u16 port, u32 value);
int cpu_is_virtual(void);
void vmware(u32 command, u32 value, u32 *to);
volatile u32 *cpu_map(u64 physical);
u32 pci(u32 function, u32 at);
u32 pci_find(u32 class, u32 function);
volatile u32 *pci_open(u32 function);

void memory_start(void);
void *take(u64 count);
void give(void *start, u64 count);

struct text *text_make(const void *bytes, u64 length);
int text_add(struct text **text, const void *bytes, u64 length);
struct text *text_hold(struct text *text);
void text_say(struct text **text, const char *s);
void text_number(struct text **text, long n);
void text_free(struct text *text);
long text_compare(struct text *a, struct text *b);
union value value_hold(int how, union value value);
void value_free(int how, union value value);
u64 value_size(int how, union value value);

struct wire *wire_find(char *name);
struct wire *wire_make(char *name, int how);
void wire_set(struct wire *wire, union value value);
void wire_number(struct wire *wire, long number);
void wire_text(struct wire *wire, const void *bytes, u64 length);
void wire_tidy(struct wire *wire);
struct end *end_make(char *name, int how, char *owner, struct program *program);
int end_next(struct end *end);
void end_free(struct end *end);
void settle(void);

int evaluate(struct run *run);
int push(struct run *run, int type, union value value);
void pop(struct run *run, int count);
void rule_run(void);
void rule_refresh(void);
int rule_add(struct statement *statement, struct run *run, struct text *op);
struct rule *rule_of(struct wire *target);
struct rule *rule_using(struct wire *wire);
void rule_drop(struct wire *target);

struct program *program_start(char *name, char *image, const u8 *bytes, u64 length);
struct program *program_find(char *name);
struct program *program_each(struct program *after);
void program_end(struct program *program);
void program_hold(struct program *program);
void program_resume(struct program *program);
void program_wake(struct program *program);
int program_busy(void);
void program_call(struct frame *frame);
void program_fault(struct frame *frame);
void program_tick(void);
_Noreturn void program_run(void);

int fail(char *a, char *b, char *c);
void lose(void);
struct wire *system_target(char *name, int type);
int system_call(struct run *run);
void system_give(struct end *end);
void system_changed(struct wire *wire);
void system_stop(struct program *program);
void system_error(struct text *line);
void system_trouble(char *text);
void system_start(void);
void system_tick(void);
void system_run(void);
void system_save(void);
int is_image(int how, union value value);

void say(char *s);
void say_bytes(const void *bytes, u64 length);
void say_line(void);
void say_value(int type, union value value);
void say_reply(int kind);
void say_end(char *error);
struct text *say_wires(void);
struct text *say_silk(void);

void disk_start(void);
struct disk disk_use(int n);
int disk_find(struct disk disk);
int disk_transfer(int writes, u64 sector, void *bytes, u32 pages);
int disk_read(u64 block, void *page);
int disk_write(u64 block, void *page);
int disk_flush(void);
void ether_start(void);
void ether_run(void);
void setup_start(void);
void setup_run(void);

void log_start(void);
int log_open(void);
int log_statement(struct statement *statement);
int log_value(struct wire *wire);
struct text *log_next(void);

void time_start(void);
void time_tick(void);
void keys_start(void);
void keys_read(void);
int keys_feed(void);
void serial_start(void);
void serial_read(void);
int serial_feed(void);
void serial_send(void);
void serial_put(u8 c);
void screen_start(void);
void screen_draw(void);
void screen_print(char *text);

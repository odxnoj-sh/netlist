#include "net.h"

enum { ADDRESS = 1024, REPLY = 1 << 21 };
enum { HEARING, HEARD, LOST };

struct site {
	int gopher;
	long port;
	char kind, host[128], path[ADDRESS];
};

extern char reply[REPLY + 1];
extern long replied;

char *site_read(char *address, struct site *site);
void site_join(struct site *site, char *to, const char *from);
int talk_start(struct site *site);
int talk_hear(int ticked, char **why);
void talk_stop(void);
char *talk_body(void);
char *talk_field(char *name, char *to, long room);
char lower(char c);
int starts(const char *s, const char *with);

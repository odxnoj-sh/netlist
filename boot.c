#include "net.h"

#define FIRMWARE __attribute__((ms_abi))

enum { RGB, BGR };
enum { LOADER_DATA = 2 };

struct info {
	u32 version, width, height, format, masks[4], stride;
};

struct mode {
	u32 count, current;
	struct info *info;
	u64 size;
	u32 *pixels;
};

struct graphics {
	void *calls[3];
	struct mode *mode;
};

struct services {
	void *before[7];
	FIRMWARE u64 (*map)(u64 *size, void *map, u64 *key, u64 *entry, u32 *version);
	FIRMWARE u64 (*reserve)(int type, u64 size, u8 **at);
	void *between[10];
	FIRMWARE u64 (*ask)(void *handle, void *name, void *found);
	void *others[9];
	FIRMWARE u64 (*leave)(void *image, u64 key);
	void *after[10];
	FIRMWARE u64 (*locate)(void *name, void *key, void *found);
};

struct system {
	void *before[12];
	struct services *services;
};

struct loaded {
	void *before[3], *device;
};

struct file {
	u64 version;
	FIRMWARE u64 (*open)(struct file *file, struct file **new, const u16 *name, u64 mode, u64 attributes);
	void *between[2];
	FIRMWARE u64 (*read)(struct file *file, u64 *size, void *to);
};

struct volume {
	u64 version;
	FIRMWARE u64 (*open)(struct volume *volume, struct file **root);
};

static u64 loaded_name[2] = { 0x11D295625B1B31A1, 0x3B7269C9A0003F8E };
static u64 volume_name[2] = { 0x11D26459964E5B22, 0x3B7269C9A000398E };
static u64 graphics_name[2] = { 0x4A3823DC9042A9DE, 0x6A5180D0DE7AFB96 };
struct map map;
u8 *itself;
u64 itself_size;

_Noreturn void kernel(void)
{
	memory_start();
	system_start();
	serial_start();
	screen_start();
	keys_start();
	time_start();
	setup_start();
	ether_start();
	log_start();
	program_run();
}

static u64 leave(void *image, struct services *services)
{
	u64 status, key;
	u32 version;

	do {
		map.size = sizeof map.bytes;
		status = services->map(&map.size, map.bytes, &key, &map.entry, &version);
		if (status)
			return status;
	} while (services->leave(image, key));
	return 0;
}

static void find_screen(struct services *services)
{
	struct graphics *graphics;
	struct info *info;

	if (services->locate(graphics_name, 0, &graphics))
		return;
	info = graphics->mode->info;
	if (info->format != RGB && info->format != BGR)
		return;
	screen.pixels = graphics->mode->pixels;
	screen.width = info->width;
	screen.height = info->height;
	screen.stride = info->stride;
	screen.red_first = info->format == RGB;
}

static void read_itself(void *image, struct services *services)
{
	struct loaded *loaded;
	struct volume *volume;
	struct file *root, *file;
	u64 size = ITSELF;

	if (services->ask(image, loaded_name, &loaded) || services->ask(loaded->device, volume_name, &volume) ||
		volume->open(volume, &root) || root->open(root, &file, u"\\EFI\\BOOT\\BOOTX64.EFI", 1, 0) ||
		services->reserve(LOADER_DATA, size, &itself) || file->read(file, &size, itself))
		return;
	itself_size = size < ITSELF ? size : 0;
}

FIRMWARE u64 boot(void *image, struct system *system)
{
	u64 status;

	find_screen(system->services);
	read_itself(image, system->services);
	status = leave(image, system->services);
	if (status)
		return status;
	cpu_start();
	start();
}

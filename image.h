struct bitmap {
	long wide, high;
	u32 *pixels;
};

int image_known(const u8 *bytes, long n);
int image_read(u8 *bytes, long n, struct bitmap *to);
void image_draw(struct bitmap *image, long wide, long high, u32 *to, long stride, long from, long until);
void *image_room(long n);
void image_forget(void);

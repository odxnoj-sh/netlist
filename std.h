typedef signed char int8_t;
typedef unsigned char uint8_t;
typedef short int16_t;
typedef unsigned short uint16_t;
typedef int int32_t;
typedef unsigned int uint32_t;
typedef long int64_t;
typedef unsigned long uint64_t;
typedef int8_t int_least8_t, int_fast8_t;
typedef uint8_t uint_least8_t, uint_fast8_t;
typedef int16_t int_least16_t;
typedef uint16_t uint_least16_t;
typedef int32_t int_least32_t;
typedef uint32_t uint_least32_t;
typedef int64_t int_least64_t, int_fast16_t, int_fast32_t, int_fast64_t;
typedef uint64_t uint_least64_t, uint_fast16_t, uint_fast32_t, uint_fast64_t;
typedef long intptr_t, intmax_t, ptrdiff_t, ssize_t, time_t, clock_t, off_t;
typedef unsigned long uintptr_t, uintmax_t, size_t;
typedef int wchar_t, wint_t, sig_atomic_t;
typedef unsigned short char16_t;
typedef unsigned int char32_t;
typedef long *va_list;
typedef long jmp_buf[8];
typedef struct file FILE;
typedef struct { int quot, rem; } div_t;
typedef struct { long quot, rem; } ldiv_t;

struct tm {
	int tm_sec, tm_min, tm_hour, tm_mday, tm_mon, tm_year, tm_wday, tm_yday, tm_isdst;
};

#define __STDC__ 1
#define __STDC_VERSION__ 201112L
#define __STDC_HOSTED__ 1
#define __STDC_NO_ATOMICS__ 1
#define __STDC_NO_COMPLEX__ 1
#define __STDC_NO_THREADS__ 1
#define __STDC_NO_VLA__ 1
#define __x86_64__ 1
#define __netlist__ 1
#define NULL ((void *)0)
#define bool _Bool
#define true 1
#define false 0
#define noreturn _Noreturn
#define alignof _Alignof
#define EOF (-1)
#define BUFSIZ 512
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
#define stdin standard_file(0)
#define stdout standard_file(1)
#define stderr standard_file(2)
#define EXIT_SUCCESS 0
#define EXIT_FAILURE 1
#define RAND_MAX 2147483647
#define CLOCKS_PER_SEC 100
#define offsetof(type, member) ((size_t)&((type *)0)->member)
#define va_start(list, last) ((list) = __values)
#define va_copy(to, from) ((to) = (from))
#define va_end(list) ((void)0)
#define assert(is) ((is) ? (void)0 : failed(#is, __LINE__))
#define errno (*standard_error())
#define ENOENT 2
#define ENOMEM 12
#define EINVAL 22
#define EDOM 33
#define ERANGE 34

#define CHAR_BIT 8
#define SCHAR_MIN (-128)
#define SCHAR_MAX 127
#define UCHAR_MAX 255
#define CHAR_MIN (-128)
#define CHAR_MAX 127
#define SHRT_MIN (-32768)
#define SHRT_MAX 32767
#define USHRT_MAX 65535
#define INT_MIN (-2147483647 - 1)
#define INT_MAX 2147483647
#define UINT_MAX 4294967295U
#define LONG_MIN (-9223372036854775807L - 1)
#define LONG_MAX 9223372036854775807L
#define ULONG_MAX 18446744073709551615UL
#define LLONG_MIN LONG_MIN
#define LLONG_MAX LONG_MAX
#define ULLONG_MAX ULONG_MAX
#define INT8_MIN SCHAR_MIN
#define INT8_MAX SCHAR_MAX
#define UINT8_MAX UCHAR_MAX
#define INT16_MIN SHRT_MIN
#define INT16_MAX SHRT_MAX
#define UINT16_MAX USHRT_MAX
#define INT32_MIN INT_MIN
#define INT32_MAX INT_MAX
#define UINT32_MAX UINT_MAX
#define INT64_MIN LONG_MIN
#define INT64_MAX LONG_MAX
#define UINT64_MAX ULONG_MAX
#define INTPTR_MAX LONG_MAX
#define UINTPTR_MAX ULONG_MAX
#define INTMAX_MAX LONG_MAX
#define UINTMAX_MAX ULONG_MAX
#define PTRDIFF_MAX LONG_MAX
#define SIZE_MAX ULONG_MAX
#define INT32_C(n) n
#define UINT32_C(n) n ## U
#define INT64_C(n) n ## L
#define UINT64_C(n) n ## UL
#define PRId8 "d"
#define PRId16 "d"
#define PRId32 "d"
#define PRId64 "ld"
#define PRIi32 "i"
#define PRIi64 "li"
#define PRIu8 "u"
#define PRIu16 "u"
#define PRIu32 "u"
#define PRIu64 "lu"
#define PRIx8 "x"
#define PRIx16 "x"
#define PRIx32 "x"
#define PRIx64 "lx"
#define PRIX32 "X"
#define PRIX64 "lX"
#define SCNd32 "d"
#define SCNd64 "ld"
#define SCNu32 "u"
#define SCNu64 "lu"

#define FLT_RADIX 2
#define FLT_DIG 6
#define FLT_MANT_DIG 24
#define FLT_EPSILON 1.1920928955078125e-07F
#define FLT_MAX 3.40282346638528859812e+38F
#define FLT_MIN 1.17549435082228750797e-38F
#define DBL_DIG 15
#define DBL_MANT_DIG 53
#define DBL_EPSILON 2.2204460492503131e-16
#define DBL_MAX 1.7976931348623157e+308
#define DBL_MIN 2.2250738585072014e-308
#define LDBL_DIG DBL_DIG
#define LDBL_EPSILON DBL_EPSILON
#define LDBL_MAX DBL_MAX
#define LDBL_MIN DBL_MIN
#define INFINITY (1.0F / 0.0F)
#define NAN (-(0.0F / 0.0F))
#define HUGE_VAL (1.0 / 0.0)
#define isnan(x) ((x) != (x))
#define isinf(x) (fabs(x) == HUGE_VAL)
#define isfinite(x) (fabs(x) <= DBL_MAX)
#define signbit(x) ((x) < 0 || 1 / (x) < 0)
#define M_E 2.7182818284590452354
#define M_LN2 0.69314718055994530942
#define M_LN10 2.30258509299404568402
#define M_PI 3.14159265358979323846
#define M_PI_2 1.57079632679489661923
#define M_PI_4 0.78539816339744830962
#define M_SQRT2 1.41421356237309504880

FILE *standard_file(int which);
int *standard_error(void);
_Noreturn void failed(char *what, int line);

int printf(const char *format, ...);
int fprintf(FILE *file, const char *format, ...);
int sprintf(char *to, const char *format, ...);
int snprintf(char *to, size_t room, const char *format, ...);
int vfprintf(FILE *file, const char *format, va_list values);
#define vprintf(format, values) vfprintf(stdout, format, values)
#define vsprintf(to, format, values) snprintf_at(to, INT_MAX, format, values)
#define vsnprintf(to, room, format, values) snprintf_at(to, room, format, values)
int snprintf_at(char *to, size_t room, const char *format, va_list values);
int scanf(const char *format, ...);
int fscanf(FILE *file, const char *format, ...);
int sscanf(const char *from, const char *format, ...);
int puts(const char *s);
int fputs(const char *s, FILE *file);
int putchar(int c);
int fputc(int c, FILE *file);
#define putc(c, file) fputc(c, file)
int getchar(void);
int fgetc(FILE *file);
#define getc(file) fgetc(file)
int ungetc(int c, FILE *file);
char *gets(char *to);
char *fgets(char *to, int room, FILE *file);
int fflush(FILE *file);
FILE *fopen(const char *name, const char *how);
int fclose(FILE *file);
size_t fread(void *to, size_t size, size_t count, FILE *file);
size_t fwrite(const void *from, size_t size, size_t count, FILE *file);
int fseek(FILE *file, long to, int from);
long ftell(FILE *file);
#define rewind(file) ((void)fseek(file, 0, SEEK_SET))
int feof(FILE *file);
#define ferror(file) ((void)(file), 0)
#define clearerr(file) ((void)(file))
void perror(const char *s);

void *malloc(size_t n);
void *calloc(size_t count, size_t n);
void *realloc(void *old, size_t n);
void free(void *old);
_Noreturn void exit(int code);
_Noreturn void abort(void);
int atexit(void (*f)(void));
char *getenv(const char *name);
#define system(s) ((s) ? -1 : 0)
int rand(void);
void srand(unsigned seed);
int abs(int n);
long labs(long n);
#define llabs(n) labs(n)
int atoi(const char *s);
long atol(const char *s);
#define atoll(s) atol(s)
double atof(const char *s);
long strtol(const char *s, char **end, int radix);
unsigned long strtoul(const char *s, char **end, int radix);
#define strtoll(s, end, radix) strtol(s, end, radix)
#define strtoull(s, end, radix) strtoul(s, end, radix)
double strtod(const char *s, char **end);
#define strtof(s, end) ((float)strtod(s, end))
void qsort(void *base, size_t count, size_t size, int (*compare)(const void *, const void *));
void *bsearch(const void *key, const void *base, size_t count, size_t size, int (*compare)(const void *, const void *));
#define div(a, b) ((div_t){ (a) / (b), (a) % (b) })
#define ldiv(a, b) ((ldiv_t){ (a) / (b), (a) % (b) })

time_t time(time_t *to);
clock_t clock(void);
struct tm *localtime(const time_t *from);
#define gmtime(from) localtime(from)
time_t mktime(struct tm *from);
size_t strftime(char *to, size_t room, const char *format, const struct tm *from);
char *asctime(const struct tm *from);
char *ctime(const time_t *from);
#define difftime(a, b) ((double)((a) - (b)))
unsigned sleep(unsigned seconds);

char *strcpy(char *to, const char *from);
char *strncpy(char *to, const char *from, size_t n);
char *strcat(char *to, const char *from);
char *strncat(char *to, const char *from, size_t n);
int strncmp(const char *a, const char *b, size_t n);
#define strcoll(a, b) strcmp(a, b)
int strcasecmp(const char *a, const char *b);
int strncasecmp(const char *a, const char *b, size_t n);
char *strchr(const char *s, int c);
char *strrchr(const char *s, int c);
char *strstr(const char *s, const char *what);
char *strtok(char *s, const char *between);
char *strdup(const char *s);
size_t strspn(const char *s, const char *set);
size_t strcspn(const char *s, const char *set);
char *strpbrk(const char *s, const char *set);
void *memchr(const void *s, int c, size_t n);
char *strerror(int code);

int isdigit(int c);
int isxdigit(int c);
int isupper(int c);
int islower(int c);
int isalpha(int c);
int isalnum(int c);
int isspace(int c);
int isblank(int c);
int ispunct(int c);
int isprint(int c);
int isgraph(int c);
int iscntrl(int c);
int toupper(int c);
int tolower(int c);

int setjmp(jmp_buf place);
_Noreturn void longjmp(jmp_buf place, int value);

double sqrt(double x);
double fabs(double x);
double floor(double x);
double ceil(double x);
double trunc(double x);
double round(double x);
double rint(double x);
double fmod(double x, double y);
double sin(double x);
double cos(double x);
double tan(double x);
double asin(double x);
double acos(double x);
double atan(double x);
double atan2(double y, double x);
double exp(double x);
double exp2(double x);
double log(double x);
double log2(double x);
double log10(double x);
double pow(double x, double y);
double sinh(double x);
double cosh(double x);
double tanh(double x);
double cbrt(double x);
double hypot(double x, double y);
double ldexp(double x, int n);
double frexp(double x, int *n);
double modf(double x, double *whole);
double fmin(double x, double y);
double fmax(double x, double y);
#define lround(x) ((long)round(x))
#define sqrtf(x) ((float)sqrt(x))
#define fabsf(x) ((float)fabs(x))
#define floorf(x) ((float)floor(x))
#define ceilf(x) ((float)ceil(x))
#define roundf(x) ((float)round(x))
#define fmodf(x, y) ((float)fmod(x, y))
#define sinf(x) ((float)sin(x))
#define cosf(x) ((float)cos(x))
#define tanf(x) ((float)tan(x))
#define atan2f(y, x) ((float)atan2(y, x))
#define expf(x) ((float)exp(x))
#define logf(x) ((float)log(x))
#define powf(x, y) ((float)pow(x, y))

#include "net.h"

static const long double pi = 3.14159265358979323846264338327950288L;

static double real_of(u64 bits)
{
	double x;

	memcpy(&x, &bits, sizeof x);
	return x;
}

static u64 bits_of(double x)
{
	u64 bits;

	memcpy(&bits, &x, sizeof bits);
	return bits;
}

static long double rounded(long double x, u16 how)
{
	u16 old, new;

	__asm__("fnstcw %0" : "=m"(old));
	new = (old & ~0xC00) | how;
	__asm__("fldcw %1; frndint; fldcw %2" : "+t"(x) : "m"(new), "m"(old));
	return x;
}

static long double log_of(long double x, long double by)
{
	__asm__("fyl2x" : "+t"(x) : "u"(by) : "st(1)");
	return x;
}

static long double scaled(long double x, long double by)
{
	__asm__("fscale" : "+t"(x) : "u"(by));
	return x;
}

static long double two_to(long double x)
{
	long double whole;

	if (x != x || x > 20000 || x < -20000)
		return x != x ? x : x > 0 ? (long double)__builtin_inf() : 0;
	whole = rounded(x, 0);
	x -= whole;
	__asm__("f2xm1" : "+t"(x));
	return scaled(x + 1, whole);
}

static long double log2_of(long double x)
{
	return log_of(x, 1);
}

static long double angle(long double y, long double x)
{
	__asm__("fpatan" : "+t"(x) : "u"(y) : "st(1)");
	return x;
}

static long double root(long double x)
{
	__asm__("fsqrt" : "+t"(x));
	return x;
}

static long double reduced(long double x, long double by)
{
	u16 state;

	do
		__asm__("fprem; fnstsw %1" : "+t"(x), "=a"(state) : "u"(by));
	while (state & 0x400);
	return x;
}

static long double sine(long double x)
{
	x = reduced(x, 2 * pi);
	__asm__("fsin" : "+t"(x));
	return x;
}

static long double cosine(long double x)
{
	x = reduced(x, 2 * pi);
	__asm__("fcos" : "+t"(x));
	return x;
}

static long double exponent(long double x)
{
	const long double log2_e = 1.44269504088896340735992468100189214L;

	return two_to(x * log2_e);
}

u64 sqrt(u64 x)
{
	return bits_of(root(real_of(x)));
}

u64 fabs(u64 x)
{
	return x & ~(1ul << 63);
}

u64 floor(u64 x)
{
	return bits_of(rounded(real_of(x), 0x400));
}

u64 ceil(u64 x)
{
	return bits_of(rounded(real_of(x), 0x800));
}

u64 trunc(u64 x)
{
	return bits_of(rounded(real_of(x), 0xC00));
}

u64 rint(u64 x)
{
	return bits_of(rounded(real_of(x), 0));
}

u64 round(u64 bits)
{
	long double x = real_of(bits), whole = rounded(x, 0xC00), left = x - whole;

	return bits_of(left >= 0.5 ? whole + 1 : left <= -0.5 ? whole - 1 : whole) | (bits & 1ul << 63);
}

u64 fmod(u64 x, u64 y)
{
	return bits_of(reduced(real_of(x), real_of(y)));
}

u64 sin(u64 x)
{
	return bits_of(sine(real_of(x)));
}

u64 cos(u64 x)
{
	return bits_of(cosine(real_of(x)));
}

u64 tan(u64 x)
{
	return bits_of(sine(real_of(x)) / cosine(real_of(x)));
}

u64 atan2(u64 y, u64 x)
{
	return bits_of(angle(real_of(y), real_of(x)));
}

u64 atan(u64 x)
{
	return bits_of(angle(real_of(x), 1));
}

u64 asin(u64 bits)
{
	long double x = real_of(bits);

	return bits_of(angle(x, root((1 - x) * (1 + x))));
}

u64 acos(u64 bits)
{
	long double x = real_of(bits);

	return bits_of(angle(root((1 - x) * (1 + x)), x));
}

u64 exp(u64 x)
{
	return bits_of(exponent(real_of(x)));
}

u64 exp2(u64 x)
{
	return bits_of(two_to(real_of(x)));
}

u64 log2(u64 x)
{
	return bits_of(log2_of(real_of(x)));
}

u64 log(u64 x)
{
	return bits_of(log_of(real_of(x), 0.693147180559945309417232121458176568L));
}

u64 log10(u64 x)
{
	return bits_of(log_of(real_of(x), 0.301029995663981195213738894724493027L));
}

u64 pow(u64 a, u64 b)
{
	double x = real_of(a), y = real_of(b);
	int whole = rounded(y, 0) == y, odd = whole && reduced(y, 2) != 0;
	long double result = 1;

	if (y == 0 || x == 1)
		return bits_of(1);
	if (x != x || y != y || (x < 0 && !whole))
		return bits_of(__builtin_nan(""));
	if (whole && y > -1024 && y < 1024) {
		long double by = x;

		for (int n = y < 0 ? -y : y; n; n >>= 1, by *= by)
			if (n & 1)
				result *= by;
		return bits_of(y < 0 ? 1 / result : result);
	}
	if (x == 0)
		return bits_of(y < 0 ? __builtin_inf() : 0);
	result = two_to(y * log2_of(x < 0 ? -x : x));
	return bits_of(x < 0 && odd ? -result : result);
}

u64 sinh(u64 bits)
{
	long double x = real_of(bits), up = exponent(x);

	if (x < 0.01 && x > -0.01)
		return bits_of(x + x * x * x / 6 + x * x * x * x * x / 120);
	return bits_of((up - 1 / up) / 2);
}

u64 cosh(u64 bits)
{
	long double up = exponent(real_of(bits));

	return bits_of((up + 1 / up) / 2);
}

u64 tanh(u64 bits)
{
	long double x = real_of(bits), up;

	if (x > 100 || x < -100)
		return bits_of(x < 0 ? -1 : 1);
	if (x < 0.01 && x > -0.01)
		return bits_of(x - x * x * x / 3 + 2 * x * x * x * x * x / 15);
	up = exponent(2 * x);
	return bits_of((up - 1) / (up + 1));
}

u64 cbrt(u64 bits)
{
	long double x = real_of(bits), y = x < 0 ? -x : x;

	return x == 0 ? bits : bits_of(x < 0 ? -two_to(log2_of(y) / 3) : two_to(log2_of(y) / 3));
}

u64 hypot(u64 x, u64 y)
{
	long double a = real_of(x), b = real_of(y);

	return bits_of(root(a * a + b * b));
}

u64 ldexp(u64 x, int n)
{
	return bits_of(scaled(real_of(x), n));
}

u64 frexp(u64 bits, int *n)
{
	double x = real_of(bits);
	int power = bits >> 52 & 2047;

	*n = 0;
	if (x == 0 || power == 2047)
		return bits;
	if (!power) {
		bits = frexp(bits_of(x * 18014398509481984.0), n);
		*n -= 54;
		return bits;
	}
	*n = power - 1022;
	return (bits & ~(2047ul << 52)) | 1022ul << 52;
}

u64 modf(u64 bits, u64 *whole)
{
	*whole = trunc(bits);
	return bits_of(real_of(bits) - real_of(*whole));
}

u64 fmin(u64 x, u64 y)
{
	return real_of(x) < real_of(y) || real_of(y) != real_of(y) ? x : y;
}

u64 fmax(u64 x, u64 y)
{
	return real_of(x) > real_of(y) || real_of(y) != real_of(y) ? x : y;
}

__asm__(
	".globl setjmp, longjmp\n"
	"setjmp:\n"
	"	mov %rbx, (%rdi)\n"
	"	mov %rbp, 8(%rdi)\n"
	"	mov %r12, 16(%rdi)\n"
	"	mov %r13, 24(%rdi)\n"
	"	mov %r14, 32(%rdi)\n"
	"	mov %r15, 40(%rdi)\n"
	"	lea 8(%rsp), %rax\n"
	"	mov %rax, 48(%rdi)\n"
	"	mov (%rsp), %rax\n"
	"	mov %rax, 56(%rdi)\n"
	"	xor %eax, %eax\n"
	"	ret\n"
	"longjmp:\n"
	"	mov %esi, %eax\n"
	"	cmp $1, %eax\n"
	"	adc $0, %eax\n"
	"	mov (%rdi), %rbx\n"
	"	mov 8(%rdi), %rbp\n"
	"	mov 16(%rdi), %r12\n"
	"	mov 24(%rdi), %r13\n"
	"	mov 32(%rdi), %r14\n"
	"	mov 40(%rdi), %r15\n"
	"	mov 48(%rdi), %rsp\n"
	"	jmp *56(%rdi)\n"
);

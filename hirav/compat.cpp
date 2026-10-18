// compat.cpp -- the C and C++ library Frodo's core calls, for Hira-V (Hira-V;
// not part of Frodo).
//
// The core is hosted C++20, compiled against newlib's and libstdc++'s HEADERS,
// with neither library linked: their code addresses its data absolutely, which
// a program the loader moves cannot have (hvlink refuses it; QuickNES found the
// same with libgcc). std::string, std::vector and std::unique_ptr are header
// templates and need only what is here and in libu (the heap, mem*, operator
// new/delete, __cxa_pure_virtual). The rest of the core's library use was
// changed where it was made (std::format, std::regex, std::filesystem: marked
// Hira-V: in frodo/). What is left:
//
//   - stdio: FILE over Hira-V's files (hirav/sys.cpp). A file is read whole into
//     the heap at fopen and written back whole at fclose if it changed -- disk
//     images (170-350 KiB) and archives are what is opened, and they are read
//     a byte (getc) or a sector at a time; tmpfile() is a heap file only.
//     snprintf (the subset the core's formats use) and fscanf (the Lynx
//     directory's %d, %c and whitespace).
//   - <string.h>/<ctype.h>/rand: the few not in libu.
//   - <math.h>/<complex.h>: what the SID's filter design calls (double): cos,
//     tan, sincos, atan2, sqrt, and complex abs, sqrt, * and /. Run when the
//     filter's registers change, not per sample.
//   - __clzsi2/__clzdi2 (libgcc's read a table absolutely), the std::__throw_*
//     the containers name (there are no exceptions: a report and exit), and
//     std::basic_string<char>'s out-of-line members (instantiated here; the
//     library's copy is not linked).
//
// Built with -fno-builtin, so these loops stay loops rather than becoming calls
// to themselves.
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <complex.h>
#include <string>
#include "hirav_fs.h"

extern "C" {
int hirav_sys_open(const char * path, unsigned flags);
int hirav_sys_read(int fd, void * buf, unsigned n);
int hirav_sys_write(int fd, const void * buf, unsigned n);
long long hirav_sys_lseek(int fd, long long off, unsigned whence);
int hirav_sys_close(int fd);
int hirav_sys_unlink(const char * path);
int hirav_sys_kind(const char * path);
[[noreturn]] void hirav_sys_exit(int code);
extern const unsigned hirav_sys_rdonly, hirav_sys_wronly, hirav_sys_rdwr, hirav_sys_creat, hirav_sys_trunc;
}

// The frontend's console (frodo.cpp sets it): where the core's few messages go.
void (*hirav_compat_log)(const char *) = nullptr;

[[noreturn]] static void fatal(const char * what)
{
	if (hirav_compat_log) hirav_compat_log(what);
	hirav_sys_exit(1);
}


/*
 *  stdio
 */

namespace {

struct HFile {
	char * path;		// null: a tmpfile, never written out
	uint8_t * data;
	size_t size, cap, pos;
	bool writable, dirty, eof;
};

bool grow(HFile * f, size_t need)
{
	if (need <= f->cap) return true;
	size_t cap = f->cap ? f->cap : 4096;
	while (cap < need) cap *= 2;
	uint8_t * d = static_cast<uint8_t *>(realloc(f->data, cap));
	if (!d) return false;
	f->data = d;
	f->cap = cap;
	return true;
}

HFile * hf(FILE * f) { return reinterpret_cast<HFile *>(f); }

}  // namespace

extern "C" {

FILE * fopen(const char * path, const char * mode)
{
	const bool read = mode[0] == 'r', write = mode[0] == 'w', append = mode[0] == 'a';
	const bool plus = strchr(mode, '+') != nullptr;
	if (!read && !write && !append) return nullptr;
	HFile * f = static_cast<HFile *>(calloc(1, sizeof(HFile)));
	if (!f) return nullptr;
	f->writable = write || append || plus;
	if (read || append) {
		const int fd = hirav_sys_open(path, hirav_sys_rdonly);
		if (fd < 0 && read) { free(f); return nullptr; }
		if (fd >= 0) {
			const long long n = hirav_sys_lseek(fd, 0, 2);
			if (n < 0 || n > (16 << 20) || hirav_sys_lseek(fd, 0, 0) != 0 || !grow(f, size_t(n) + 1) ||
			    hirav_sys_read(fd, f->data, unsigned(n)) != int(n)) {
				hirav_sys_close(fd);
				free(f->data); free(f);
				return nullptr;
			}
			f->size = size_t(n);
			hirav_sys_close(fd);
		}
	}
	if (append) f->pos = f->size;
	if (write) f->dirty = true;		// "w" makes the file, even an empty one
	if (f->writable) {
		f->path = static_cast<char *>(malloc(strlen(path) + 1));
		if (!f->path) { free(f->data); free(f); return nullptr; }
		strcpy(f->path, path);
	}
	return reinterpret_cast<FILE *>(f);
}

FILE * tmpfile(void)
{
	HFile * f = static_cast<HFile *>(calloc(1, sizeof(HFile)));
	if (f) f->writable = true;
	return reinterpret_cast<FILE *>(f);
}

int fflush(FILE *) { return 0; }

int fclose(FILE * file)
{
	HFile * f = hf(file);
	int r = 0;
	if (f->path && f->dirty) {
		const int fd = hirav_sys_open(f->path, hirav_sys_wronly | hirav_sys_creat | hirav_sys_trunc);
		if (fd < 0 || hirav_sys_write(fd, f->data, unsigned(f->size)) != int(f->size)) r = EOF;
		if (fd >= 0) hirav_sys_close(fd);
	}
	free(f->path);
	free(f->data);
	free(f);
	return r;
}

size_t fread(void * buf, size_t size, size_t n, FILE * file)
{
	HFile * f = hf(file);
	if (!size || !n) return 0;
	size_t avail = f->pos < f->size ? f->size - f->pos : 0;
	size_t whole = avail / size;
	if (whole < n) { n = whole; f->eof = true; }
	memcpy(buf, f->data + f->pos, n * size);
	f->pos += n * size;
	return n;
}

size_t fwrite(const void * buf, size_t size, size_t n, FILE * file)
{
	HFile * f = hf(file);
	if (!f->writable || !size || !n) return 0;
	const size_t bytes = size * n, end = f->pos + bytes;
	if (!grow(f, end)) return 0;
	if (f->pos > f->size) memset(f->data + f->size, 0, f->pos - f->size);
	memcpy(f->data + f->pos, buf, bytes);
	f->pos = end;
	if (end > f->size) f->size = end;
	f->dirty = true;
	return n;
}

int fseek(FILE * file, long off, int whence)
{
	HFile * f = hf(file);
	long base = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? long(f->pos) : long(f->size);
	if (base + off < 0) return -1;
	f->pos = size_t(base + off);
	f->eof = false;
	return 0;
}

long ftell(FILE * file) { return long(hf(file)->pos); }
void rewind(FILE * file) { hf(file)->pos = 0; hf(file)->eof = false; }
int feof(FILE * file) { return hf(file)->eof; }
int ferror(FILE *) { return 0; }

int fgetc(FILE * file)
{
	HFile * f = hf(file);
	if (f->pos >= f->size) { f->eof = true; return EOF; }
	return f->data[f->pos++];
}
int getc(FILE * file) { return fgetc(file); }

int ungetc(int c, FILE * file)
{
	HFile * f = hf(file);
	if (c == EOF || f->pos == 0) return EOF;
	f->data[--f->pos] = uint8_t(c);
	f->eof = false;
	return c;
}

int fputc(int c, FILE * file)
{
	const uint8_t b = uint8_t(c);
	return fwrite(&b, 1, 1, file) == 1 ? b : EOF;
}
int putc(int c, FILE * file) { return fputc(c, file); }

// The core's formats: %d %i %u %x %X %c %s %p %%, with '-', '0' and a width,
// a precision for %s, and the l/ll/z length modifiers.
int vsnprintf(char * out, size_t cap, const char * fmt, va_list ap)
{
	size_t n = 0;
	auto put = [&](char c) { if (n + 1 < cap) out[n] = c; ++n; };
	for (; *fmt; ++fmt) {
		if (*fmt != '%') { put(*fmt); continue; }
		++fmt;
		bool left = false, zero = false;
		for (;; ++fmt) {
			if (*fmt == '-') left = true;
			else if (*fmt == '0') zero = true;
			else break;
		}
		int width = 0, prec = -1;
		while (isdigit((unsigned char)*fmt)) width = width * 10 + (*fmt++ - '0');
		if (*fmt == '.') { prec = 0; ++fmt; while (isdigit((unsigned char)*fmt)) prec = prec * 10 + (*fmt++ - '0'); }
		int lng = 0;
		while (*fmt == 'l' || *fmt == 'z' || *fmt == 'h') { if (*fmt != 'h') ++lng; ++fmt; }
		char tmp[24];
		const char * s = tmp;
		size_t len = 0;
		char conv = *fmt;
		if (conv == '%') { put('%'); continue; }
		if (conv == 'c') { tmp[0] = char(va_arg(ap, int)); len = 1; }
		else if (conv == 's') { s = va_arg(ap, const char *); if (!s) s = "(null)"; len = strlen(s); if (prec >= 0 && size_t(prec) < len) len = size_t(prec); }
		else if (conv == 'd' || conv == 'i' || conv == 'u' || conv == 'x' || conv == 'X' || conv == 'p') {
			unsigned long long v;
			bool neg = false;
			if (conv == 'p') { v = uintptr_t(va_arg(ap, void *)); }
			else if (conv == 'd' || conv == 'i') {
				long long x = lng >= 2 ? va_arg(ap, long long) : lng ? va_arg(ap, long) : va_arg(ap, int);
				neg = x < 0; v = neg ? 0ull - (unsigned long long)x : (unsigned long long)x;
			} else {
				v = lng >= 2 ? va_arg(ap, unsigned long long) : lng ? va_arg(ap, unsigned long) : va_arg(ap, unsigned);
			}
			const unsigned base = (conv == 'x' || conv == 'X' || conv == 'p') ? 16 : 10;
			const char * digits = conv == 'X' ? "0123456789ABCDEF" : "0123456789abcdef";
			char rev[24]; size_t k = 0;
			do { rev[k++] = digits[v % base]; v /= base; } while (v);
			if (neg) tmp[len++] = '-';
			if (zero && !left) while (len + k < size_t(width)) tmp[len++] = '0';
			while (k) tmp[len++] = rev[--k];
		} else { put('%'); if (conv) put(conv); else break; continue; }
		if (!left) for (size_t i = len; i < size_t(width); ++i) put(' ');
		for (size_t i = 0; i < len; ++i) put(s[i]);
		if (left) for (size_t i = len; i < size_t(width); ++i) put(' ');
	}
	if (cap) out[n < cap ? n : cap - 1] = 0;
	return int(n);
}

int snprintf(char * out, size_t cap, const char * fmt, ...)
{
	va_list ap; va_start(ap, fmt);
	const int n = vsnprintf(out, cap, fmt, ap);
	va_end(ap);
	return n;
}

int sprintf(char * out, const char * fmt, ...)
{
	va_list ap; va_start(ap, fmt);
	const int n = vsnprintf(out, size_t(-1) / 2, fmt, ap);
	va_end(ap);
	return n;
}

// The core's messages, to the frontend's console.
int fprintf(FILE *, const char * fmt, ...)
{
	char buf[256];
	va_list ap; va_start(ap, fmt);
	const int n = vsnprintf(buf, sizeof buf, fmt, ap);
	va_end(ap);
	size_t len = strlen(buf);
	while (len && buf[len - 1] == '\n') buf[--len] = 0;
	if (hirav_compat_log && len) hirav_compat_log(buf);
	return n;
}
int printf(const char * fmt, ...)
{
	char buf[256];
	va_list ap; va_start(ap, fmt);
	const int n = vsnprintf(buf, sizeof buf, fmt, ap);
	va_end(ap);
	if (hirav_compat_log) hirav_compat_log(buf);
	return n;
}
int puts(const char * s) { if (hirav_compat_log) hirav_compat_log(s); return 0; }
int fputs(const char * s, FILE *) { return puts(s); }

// scanf's rules for what the Lynx reader asks: whitespace in the format skips
// any whitespace (CR is whitespace); %d skips whitespace and reads a decimal;
// %c reads the next character as it is; anything else must match.
int fscanf(FILE * file, const char * fmt, ...)
{
	va_list ap; va_start(ap, fmt);
	int got = 0;
	for (; *fmt; ++fmt) {
		if (isspace((unsigned char)*fmt)) {
			int c;
			while ((c = fgetc(file)) != EOF && isspace(c)) { }
			if (c != EOF) ungetc(c, file);
			continue;
		}
		if (*fmt == '%' && fmt[1] == 'd') {
			++fmt;
			int c;
			while ((c = fgetc(file)) != EOF && isspace(c)) { }
			bool neg = false;
			if (c == '-' || c == '+') { neg = c == '-'; c = fgetc(file); }
			if (c == EOF || !isdigit(c)) { if (c != EOF) ungetc(c, file); break; }
			int v = 0;
			while (c != EOF && isdigit(c)) { v = v * 10 + (c - '0'); c = fgetc(file); }
			if (c != EOF) ungetc(c, file);
			*va_arg(ap, int *) = neg ? -v : v;
			++got;
			continue;
		}
		if (*fmt == '%' && fmt[1] == 'c') {
			++fmt;
			const int c = fgetc(file);
			if (c == EOF) break;
			*va_arg(ap, char *) = char(c);
			++got;
			continue;
		}
		const int c = fgetc(file);
		if (c != (unsigned char)*fmt) { if (c != EOF) ungetc(c, file); break; }
	}
	va_end(ap);
	return got;
}


/*
 *  <string.h>, <ctype.h>, rand
 */

size_t strlen(const char * s) { const char * p = s; while (*p) ++p; return size_t(p - s); }
char * strcpy(char * d, const char * s) { char * r = d; while ((*d++ = *s++)) { } return r; }
char * strncpy(char * d, const char * s, size_t n)
{
	size_t i = 0;
	for (; i < n && s[i]; ++i) d[i] = s[i];
	for (; i < n; ++i) d[i] = 0;
	return d;
}
int strcmp(const char * a, const char * b)
{
	while (*a && *a == *b) { ++a; ++b; }
	return (unsigned char)*a - (unsigned char)*b;
}
int strncmp(const char * a, const char * b, size_t n)
{
	for (; n; --n, ++a, ++b) {
		if (*a != *b || !*a) return (unsigned char)*a - (unsigned char)*b;
	}
	return 0;
}
char * strchr(const char * s, int c)
{
	for (;; ++s) {
		if (*s == char(c)) return const_cast<char *>(s);
		if (!*s) return nullptr;
	}
}
char * strrchr(const char * s, int c)
{
	const char * r = nullptr;
	for (;; ++s) {
		if (*s == char(c)) r = s;
		if (!*s) return const_cast<char *>(r);
	}
}

int isspace(int c) { return c == ' ' || (c >= '\t' && c <= '\r'); }
int isdigit(int c) { return c >= '0' && c <= '9'; }
int isalpha(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
int isalnum(int c) { return isalpha(c) || isdigit(c); }
int isprint(int c) { return c >= 0x20 && c < 0x7f; }
int toupper(int c) { return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c; }
int tolower(int c) { return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c; }

static uint32_t s_rand = 1;
int rand(void) { s_rand = s_rand * 1103515245u + 12345u; return int((s_rand >> 16) & 0x7fff); }
void srand(unsigned seed) { s_rand = seed; }

void abort(void) { fatal("frodo: abort()"); }


/*
 *  <math.h>, <complex.h> (double)
 */

static const double kPi = 3.14159265358979323846, kHalfPi = 1.57079632679489661923, kQuarterPi = 0.78539816339744830962;

double sqrt(double x) { return __builtin_sqrt(x); }		// fsqrt.d (-fno-math-errno)
double fabs(double x) { return x < 0 ? -x : x; }

// sin and cos of x in [-pi/4, pi/4]: Taylor series to x^17 and x^16 (error
// below 1e-16 there).
static double sin_r(double x)
{
	const double x2 = x * x;
	double t = x, s = x;
	for (int k = 1; k <= 8; ++k) { t *= -x2 / ((2 * k) * (2 * k + 1)); s += t; }
	return s;
}
static double cos_r(double x)
{
	const double x2 = x * x;
	double t = 1, s = 1;
	for (int k = 1; k <= 8; ++k) { t *= -x2 / ((2 * k - 1) * (2 * k)); s += t; }
	return s;
}

void sincos(double x, double * sp, double * cp)
{
	// x = q * pi/2 + r, |r| <= pi/4: q rounded to nearest by adding and taking
	// away 1.5 * 2^52 (no floor, no libgcc conversion; |x| is far below 2^31
	// times pi/2 here -- filter frequencies)
	const double magic = 6755399441055744.0;
	const double q = (x / kHalfPi + magic) - magic;
	const double r = (x - q * 1.57079632679489655800) - q * 6.12323399573676603587e-17;
	const double s = sin_r(r), c = cos_r(r);
	switch (int32_t(q) & 3) {
		case 0: *sp = s;  *cp = c;  break;
		case 1: *sp = c;  *cp = -s; break;
		case 2: *sp = -s; *cp = -c; break;
		default: *sp = -c; *cp = s; break;
	}
}
double sin(double x) { double s, c; sincos(x, &s, &c); return s; }
double cos(double x) { double s, c; sincos(x, &s, &c); return c; }
double tan(double x) { double s, c; sincos(x, &s, &c); return s / c; }

// atan of x in [0, 1]: atan(x) = 2 atan(x / (1 + sqrt(1 + x^2))) brings it to
// [0, tan(pi/8)], where the series converges fast.
static double atan_r(double x)
{
	const double y = x / (1.0 + sqrt(1.0 + x * x));		// <= 0.4143
	const double y2 = y * y;
	double t = y, s = y;
	for (int k = 1; k <= 20; ++k) { t *= -y2; s += t / (2 * k + 1); }
	return 2 * s;
}
double atan(double x)
{
	if (x < 0) return -atan(-x);
	if (x > 1) return kHalfPi - atan_r(1.0 / x);
	return atan_r(x);
}
double atan2(double y, double x)
{
	if (x == 0) return y > 0 ? kHalfPi : y < 0 ? -kHalfPi : 0;
	const double a = atan(y / x);
	if (x > 0) return a;
	return y >= 0 ? a + kPi : a - kPi;
}

double hypot(double x, double y)
{
	x = fabs(x); y = fabs(y);
	if (x < y) { const double t = x; x = y; y = t; }
	if (x == 0) return 0;
	const double r = y / x;
	return x * sqrt(1 + r * r);
}

double cabs(double _Complex z) { return hypot(__real__ z, __imag__ z); }
double carg(double _Complex z) { return atan2(__imag__ z, __real__ z); }

double _Complex csqrt(double _Complex z)
{
	const double a = __real__ z, b = __imag__ z;
	double _Complex r;
	if (a == 0 && b == 0) { __real__ r = 0; __imag__ r = b; return r; }
	const double m = hypot(a, b);
	const double t = sqrt((m + fabs(a)) / 2);
	if (a >= 0) { __real__ r = t; __imag__ r = b / (2 * t); }
	else { __real__ r = fabs(b) / (2 * t); __imag__ r = b < 0 ? -t : t; }
	return r;
}

// The multiplication and division GCC calls for complex double (libgcc's
// handle infinities and NaNs specially; the filter design has neither).
double _Complex __muldc3(double a, double b, double c, double d)
{
	double _Complex r;
	__real__ r = a * c - b * d;
	__imag__ r = a * d + b * c;
	return r;
}
double _Complex __divdc3(double a, double b, double c, double d)
{
	double _Complex r;
	if (fabs(c) >= fabs(d)) {
		const double q = d / c, den = c + d * q;
		__real__ r = (a + b * q) / den;
		__imag__ r = (b - a * q) / den;
	} else {
		const double q = c / d, den = c * q + d;
		__real__ r = (a * q + b) / den;
		__imag__ r = (b * q - a) / den;
	}
	return r;
}


/*
 *  libgcc's count-leading-zeros (its version reads __clz_tab absolutely)
 */

int __clzsi2(unsigned x)
{
	if (!x) return 32;
	int n = 0;
	if (!(x & 0xffff0000u)) { n += 16; x <<= 16; }
	if (!(x & 0xff000000u)) { n += 8; x <<= 8; }
	if (!(x & 0xf0000000u)) { n += 4; x <<= 4; }
	if (!(x & 0xc0000000u)) { n += 2; x <<= 2; }
	if (!(x & 0x80000000u)) { n += 1; }
	return n;
}
int __clzdi2(unsigned long long x)
{
	return (x >> 32) ? __clzsi2(unsigned(x >> 32)) : 32 + __clzsi2(unsigned(x));
}

// 64-bit division (libgcc's reads __clz_tab too): shift and subtract, the
// hardware's 32-bit divide when both fit.
unsigned long long __udivdi3(unsigned long long n, unsigned long long d)
{
	if (!d) return ~0ull;
	if (!(n >> 32) && !(d >> 32)) return unsigned(n) / unsigned(d);
	unsigned long long q = 0, r = 0;
	for (int i = 63; i >= 0; --i) {
		r = (r << 1) | ((n >> i) & 1u);
		if (r >= d) { r -= d; q |= 1ull << i; }
	}
	return q;
}
unsigned long long __umoddi3(unsigned long long n, unsigned long long d) { return n - __udivdi3(n, d) * d; }
long long __divdi3(long long n, long long d)
{
	const bool neg = (n < 0) != (d < 0);
	const unsigned long long q = __udivdi3(n < 0 ? 0ull - (unsigned long long)n : (unsigned long long)n,
	                                       d < 0 ? 0ull - (unsigned long long)d : (unsigned long long)d);
	return neg ? -(long long)q : (long long)q;
}
long long __moddi3(long long n, long long d) { return n - __divdi3(n, d) * d; }

}  // extern "C"


/*
 *  The C++ library's few out-of-line pieces
 */

namespace std {
[[noreturn]] void __throw_bad_alloc() { fatal("frodo: out of memory"); }
[[noreturn]] void __throw_length_error(const char * s) { fatal(s); }
[[noreturn]] void __throw_logic_error(const char * s) { fatal(s); }
[[noreturn]] void __throw_out_of_range(const char * s) { fatal(s); }
[[noreturn]] void __throw_out_of_range_fmt(const char * s, ...) { fatal(s); }
[[noreturn]] void __throw_invalid_argument(const char * s) { fatal(s); }
[[noreturn]] void __throw_bad_function_call() { fatal("frodo: bad function call"); }
}

// std::string's members the headers leave to the library (extern template).
template class std::basic_string<char>;


/*
 *  hirav_fs: the std::filesystem calls the core makes
 */

namespace hirav_fs {
bool is_directory(const std::string & path) { return !path.empty() && hirav_sys_kind(path.c_str()) == 1; }
bool is_regular_file(const std::string & path) { return !path.empty() && hirav_sys_kind(path.c_str()) == 0; }
bool remove(const std::string & path) { return hirav_sys_unlink(path.c_str()) >= 0; }
}

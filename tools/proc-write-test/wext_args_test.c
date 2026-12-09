// SPDX-License-Identifier: GPL-2.0
/*
 * Test of the parse of a private command by name ("dbg 0 1"), cut out of
 * _rtw_ioctl_wext_private() (os_dep/linux/ioctl_linux.c) whole: the command
 * name split off the caller's string, and the set arguments parsed into the
 * block the handler gets.
 *
 * The caller's string is a heap block of exactly the length it states, and
 * the argument block one of RTW_WEXT_PRIV_BUF_SIZE bytes, so that ASan ends
 * the run on a byte read past the one or written past the other. A command
 * takes as many numbers as it declares and no more than the block holds;
 * one more, or a token that is not a number, refuses it.
 *
 * The get side, cut out the same way: the arguments the handler returned
 * are printed only when their count is no more than the command declares
 * and they lie inside the block they were written to, and the reply goes
 * back only when it fits in the length the caller states; anything else is
 * refused with -E2BIG and nothing is copied.
 */
#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int32_t s32;
typedef int32_t __s32;
typedef uint16_t __u16;
typedef uint32_t __u32;

/* include/uapi/linux/wireless.h */
#define IW_PRIV_TYPE_MASK	0x7000
#define IW_PRIV_TYPE_NONE	0x0000
#define IW_PRIV_TYPE_BYTE	0x1000
#define IW_PRIV_TYPE_CHAR	0x2000
#define IW_PRIV_TYPE_INT	0x4000
#define IW_PRIV_SIZE_FIXED	0x0800
#define IW_PRIV_SIZE_MASK	0x07FF
#define IFNAMSIZ		16
struct iw_point {
	void *pointer;
	__u16 length;
	__u16 flags;
};
union iwreq_data {
	char name[IFNAMSIZ];
	struct iw_point data;
	__u32 mode;
};
struct iw_priv_args {
	__u32 cmd;
	__u16 set_args;
	__u16 get_args;
	char name[16];
};
struct iw_freq {
	int32_t m;
	int16_t e;
	uint8_t i;
	uint8_t flags;
};
struct sockaddr {
	unsigned short sa_family;
	char sa_data[14];
};

/* the caller's buffer: a heap block of the length the caller states */
static unsigned long copy_to_user(void *to, const void *from, unsigned long n)
{
	memcpy(to, from, n);
	return 0;
}

/* the driver's prints: each reads its arguments as the kernel's would */
static char logbuf[1 << 17];
static void rtw_log(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(logbuf, sizeof(logbuf), fmt, ap);
	va_end(ap);
}
#define RTW_DBG(...)		rtw_log(__VA_ARGS__)
#define RTW_INFO(...)		rtw_log(__VA_ARGS__)
#define _rtw_memcpy(d, s, n)	memcpy(d, s, n)

static void *rtw_zmalloc(u32 n)
{
	return calloc(1, n);
}

static void rtw_mfree(void *p, u32 n)
{
	(void)n;
	free(p);
}

/* lib/kstrtox.c: base 0, the whole string, a trailing newline allowed */
static int __attribute__((unused)) kstrtoint(const char *s, unsigned int base, int *res)
{
	char *end;
	long v;

	if (*s == '\0' || *s == ' ' || *s == '\t')
		return -EINVAL;
	errno = 0;
	v = strtol(s, &end, (int)base);
	if (end == s || (*end != '\0' && !(end[0] == '\n' && end[1] == '\0')))
		return -EINVAL;
	if (errno == ERANGE || v < INT_MIN || v > INT_MAX)
		return -ERANGE;
	*res = (int)v;
	return 0;
}

#pragma GCC diagnostic ignored "-Wpointer-sign"
/* the reply prints each number with sprintf() into a 20-byte buffer */
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#include "wext_args_extract.h"

#ifndef RTW_WEXT_PRIV_BUF_SIZE
/* the block the parse writes, as the source before the bound sized it */
#define RTW_WEXT_PRIV_BUF_SIZE	4096
#endif

static int checks;

static void fail(const char *what, const char *detail)
{
	printf("FAIL %s: %s\n", what, detail);
	exit(1);
}

struct result {
	int err;
	u32 length;		/* wdata.data.length: the count the handler is told */
	u32 buffer_len;		/* the bytes of the block that hold arguments */
	int fixed;		/* a fixed count: the arguments go in the request, length is not set */
	s32 user[2];		/* what the caller's buffer holds after the call */
	s32 ints[8];
	u8 bytes[8];
};

/* the caller's string s, of length len (its terminator, if any, included) */
static struct result run_len(const char *s, u32 len, u16 set_args)
{
	struct iw_priv_args args = { .cmd = 0, .set_args = set_args };
	u8 *input = malloc(len);
	u8 *user = malloc(len);
	u8 *buffer = calloc(1, RTW_WEXT_PRIV_BUF_SIZE);
	union iwreq_data out;
	struct result r;

	memset(&r, 0, sizeof(r));
	memset(&out, 0, sizeof(out));
	memcpy(input, s, len);
	memcpy(user, s, len);
	r.fixed = !!(set_args & IW_PRIV_SIZE_FIXED);
	r.err = wext_set_args(input, len, &args, user, buffer, &out, &r.buffer_len);
	memcpy(r.user, user, len < sizeof(r.user) ? len : sizeof(r.user));
	if (!r.err) {
		r.length = out.data.length;
		memcpy(r.ints, buffer, sizeof(r.ints));
		memcpy(r.bytes, buffer, sizeof(r.bytes));
	}
	free(buffer);
	free(user);
	free(input);
	return r;
}

static struct result run(const char *s, u16 set_args)
{
	return run_len(s, (u32)strlen(s) + 1, set_args);
}

/* "<name>" and n copies of " <num>", as a string of its exact length */
static char *numbers(const char *name, u32 n, const char *num)
{
	size_t l = strlen(name), k = strlen(num), i;
	char *s = malloc(l + n * (k + 1) + 1), *p = s;

	memcpy(p, name, l);
	p += l;
	for (i = 0; i < n; i++) {
		*p++ = ' ';
		memcpy(p, num, k);
		p += k;
	}
	*p = '\0';
	return s;
}

static void expect_ok(const char *what, struct result r, u32 count, u32 elem)
{
	char d[64];

	snprintf(d, sizeof(d), "err %d, length %u, bytes %u (want %u, %u)", r.err, r.length, r.buffer_len, count, count * elem);
	if (r.err || (!r.fixed && r.length != count) || r.buffer_len != count * elem)
		fail(what, d);
	checks++;
}

static void expect_err(const char *what, struct result r, int err)
{
	char d[48];

	snprintf(d, sizeof(d), "err %d, want %d", r.err, err);
	if (r.err != err)
		fail(what, d);
	checks++;
}

#define INT_ARGS(n)	(IW_PRIV_TYPE_INT | IW_PRIV_SIZE_FIXED | (n))
#define INT_UPTO(n)	(IW_PRIV_TYPE_INT | (n))
#define BYTE_UPTO(n)	(IW_PRIV_TYPE_BYTE | (n))

/*
 * The get side: the handler wrote ret_len arguments of the type in get_args
 * into the block it was handed (the request itself when extra_size is 0,
 * else the argument block), each byte of them fill. The block is a heap
 * block of exactly its size, and the caller's buffer one of exactly the
 * input_len bytes the caller states, holding 'u'. Returns the error; the
 * reply the caller's buffer holds is left in got, its stated length in
 * got_len.
 */
static char got[RTW_WEXT_PRIV_BUF_SIZE + 1];
static u32 got_len;

static int run_get(u16 get_args, u32 extra_size, u16 ret_len, u8 fill, u32 input_len)
{
	struct iw_priv_args args = { .cmd = 1, .get_args = get_args };
	u32 block = extra_size ? RTW_WEXT_PRIV_BUF_SIZE : sizeof(union iwreq_data);
	u8 *extra = malloc(block), *user = malloc(input_len);
	union iwreq_data wdata, wrq;
	int err;

	if (!extra || !user)
		fail("get", "out of memory");
	memset(extra, fill, block);
	memset(user, 'u', input_len);
	memset(&wdata, 0, sizeof(wdata));
	wdata.data.length = ret_len;
	memset(&wrq, 0, sizeof(wrq));
	wrq.data.pointer = user;
	wrq.data.length = (__u16)input_len;
	err = wext_get_args(&args, wdata, extra, extra_size, input_len, &wrq);
	memset(got, 0, sizeof(got));
	memcpy(got, user, input_len < sizeof(got) - 1 ? input_len : sizeof(got) - 1);
	got_len = wrq.data.length;
	free(user);
	free(extra);
	checks++;
	return err;
}

static void expect_get(const char *what, int err, int want)
{
	char detail[64];

	if (err != want) {
		snprintf(detail, sizeof(detail), "error %d, expected %d", err, want);
		fail(what, detail);
	}
}

static int untouched(u32 n)
{
	u32 i;

	for (i = 0; i < n; i++)
		if (got[i] != 'u')
			return 0;
	return 1;
}

static void test_get(void)
{
	char want[64];

	/* a string reply inside the count the command declares and the caller's buffer */
	expect_get("a 5-byte string", run_get(IW_PRIV_TYPE_CHAR | 128, 128, 5, 'a', 32), 0);
	if (strcmp(got, "aaaaa") || got_len != 6)
		fail("a 5-byte string", "the caller's buffer does not hold the reply");

	/* more arguments than the command declares: refused, nothing copied */
	expect_get("129 bytes of a 128-byte string", run_get(IW_PRIV_TYPE_CHAR | 128, 128, 129, 'a', 200), -E2BIG);
	if (!untouched(200) || got_len != 200)
		fail("129 bytes of a 128-byte string", "the caller's buffer was written");

	/* numbers that lie past the argument block */
	expect_get("1024 numbers", run_get(IW_PRIV_TYPE_INT | IW_PRIV_SIZE_MASK, 4 * IW_PRIV_SIZE_MASK, 1024, 0, 4096), 0);
	expect_get("1025 numbers", run_get(IW_PRIV_TYPE_INT | IW_PRIV_SIZE_MASK, 4 * IW_PRIV_SIZE_MASK, 1025, 0, 4096),
		   -E2BIG);
	if (!untouched(4096))
		fail("1025 numbers", "the caller's buffer was written");

	/* bytes returned in the request itself: no more than it holds */
	expect_get("16 bytes in the request", run_get(IW_PRIV_TYPE_BYTE | 100, 0, 16, 1, 64), 0);
	if (strncmp(got, "1  1  1  ", 9))
		fail("16 bytes in the request", "the caller's buffer does not hold the reply");
	expect_get("17 bytes in the request", run_get(IW_PRIV_TYPE_BYTE | 100, 0, 17, 1, 64), -E2BIG);
	expect_get("a fixed count in the request", run_get(IW_PRIV_TYPE_BYTE | IW_PRIV_SIZE_FIXED | 4, 0, 0, 2, 64), 0);
	if (strcmp(got, "2  2  2  2  "))
		fail("a fixed count in the request", "the caller's buffer does not hold the reply");

	/* a reply longer than the caller's buffer: refused, nothing copied */
	expect_get("a reply of 41 bytes into 41", run_get(IW_PRIV_TYPE_CHAR | 128, 128, 40, 'b', 41), 0);
	memset(want, 'b', 40);
	want[40] = '\0';
	if (strcmp(got, want) || got_len != 41)
		fail("a reply of 41 bytes into 41", "the caller's buffer does not hold the reply");
	expect_get("a reply of 41 bytes into 40", run_get(IW_PRIV_TYPE_CHAR | 128, 128, 40, 'b', 40), -E2BIG);
	if (!untouched(40) || got_len != 40)
		fail("a reply of 41 bytes into 40", "the caller's buffer was written");
}

int main(void)
{
	static const u32 ints = RTW_WEXT_PRIV_BUF_SIZE / sizeof(s32);
	struct result r;
	char *s;

	/* a command that ends at its name: nothing is read past the string */
	expect_err("\"dbg\" with nothing behind", run_len("dbg", 4, INT_ARGS(2)), -EINVAL);
	r = run_len("rfw", 4, IW_PRIV_TYPE_CHAR | 64);
	if (r.err || r.length != 1 || r.buffer_len != 1)
		fail("\"rfw\" as a string with nothing behind", "not the empty string");
	checks++;

	/* the declared count of numbers, in the forms %i reads */
	r = run("dbg 1 2", INT_ARGS(2));
	expect_ok("dbg 1 2", r, 2, 4);
	if (r.ints[0] != 1 || r.ints[1] != 2)
		fail("dbg 1 2", "not the numbers given");
	r = run("rfw 0x10 -1 010", INT_ARGS(3));
	expect_ok("rfw 0x10 -1 010", r, 3, 4);
	if (r.ints[0] != 16 || r.ints[1] != -1 || r.ints[2] != 8)
		fail("rfw 0x10 -1 010", "not the numbers given");
	/* a run of spaces is one separator, and spaces at the end are none */
	r = run("dbg   1    2  ", INT_ARGS(2));
	expect_ok("dbg with runs of spaces", r, 2, 4);
	if (r.ints[0] != 1 || r.ints[1] != 2)
		fail("dbg with runs of spaces", "not the numbers given");

	/* more numbers than the command declares, or than the block holds */
	expect_err("dbg 1 2 3", run("dbg 1 2 3", INT_ARGS(2)), -E2BIG);
	s = numbers("dbg", 1100, "7");
	expect_err("dbg and 1100 numbers", run(s, INT_ARGS(2)), -E2BIG);
	free(s);
	s = numbers("x", ints, "-77");
	r = run(s, INT_UPTO(IW_PRIV_SIZE_MASK));
	expect_ok("a block of numbers", r, ints, 4);
	free(s);
	s = numbers("x", ints + 1, "7");
	expect_err("a block of numbers and one", run(s, INT_UPTO(IW_PRIV_SIZE_MASK)), -E2BIG);
	free(s);
	s = numbers("x", 32760, "1");
	expect_err("32760 numbers", run(s, INT_UPTO(IW_PRIV_SIZE_MASK)), -E2BIG);
	free(s);
	s = numbers("x", IW_PRIV_SIZE_MASK, "255");
	r = run(s, BYTE_UPTO(IW_PRIV_SIZE_MASK));
	expect_ok("the most bytes a command declares", r, IW_PRIV_SIZE_MASK, 1);
	if (r.bytes[0] != 255 || r.bytes[7] != 255)
		fail("the most bytes a command declares", "not the bytes given");
	free(s);
	s = numbers("x", IW_PRIV_SIZE_MASK + 1, "1");
	expect_err("one byte more than declared", run(s, BYTE_UPTO(IW_PRIV_SIZE_MASK)), -E2BIG);
	free(s);

	/*
	 * arguments that do not fit in the request go back to the caller's
	 * buffer, and fit in the length the caller states
	 */
	r = run("x 11 22", INT_UPTO(IW_PRIV_SIZE_MASK));
	expect_ok("x 11 22", r, 2, 4);
	if (r.user[0] != 11 || r.user[1] != 22)
		fail("x 11 22", "the caller's buffer does not hold the numbers");
	expect_err("x 1 2", run("x 1 2", INT_UPTO(IW_PRIV_SIZE_MASK)), -E2BIG);
	expect_err("x 1 2 3", run("x 1 2 3", INT_UPTO(IW_PRIV_SIZE_MASK)), -E2BIG);

	/* spaces alone are no numbers */
	s = numbers("dbg", 32000, "");
	expect_ok("dbg and 32000 spaces", run(s, INT_UPTO(2)), 0, 4);
	free(s);

	/* a token that is not a number */
	expect_err("dbg 1 x", run("dbg 1 x", INT_ARGS(2)), -EINVAL);
	expect_err("dbg 1 2x", run("dbg 1 2x", INT_ARGS(2)), -EINVAL);
	expect_err("dbg 1 0x", run("dbg 1 0x", INT_ARGS(2)), -EINVAL);
	expect_err("dbg 1 99999999999", run("dbg 1 99999999999", INT_ARGS(2)), -ERANGE);

	test_get();

	printf("wext-args-test: %d checks, 0 failures\n", checks);
	return 0;
}

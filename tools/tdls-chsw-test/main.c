// SPDX-License-Identifier: GPL-2.0
/*
 * What a channel switch request of a TDLS peer may do (see the Makefile).
 * The request handler is the driver's own text (extract.h); the channel set,
 * the HAL and the command queue are recorders (shim.h).
 *
 * What must hold:
 * - a request is stored (its channel, its side, its switch times) only when
 *   the channel set in force has that channel at the width and on the side
 *   the request names, and the set is asked about exactly what is stored;
 * - a request that is refused stores nothing and starts nothing;
 * - a request that names no side has none, whatever was stored before;
 * - a request the handler refuses for how its frame ends stores nothing
 *   either, whatever of it was whole.
 *
 * A frame is built in a block of exactly its size, so a read outside the
 * frame is a read outside the block, which the sanitizer stops. Every case
 * runs in a process of its own: a case the sanitizer stops is one failed
 * case, and the others still run.
 */
#include <sys/wait.h>
#include <unistd.h>
#include "shim.h"
#include "extract.h"

static int failed;

#define CHECK(cond, ...) do { \
	if (!(cond)) { \
		failed++; \
		printf("FAIL %s:%d: ", __func__, __LINE__); \
		printf(__VA_ARGS__); \
		printf("\n"); \
	} \
} while (0)

#define HDR_LEN	26
#define IV_LEN	8
#define BODY_AT	(HDR_LEN + IV_LEN + LLC_HEADER_SIZE + ETH_TYPE_LEN + PAYLOAD_TYPE_LEN)

/* what is stored before a frame arrives */
#define OLD_CH		11
#define OLD_SIDE	HAL_PRIME_CHNL_OFFSET_UPPER
#define OLD_TIME	111
#define OLD_TIMEOUT	222
/* the times a request with none of its own gets, in the unit the frames use */
#define DEF_TIME	(TDLS_CH_SWITCH_TIME * 1000)
#define DEF_TIMEOUT	(TDLS_CH_SWITCH_TIMEOUT * 1000)

static _adapter adapter;
static struct sta_info peer;
static union recv_frame frame;
static struct tdls_ch_switch *stored = &adapter.tdlsinfo.chsw_info;
/* not negative: the frame's headers say it ends with this much more than make_frame() was told */
static int icv_claimed = -1;

/* a station linked on channel 6, with an earlier switch and an earlier request's times stored */
static void setup(void)
{
	memset(&shim, 0, sizeof(shim));
	memset(&adapter, 0, sizeof(adapter));
	memset(&peer, 0, sizeof(peer));
	icv_claimed = -1;
	shim.chsw_allowed = true;
	shim.band_5g = true;
	adapter.mlmeextpriv.cur_channel = 6;
	stored->off_ch_num = OLD_CH;
	stored->ch_offset = OLD_SIDE;
	stored->delay_switch_back = _TRUE;
	peer.ch_switch_time = OLD_TIME;
	peer.ch_switch_timeout = OLD_TIMEOUT;
	peer.ch_sw_monitor_timer.armed = 1;
	memcpy(peer.cmn.mac_addr, "\x02\x00\x00\x00\x00\x01", ETH_ALEN);
}

static void set_has(u8 ch, u8 bw, u8 offset)
{
	shim.has[shim.n_has].ch = ch;
	shim.has[shim.n_has].bw = bw;
	shim.has[shim.n_has].offset = offset;
	shim.n_has++;
}

/* the frame: its headers, the body's bytes, icv_len bytes behind them, and not one byte more */
static void make_frame(const u8 *body, uint body_len, u8 icv_len)
{
	uint len = BODY_AT + body_len + icv_len;
	u8 *buf = malloc(len);

	if (!buf)
		abort();
	memset(buf, 0xa5, len);
	if (body_len)
		memcpy(buf + BODY_AT, body, body_len);
	frame.u.hdr.rx_data = buf;
	frame.u.hdr.len = len;
	frame.u.hdr.attrib.hdrlen = HDR_LEN;
	frame.u.hdr.attrib.iv_len = IV_LEN;
	frame.u.hdr.attrib.icv_len = icv_claimed >= 0 ? icv_claimed : icv_len;
}

static sint request(const u8 *body, uint body_len, u8 icv_len)
{
	sint ret;

	make_frame(body, body_len, icv_len);
	ret = On_TDLS_Ch_Switch_Req(&adapter, &frame, &peer);
	free(frame.u.hdr.rx_data);
	return ret;
}

#define CHECK_NOTHING_STORED(what) do { \
	CHECK(stored->off_ch_num == OLD_CH && stored->ch_offset == OLD_SIDE && stored->delay_switch_back == _TRUE, \
	      "%s: the stored switch is now channel %u side %u", what, stored->off_ch_num, stored->ch_offset); \
	CHECK(peer.ch_switch_time == OLD_TIME && peer.ch_switch_timeout == OLD_TIMEOUT, \
	      "%s: the peer's switch times are now %u and %u", what, peer.ch_switch_time, peer.ch_switch_timeout); \
	CHECK(shim.n_cmd == 0, "%s: %d commands issued", what, shim.n_cmd); \
	CHECK(!memcmp(stored->addr, "\0\0\0\0\0\0", ETH_ALEN), "%s: the switch has the peer's address", what); \
	CHECK(peer.ch_sw_monitor_timer.armed == 1, "%s: the peer's monitor timer was stopped", what); \
} while (0)

#define CHECK_STORED(what, want_ch, want_side, want_time, want_timeout) do { \
	CHECK(stored->off_ch_num == (want_ch) && stored->ch_offset == (want_side), \
	      "%s: stored channel %u side %u", what, stored->off_ch_num, stored->ch_offset); \
	CHECK(peer.ch_switch_time == (want_time) && peer.ch_switch_timeout == (want_timeout), \
	      "%s: the peer's switch times are %u and %u", what, peer.ch_switch_time, peer.ch_switch_timeout); \
	CHECK(shim.n_asked == 1 && shim.asked[0].ch == (want_ch) && shim.asked[0].offset == (want_side) \
	      && shim.asked[0].bw == ((want_side) ? CHANNEL_WIDTH_40 : CHANNEL_WIDTH_20), \
	      "%s: the channel set was asked %d times, first about channel %u width %u side %u", \
	      what, shim.n_asked, shim.asked[0].ch, shim.asked[0].bw, shim.asked[0].offset); \
} while (0)

/* a request for a 40 MHz pair the set has, with switch times of its own */
static void req_honest_pair(void)
{
	static const u8 body[] = { 12, 5, 36, 115, 62, 1, 1, 104, 4, 0x20, 0x4e, 0x40, 0x9c };

	setup();
	set_has(36, CHANNEL_WIDTH_40, HAL_PRIME_CHNL_OFFSET_LOWER);
	CHECK(request(body, sizeof(body), 8) == _SUCCESS, "a request the channel set has is refused");
	CHECK_STORED("a request the set has", 36, HAL_PRIME_CHNL_OFFSET_LOWER, 20000, 40000);
	CHECK(stored->delay_switch_back == _FALSE, "a switch away from the link's channel still waits to switch back");
	CHECK(!memcmp(stored->addr, peer.cmn.mac_addr, ETH_ALEN) && peer.ch_sw_monitor_timer.armed == 0,
	      "a request the set has left the switch without the peer's address or the monitor timer running");
	CHECK(shim.n_cmd == 2 && shim.cmd[0] == TDLS_CH_SW_START && shim.cmd[1] == TDLS_CH_SW_RESP,
	      "a request the set has issued %d commands (%u, %u)", shim.n_cmd, shim.cmd[0], shim.cmd[1]);
}

/* a request that names no side has none: the side of an earlier switch is not this request's */
static void req_no_side(void)
{
	static const u8 body[] = { 12, 5, 149, 124 };

	setup();
	set_has(149, CHANNEL_WIDTH_20, HAL_PRIME_CHNL_OFFSET_DONT_CARE);
	CHECK(request(body, sizeof(body), 0) == _SUCCESS, "a 20 MHz request the channel set has is refused");
	CHECK_STORED("a request that names no side", 149, HAL_PRIME_CHNL_OFFSET_DONT_CARE, DEF_TIME, DEF_TIMEOUT);
}

/* the channel is not in the set */
static void req_channel_not_in_set(void)
{
	static const u8 body[] = { 12, 5, 165, 125, 104, 4, 0x20, 0x4e, 0x40, 0x9c };

	setup();
	set_has(36, CHANNEL_WIDTH_20, HAL_PRIME_CHNL_OFFSET_DONT_CARE);
	CHECK(request(body, sizeof(body), 0) == _FAIL, "a request for a channel the set lacks is taken");
	CHECK_NOTHING_STORED("a channel the set lacks");
	CHECK(shim.n_asked == 1 && shim.asked[0].ch == 165, "the channel set was not asked about the request's channel");
}

/* the channel is in the set, the pair on the side the request names is not */
static void req_side_not_in_set(void)
{
	static const u8 body[] = { 12, 5, 36, 115, 62, 1, 3 };

	setup();
	set_has(36, CHANNEL_WIDTH_20, HAL_PRIME_CHNL_OFFSET_DONT_CARE);
	set_has(36, CHANNEL_WIDTH_40, HAL_PRIME_CHNL_OFFSET_LOWER);
	CHECK(request(body, sizeof(body), 0) == _FAIL, "a request for a pair the set lacks is taken");
	CHECK_NOTHING_STORED("a pair the set lacks");
	CHECK(shim.n_asked == 1 && shim.asked[0].ch == 36 && shim.asked[0].bw == CHANNEL_WIDTH_40
	      && shim.asked[0].offset == HAL_PRIME_CHNL_OFFSET_UPPER, "the channel set was not asked about the request's pair");
}

/* the HAL wants to calibrate on the new channel first, which tunes there: not for what the set lacks */
static void req_calibration(void)
{
	static const u8 body[] = { 12, 5, 36, 115, 62, 1, 1 };

	setup();
	shim.take_care_iqk = true;
	CHECK(request(body, sizeof(body), 0) == _FAIL, "a request for a pair the set lacks is taken");
	CHECK_NOTHING_STORED("a pair the set lacks, calibration wanted");

	setup();
	shim.take_care_iqk = true;
	set_has(36, CHANNEL_WIDTH_40, HAL_PRIME_CHNL_OFFSET_LOWER);
	CHECK(request(body, sizeof(body), 0) == _FAIL, "a request that waits for a calibration is answered at once");
	CHECK_STORED("a request that waits for a calibration", 36, HAL_PRIME_CHNL_OFFSET_LOWER, DEF_TIME, DEF_TIMEOUT);
	CHECK(shim.n_cmd == 1 && shim.cmd[0] == TDLS_CH_SW_PREPARE, "the calibration was not asked for (%d commands)", shim.n_cmd);
}

/* the driver's rule for channel 2 on a 5 GHz adapter: what is asked about is what is stored */
static void req_asked_is_stored(void)
{
	static const u8 body[] = { 12, 5, 2, 81 };

	setup();
	set_has(2, CHANNEL_WIDTH_20, HAL_PRIME_CHNL_OFFSET_DONT_CARE);
	CHECK(request(body, sizeof(body), 0) == _FAIL, "the set was asked about another channel than the one stored");
	CHECK_NOTHING_STORED("a rewritten channel the set lacks");

	setup();
	set_has(44, CHANNEL_WIDTH_20, HAL_PRIME_CHNL_OFFSET_DONT_CARE);
	CHECK(request(body, sizeof(body), 0) == _SUCCESS, "a rewritten channel the set has is refused");
	CHECK_STORED("a rewritten channel", 44, HAL_PRIME_CHNL_OFFSET_DONT_CARE, DEF_TIME, DEF_TIMEOUT);
}

/* channel switching is off: nothing is read, asked or stored */
static void req_not_allowed(void)
{
	static const u8 body[] = { 12, 5, 36, 115, 62, 1, 1 };

	setup();
	shim.chsw_allowed = false;
	set_has(36, CHANNEL_WIDTH_40, HAL_PRIME_CHNL_OFFSET_LOWER);
	CHECK(request(body, sizeof(body), 0) == _FAIL, "a request is taken with channel switching off");
	CHECK_NOTHING_STORED("channel switching off");
	CHECK(shim.n_asked == 0, "the channel set was asked with channel switching off");
}

/* the frame ends before the channel it asks for: the handler refuses it, and nothing is stored */
static void req_ends_in_fixed_fields(void)
{
	static const u8 body[] = { 12, 5, 36 };
	uint n;

	for (n = 0; n < sizeof(body); n++) {
		setup();
		set_has(36, CHANNEL_WIDTH_20, HAL_PRIME_CHNL_OFFSET_DONT_CARE);
		CHECK(request(body, n, 0) == _FAIL, "a request cut at %u is taken", n);
		CHECK_NOTHING_STORED("a request that ends before its channel");
	}

	/* a frame that ends right behind its channel is a request for that channel, with no side */
	setup();
	set_has(36, CHANNEL_WIDTH_20, HAL_PRIME_CHNL_OFFSET_DONT_CARE);
	CHECK(request(body, sizeof(body), 0) == _SUCCESS, "a request that ends behind its channel is refused");
	CHECK_STORED("a request that ends behind its channel", 36, HAL_PRIME_CHNL_OFFSET_DONT_CARE, DEF_TIME, DEF_TIMEOUT);

	/* a frame shorter than its own headers say */
	setup();
	set_has(36, CHANNEL_WIDTH_20, HAL_PRIME_CHNL_OFFSET_DONT_CARE);
	icv_claimed = 8;
	CHECK(request(body, 0, 0) == _FAIL, "a request shorter than its headers is taken");
	CHECK_NOTHING_STORED("a request shorter than its headers");
}

/* the frame ends inside an element: the handler refuses the frame, and nothing of the request is stored */
static void req_ends_in_element(void)
{
	static const u8 side[] = { 12, 5, 36, 115, 62, 1, 1 };
	static const u8 times[] = { 12, 5, 36, 115, 104, 4, 0x20, 0x4e, 0x40, 0x9c };
	/* a whole element ahead of the cut one: what it names is not stored either */
	static const u8 both[] = { 12, 5, 36, 115, 62, 1, 1, 104, 4, 0x20, 0x4e, 0x40, 0x9c };
	uint n;

	for (n = 5; n < sizeof(side); n++) {
		setup();
		set_has(36, CHANNEL_WIDTH_20, HAL_PRIME_CHNL_OFFSET_DONT_CARE);
		set_has(36, CHANNEL_WIDTH_40, HAL_PRIME_CHNL_OFFSET_LOWER);
		CHECK(request(side, n, 0) == _FAIL, "a request whose last element is cut at %u is taken", n);
		CHECK_NOTHING_STORED("a side cut by the frame's end");
	}
	for (n = 5; n < sizeof(times); n++) {
		setup();
		set_has(36, CHANNEL_WIDTH_20, HAL_PRIME_CHNL_OFFSET_DONT_CARE);
		CHECK(request(times, n, 0) == _FAIL, "a request whose last element is cut at %u is taken", n);
		CHECK_NOTHING_STORED("times cut by the frame's end");
	}
	for (n = 8; n < sizeof(both); n++) {
		setup();
		set_has(36, CHANNEL_WIDTH_20, HAL_PRIME_CHNL_OFFSET_DONT_CARE);
		set_has(36, CHANNEL_WIDTH_40, HAL_PRIME_CHNL_OFFSET_LOWER);
		CHECK(request(both, n, 0) == _FAIL, "a request whose last element is cut at %u is taken", n);
		CHECK_NOTHING_STORED("times cut behind a whole side");
	}
}

/* an element that is whole but has less than its reader takes: refused the same way */
static void req_element_too_short(void)
{
	static const u8 side[] = { 12, 5, 36, 115, 62, 0 };
	static const u8 times[] = { 12, 5, 36, 115, 62, 1, 1, 104, 3, 0x20, 0x4e, 0x40 };

	setup();
	set_has(36, CHANNEL_WIDTH_20, HAL_PRIME_CHNL_OFFSET_DONT_CARE);
	set_has(36, CHANNEL_WIDTH_40, HAL_PRIME_CHNL_OFFSET_LOWER);
	CHECK(request(side, sizeof(side), 0) == _FAIL, "a request with an element that names nothing is taken");
	CHECK_NOTHING_STORED("an element that names nothing");

	setup();
	set_has(36, CHANNEL_WIDTH_20, HAL_PRIME_CHNL_OFFSET_DONT_CARE);
	set_has(36, CHANNEL_WIDTH_40, HAL_PRIME_CHNL_OFFSET_LOWER);
	CHECK(request(times, sizeof(times), 0) == _FAIL, "a request with short times is taken");
	CHECK_NOTHING_STORED("short times behind a whole side");
}

static const struct {
	const char *name;
	void (*fn)(void);
} cases[] = {
	{ "request: a pair the channel set has", req_honest_pair },
	{ "request: no side named", req_no_side },
	{ "request: a channel the set lacks", req_channel_not_in_set },
	{ "request: a pair the set lacks", req_side_not_in_set },
	{ "request: a calibration first", req_calibration },
	{ "request: what is asked about is what is stored", req_asked_is_stored },
	{ "request: channel switching off", req_not_allowed },
	{ "request: the frame ends before its channel", req_ends_in_fixed_fields },
	{ "request: the frame ends in an element", req_ends_in_element },
	{ "request: an element with less than its reader takes", req_element_too_short },
};

int main(void)
{
	unsigned int i, bad = 0, n = sizeof(cases) / sizeof(cases[0]);

	for (i = 0; i < n; i++) {
		pid_t pid;
		int st;

		fflush(stdout);
		pid = fork();
		if (pid < 0) {
			perror("fork");
			return 2;
		}
		if (pid == 0) {
			cases[i].fn();
			fflush(stdout);
			_exit(failed ? 1 : 0);
		}
		if (waitpid(pid, &st, 0) != pid || !WIFEXITED(st) || WEXITSTATUS(st) != 0) {
			printf("FAILED case: %s\n", cases[i].name);
			bad++;
		}
	}

	if (bad) {
		printf("tdls-chsw-test: %u of %u cases FAILED\n", bad, n);
		return 1;
	}
	printf("tdls-chsw-test: %u cases passed\n", n);
	return 0;
}

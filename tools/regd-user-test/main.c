// SPDX-License-Identifier: GPL-2.0
/*
 * Host test of what a regulatory hint of the user asks of the adapter's
 * channel plan. It compiles the header the module is built from
 * (include/rtw_regd_user.h) and runs its rule over every kind of input.
 *
 * What it holds:
 *   - with the module parameter off, or on an adapter whose EEPROM fixes its
 *     plan, no hint changes anything;
 *   - the two letters of a country the driver has a plan for select that
 *     plan, in either case of the letters; a country that is in force
 *     already is left alone, so the hint cfg80211 repeats after every
 *     disconnect costs nothing;
 *   - "00" brings back the plan the adapter was loaded with, and does
 *     nothing while that plan is in force;
 *   - a country the driver has no plan for, and anything that is neither two
 *     letters nor "00", changes nothing;
 *   - the country the user asks for afterwards is the hint's, none after a
 *     restore, and unchanged when the hint asked nothing new;
 *   - a change is owed exactly while the country the user asked for last is
 *     not the one whose plan was put in force for the user last;
 *   - a change that is owed is queued to the command thread when it runs; it
 *     is made in the notifier only while there never was a command thread and
 *     the adapter is not suspended; else it stays owed, and the start of the
 *     thread queues it;
 *   - sessions of an adapter with a model of the command thread: a hint
 *     before the first open, a hint whose command the thread never ran (a
 *     suspend), two hints while the thread is stopped (the last one counts),
 *     a hint and "00" while it is stopped (nothing is queued), two commands
 *     queued one behind the other (both apply the last country).
 */
#include <stdbool.h>
#include <stdio.h>

#include "rtw_regd_user.h"

static int failures;

#define CHECK(cond, ...) do { \
	if (!(cond)) { \
		failures++; \
		printf("FAIL %s:%d: ", __func__, __LINE__); \
		printf(__VA_ARGS__); \
		printf("\n"); \
	} \
} while (0)

#define CODE(a, b) rtw_regd_alpha2_code(a, b)

static const char *const act_name[] = { "keep", "country", "restore" };

/* every pair of characters a request can carry that matters: letters of both cases, digits, others */
static const char chars[] = { 'A', 'B', 'G', 'U', 'S', 'Z', 'a', 'b', 'g', 'z', '0', '1', '9', '@', '[', '`', '{', ' ', '\0', (char)0xC1 };
#define NCHARS (sizeof(chars) / sizeof(chars[0]))

static bool letter(char c)
{
	return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

static char upper(char c)
{
	return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c;
}

static void test_code(void)
{
	CHECK(CODE('B', 'G') == (('B' << 8) | 'G'), "the code of BG is 0x%x", CODE('B', 'G'));
	CHECK(CODE('b', 'g') == CODE('B', 'G'), "the code of bg is not the code of BG");
	CHECK(CODE('B', 'G') != CODE('G', 'B'), "BG and GB have one code");
	CHECK(CODE('A', 'A') != 0, "a country has the code of no country");
	CHECK(rtw_regd_alpha2_is_world('0', '0') && !rtw_regd_alpha2_is_world('0', 'O') && !rtw_regd_alpha2_is_world('O', '0') &&
	      !rtw_regd_alpha2_is_world('9', '9'), "which alpha2 is the world's");
}

static void test_act(void)
{
	static const unsigned int users[] = { 0, ('B' << 8) | 'G', ('U' << 8) | 'S' };
	unsigned int i, j, u;
	int enabled, locked, known;

	for (i = 0; i < NCHARS; i++)
		for (j = 0; j < NCHARS; j++)
			for (u = 0; u < sizeof(users) / sizeof(users[0]); u++)
				for (enabled = 0; enabled < 2; enabled++)
					for (locked = 0; locked < 2; locked++)
						for (known = 0; known < 2; known++) {
							char a = chars[i], b = chars[j];
							unsigned int user = users[u];
							unsigned int code = ((unsigned int)(unsigned char)upper(a) << 8) | (unsigned char)upper(b);
							enum rtw_regd_user_act want = RTW_REGD_USER_KEEP, got;
							unsigned int next;

							CHECK(rtw_regd_alpha2_is_country(a, b) == (letter(a) && letter(b)),
							      "\"%c%c\" taken for %s", a, b, letter(a) && letter(b) ? "no country" : "a country");
							if (enabled && !locked) {
								if (a == '0' && b == '0')
									want = user ? RTW_REGD_USER_RESTORE : RTW_REGD_USER_KEEP;
								else if (letter(a) && letter(b) && known && code != user)
									want = RTW_REGD_USER_COUNTRY;
							}
							got = rtw_regd_user_act(a, b, enabled, locked, user, known);
							CHECK(got == want, "\"%c%c\" enabled %d locked %d country in force 0x%x known %d: %s, want %s",
							      a, b, enabled, locked, user, known, act_name[got], act_name[want]);
							next = rtw_regd_user_next(got, a, b, user);
							CHECK(next == (got == RTW_REGD_USER_COUNTRY ? code : got == RTW_REGD_USER_RESTORE ? 0 : user),
							      "\"%c%c\" %s with 0x%x in force: 0x%x in force afterwards", a, b, act_name[got], user, next);
						}
}

/* the hints of one boot, in a row, on an adapter that follows them */
static void test_session(void)
{
	unsigned int user = 0;

#define HINT(a, b, known, want, want_user, what) do { \
	enum rtw_regd_user_act act = rtw_regd_user_act(a, b, true, false, user, known); \
	user = rtw_regd_user_next(act, a, b, user); \
	CHECK(act == (want) && user == (want_user), "%s: %s, 0x%x in force", what, act_name[act], user); \
} while (0)

	HINT('0', '0', false, RTW_REGD_USER_KEEP, 0, "the world domain at boot");
	HINT('B', 'G', true, RTW_REGD_USER_COUNTRY, CODE('B', 'G'), "iw reg set BG");
	HINT('B', 'G', true, RTW_REGD_USER_KEEP, CODE('B', 'G'), "BG again, after a disconnect");
	HINT('b', 'g', true, RTW_REGD_USER_KEEP, CODE('B', 'G'), "bg");
	HINT('U', 'S', true, RTW_REGD_USER_COUNTRY, CODE('U', 'S'), "iw reg set US");
	HINT('X', 'Q', false, RTW_REGD_USER_KEEP, CODE('U', 'S'), "a country the driver has no plan for");
	HINT('9', '8', false, RTW_REGD_USER_KEEP, CODE('U', 'S'), "an intersection");
	HINT('0', '0', false, RTW_REGD_USER_RESTORE, 0, "iw reg set 00");
	HINT('0', '0', false, RTW_REGD_USER_KEEP, 0, "00 again");
	HINT('U', 'S', true, RTW_REGD_USER_COUNTRY, CODE('U', 'S'), "US after the restore");
#undef HINT
}

static void test_code_alpha2(void)
{
	unsigned int i, j;

	for (i = 0; i < NCHARS; i++)
		for (j = 0; j < NCHARS; j++) {
			char a = chars[i], b = chars[j], back[2] = { 0, 0 };

			if (!letter(a) || !letter(b))
				continue;
			rtw_regd_code_alpha2(CODE(a, b), back);
			CHECK(back[0] == upper(a) && back[1] == upper(b), "the letters of the code of \"%c%c\" are \"%c%c\"", a, b, back[0],
			      back[1]);
		}
}

/* what ethtool -S reports of the plan: one word, the plan and its country apart again */
static void test_applied(void)
{
	static const unsigned int codes[] = { 0, ('A' << 8) | 'A', ('B' << 8) | 'G', ('U' << 8) | 'S', ('Z' << 8) | 'Z' };
	unsigned int chplan, i;

	for (chplan = 0; chplan < 256; chplan++)
		for (i = 0; i < sizeof(codes) / sizeof(codes[0]); i++) {
			unsigned int w = rtw_regd_applied(chplan, codes[i]);

			CHECK(rtw_regd_applied_chplan(w) == chplan && rtw_regd_applied_country(w) == codes[i],
			      "plan 0x%02x with country 0x%x reads back as plan 0x%02x with country 0x%x", chplan, codes[i],
			      rtw_regd_applied_chplan(w), rtw_regd_applied_country(w));
		}
	CHECK(rtw_regd_applied(0x7f, 0) != rtw_regd_applied(0, 0x7f), "a plan and a country share their bits");
}

static void test_pending(void)
{
	static const unsigned int codes[] = { 0, ('B' << 8) | 'G', ('G' << 8) | 'B', ('U' << 8) | 'S' };
	unsigned int i, j;

	for (i = 0; i < sizeof(codes) / sizeof(codes[0]); i++)
		for (j = 0; j < sizeof(codes) / sizeof(codes[0]); j++)
			CHECK(rtw_regd_user_pending(codes[i], codes[j]) == (i != j), "asked 0x%x, in force 0x%x: %s", codes[i], codes[j],
			      i != j ? "nothing owed" : "a change owed");
}

static const char *const how_name[] = { "nothing", "queue", "here", "later" };

static void test_how(void)
{
	int pending, thread, notifier, seen, suspended;

	for (pending = 0; pending < 2; pending++)
		for (thread = 0; thread < 2; thread++)
			for (notifier = 0; notifier < 2; notifier++)
				for (seen = 0; seen < 2; seen++)
					for (suspended = 0; suspended < 2; suspended++) {
						enum rtw_regd_user_how want, got;

						if (!pending)
							want = RTW_REGD_USER_NOTHING;
						else if (thread)
							want = RTW_REGD_USER_QUEUE;
						else if (notifier && !seen && !suspended)
							want = RTW_REGD_USER_HERE;
						else
							want = RTW_REGD_USER_LATER;
						got = rtw_regd_user_how(pending, thread, notifier, seen, suspended);
						CHECK(got == want, "owed %d thread %d notifier %d thread seen %d suspended %d: %s, want %s",
						      pending, thread, notifier, seen, suspended, how_name[got], how_name[want]);
					}
}

/*
 * An adapter, as far as a hint goes: the two numbers of the state, the
 * command thread, and what the callers of the rules do with their answers
 * (os_dep/linux/wifi_regd.c, set_chplan_hdl()). A queued command names no
 * country: when the thread runs it, it puts the country the user asks for at
 * that time in force.
 */
struct model {
	unsigned int user, done;
	bool thread, seen, suspended;
	int queued;	/* commands in the thread's queue */
	int here;	/* changes made in the notifier */
	int ran;	/* commands the thread ran that changed the plan */
	int idle;	/* commands the thread ran with nothing owed any more */
	bool mark;	/* regd_user_queued: a command of a hint is queued */
	bool refuse;	/* the queue refuses the next command */
};

static void m_sync(struct model *m, bool notifier)
{
	switch (rtw_regd_user_how(rtw_regd_user_pending(m->user, m->done), m->thread, notifier, m->seen, m->suspended)) {
	case RTW_REGD_USER_QUEUE:
		if (m->mark)
			break;	/* the one queued takes the country asked for last */
		m->mark = true;
		if (m->refuse)
			m->mark = false;
		else
			m->queued++;
		break;
	case RTW_REGD_USER_HERE:
		m->done = m->user;
		m->here++;
		break;
	default:
		break;
	}
}

/* cfg80211's notifier */
static void m_hint(struct model *m, char a, char b, bool known)
{
	enum rtw_regd_user_act act = rtw_regd_user_act(a, b, true, false, m->user, known);

	m->user = rtw_regd_user_next(act, a, b, m->user);
	m_sync(m, true);
}

/* rtw_start_drv_threads(): the first open, or a resume */
static void m_start(struct model *m)
{
	m->mark = false;	/* a command the stop dropped left it set */
	m->thread = true;
	m->seen = true;
	m_sync(m, false);
}

/* the thread runs what is queued */
static void m_run(struct model *m)
{
	while (m->thread && m->queued) {
		m->queued--;
		m->mark = false;
		if (!rtw_regd_user_pending(m->user, m->done)) {
			m->idle++;
			continue;
		}
		m->done = m->user;
		m->ran++;
	}
}

/* the thread stops: what is still queued is dropped, not run, and the mark stays */
static void m_stop(struct model *m)
{
	m->thread = false;
	m->queued = 0;
}

#define M_IS(m, u, d, q, h, r, what) \
	CHECK((m).user == (u) && (m).done == (d) && (m).queued == (q) && (m).here == (h) && (m).ran == (r), \
	      "%s: asked 0x%x, in force 0x%x, %d queued, %d made in the notifier, %d run by the thread", what, (m).user, (m).done, \
	      (m).queued, (m).here, (m).ran)

static void test_threads(void)
{
	const unsigned int BG = CODE('B', 'G'), US = CODE('U', 'S');
	struct model m;
	int i;

	/* an adapter that was never up: the change is made in the notifier, and the first open has nothing to queue */
	m = (struct model){ 0 };
	m_hint(&m, 'B', 'G', true);
	M_IS(m, BG, BG, 0, 1, 0, "a hint before the first open");
	m_start(&m);
	M_IS(m, BG, BG, 0, 1, 0, "the first open after it");
	/* from then on the thread makes it */
	m_hint(&m, 'U', 'S', true);
	M_IS(m, US, BG, 1, 1, 0, "a hint while the thread runs");
	m_run(&m);
	M_IS(m, US, US, 0, 1, 1, "the thread ran it");
	m_start(&m);
	M_IS(m, US, US, 0, 1, 1, "a start with nothing owed");

	/* the thread stops with the command queued (a suspend): the change is still owed, and the resume queues it */
	m = (struct model){ .thread = true, .seen = true };
	m_hint(&m, 'B', 'G', true);
	m.suspended = true;
	m_stop(&m);
	M_IS(m, BG, 0, 0, 0, 0, "a suspend with the command queued");
	m_hint(&m, 'B', 'G', true);
	M_IS(m, BG, 0, 0, 0, 0, "the hint again while suspended: not made in the notifier");
	m_start(&m);
	M_IS(m, BG, 0, 1, 0, 0, "the resume queues it");
	m_run(&m);
	m.suspended = false;
	M_IS(m, BG, BG, 0, 0, 1, "and the thread runs it");

	/* a hint while the thread is stopped, after it has run once: owed, then queued by the start */
	m = (struct model){ .seen = true, .suspended = true };
	m_hint(&m, 'B', 'G', true);
	M_IS(m, BG, 0, 0, 0, 0, "a hint while the thread is stopped");
	m_start(&m);
	m_run(&m);
	M_IS(m, BG, BG, 0, 0, 1, "the start applies it");

	/* two hints while it is stopped: one command, the last country */
	m = (struct model){ .seen = true, .suspended = true };
	m_hint(&m, 'B', 'G', true);
	m_hint(&m, 'U', 'S', true);
	m_start(&m);
	M_IS(m, US, 0, 1, 0, 0, "two hints while the thread is stopped: one command");
	m_run(&m);
	M_IS(m, US, US, 0, 0, 1, "the last country is in force");

	/* a hint and then "00" while it is stopped: nothing is owed any more */
	m = (struct model){ .seen = true, .suspended = true };
	m_hint(&m, 'B', 'G', true);
	m_hint(&m, '0', '0', false);
	m_start(&m);
	M_IS(m, 0, 0, 0, 0, 0, "a hint and 00 while the thread is stopped");

	/* the thread stopped and the adapter not suspended (a resume that failed): still not in the notifier */
	m = (struct model){ .seen = true };
	m_hint(&m, 'B', 'G', true);
	M_IS(m, BG, 0, 0, 0, 0, "a hint with the thread gone and no suspend");

	/* an adapter that was never up and is suspended: the resume may start the thread beside the notifier */
	m = (struct model){ .suspended = true };
	m_hint(&m, 'B', 'G', true);
	M_IS(m, BG, 0, 0, 0, 0, "a hint on a suspended adapter that was never up");
	m_start(&m);
	m_run(&m);
	M_IS(m, BG, BG, 0, 0, 1, "its resume applies it");

	/* two hints while the thread is busy: one command, which puts the country asked for last in force */
	m = (struct model){ .thread = true, .seen = true };
	m_hint(&m, 'B', 'G', true);
	m_hint(&m, 'U', 'S', true);
	M_IS(m, US, 0, 1, 0, 0, "two hints while the thread is busy");
	m_run(&m);
	M_IS(m, US, US, 0, 0, 1, "the one command put the last country in force");

	/* a hint loop while the thread is busy: still one command */
	m = (struct model){ .thread = true, .seen = true };
	for (i = 0; i < 50; i++) {
		m_hint(&m, 'B', 'G', true);
		m_hint(&m, 'U', 'S', true);
	}
	M_IS(m, US, 0, 1, 0, 0, "a hint loop while the thread is busy");
	m_run(&m);
	M_IS(m, US, US, 0, 0, 1, "its one command put the last country in force");
	/* the run lets the next hint queue again */
	m_hint(&m, 'B', 'G', true);
	M_IS(m, BG, US, 1, 0, 1, "a hint after the command ran");
	m_run(&m);
	M_IS(m, BG, BG, 0, 0, 2, "its command ran");

	/* a command whose change is no longer owed when it runs does nothing */
	m = (struct model){ .thread = true, .seen = true, .user = BG, .done = BG };
	m_hint(&m, 'U', 'S', true);
	m_hint(&m, 'B', 'G', true);
	M_IS(m, BG, BG, 1, 0, 0, "a hint and back while the thread is busy");
	m_run(&m);
	M_IS(m, BG, BG, 0, 0, 0, "the command found the plan in force");
	CHECK(m.idle == 1 && !m.mark, "the command found the plan in force: %d idle run(s), mark %d", m.idle, m.mark);

	/* the queue refuses the command: the mark is not left set, and the next hint tries again */
	m = (struct model){ .thread = true, .seen = true, .refuse = true };
	m_hint(&m, 'B', 'G', true);
	M_IS(m, BG, 0, 0, 0, 0, "the queue refused the command");
	CHECK(!m.mark, "a refused command left the mark set");
	m.refuse = false;
	m_hint(&m, 'B', 'G', true);
	M_IS(m, BG, 0, 1, 0, 0, "the hint again queues it");

	/* a stop drops the queued command and the mark stays: the start clears it and queues what is owed */
	m = (struct model){ .thread = true, .seen = true };
	m_hint(&m, 'B', 'G', true);
	m.suspended = true;
	m_stop(&m);
	CHECK(m.mark, "the model lost the mark of a dropped command");
	m_start(&m);
	M_IS(m, BG, 0, 1, 0, 0, "the start queues the dropped change");
	m_run(&m);
	M_IS(m, BG, BG, 0, 0, 1, "and the thread runs it");
}

/* the module parameter takes 0 or 1 */
static void test_hint_valid(void)
{
	static const long no[] = { -1, 2, 3, 10, 255, 256, -2147483647L - 1, 2147483647L };
	unsigned int i;

	CHECK(rtw_regd_user_hint_valid(0), "0 is refused");
	CHECK(rtw_regd_user_hint_valid(1), "1 is refused");
	for (i = 0; i < sizeof(no) / sizeof(no[0]); i++)
		CHECK(!rtw_regd_user_hint_valid(no[i]), "%ld is taken", no[i]);
}

int main(void)
{
	test_hint_valid();
	test_code();
	test_code_alpha2();
	test_act();
	test_session();
	test_applied();
	test_pending();
	test_how();
	test_threads();

	if (failures) {
		printf("regd-user-test: %d checks failed\n", failures);
		return 1;
	}
	printf("regd-user-test: the rules over every kind of request and state, the sessions of hints and of the command thread: ok\n");
	return 0;
}

// SPDX-License-Identifier: GPL-2.0
/*
 * Tests of include/rtw_sec_epoch.h: which queued reset of the security state
 * may clear it. See the Makefile.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint32_t u32;

#include "rtw_sec_epoch.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

static void test_fixed(void)
{
	struct rtw_sec_epoch e;
	u32 s, s2;

	/* a link ends and nothing follows: the queued reset clears */
	memset(&e, 0, sizeof(e));
	s = rtw_sec_reset_queued(&e);
	CHECK(e.reset_owed);
	CHECK(rtw_sec_reset_due(&e, s));
	CHECK(!e.reset_owed);
	/* a second one queued for the same end clears again: harmless */
	CHECK(rtw_sec_reset_due(&e, s));

	/* the connect begins before the queued reset runs: it clears first, the queued one does not */
	memset(&e, 0, sizeof(e));
	s = rtw_sec_reset_queued(&e);
	CHECK(rtw_sec_connect_begin(&e));
	CHECK(!e.reset_owed);
	CHECK(!rtw_sec_reset_due(&e, s));

	/* the reset ran before the connect began: the connect clears nothing */
	memset(&e, 0, sizeof(e));
	s = rtw_sec_reset_queued(&e);
	CHECK(rtw_sec_reset_due(&e, s));
	CHECK(!rtw_sec_connect_begin(&e));

	/* a connect with no link before it clears nothing, twice in a row */
	memset(&e, 0, sizeof(e));
	CHECK(!rtw_sec_connect_begin(&e));
	CHECK(!rtw_sec_connect_begin(&e));

	/*
	 * A reset queued after the connect began and before its join is
	 * issued ends an older link or join (its timeout fired late): it never
	 * clears what the connect is writing, whenever it runs. It stays owed,
	 * so the next connect begins with it.
	 */
	memset(&e, 0, sizeof(e));
	CHECK(!rtw_sec_connect_begin(&e));
	s = rtw_sec_reset_queued(&e);
	CHECK(!rtw_sec_reset_due(&e, s));
	CHECK(e.reset_owed);
	rtw_sec_join_asked(&e, 1);
	CHECK(!rtw_sec_reset_due(&e, s));
	rtw_sec_join_issued(&e);
	CHECK(!rtw_sec_reset_due(&e, s));
	/* the same one queued after the join was asked for, while a survey runs */
	memset(&e, 0, sizeof(e));
	CHECK(!rtw_sec_connect_begin(&e));
	CHECK(!rtw_sec_join_asked(&e, 1));
	s = rtw_sec_reset_queued(&e);
	CHECK(!rtw_sec_reset_due(&e, s));
	rtw_sec_join_issued(&e);
	CHECK(!rtw_sec_reset_due(&e, s));
	/* a connect that never got to its join: what was queued meanwhile is run by the next connect */
	memset(&e, 0, sizeof(e));
	CHECK(!rtw_sec_connect_begin(&e));
	s = rtw_sec_reset_queued(&e);
	CHECK(rtw_sec_connect_begin(&e));
	CHECK(!rtw_sec_reset_due(&e, s));
	/* once the join is issued the state is that join's: the reset of its end clears */
	memset(&e, 0, sizeof(e));
	CHECK(!rtw_sec_connect_begin(&e));
	CHECK(!rtw_sec_join_asked(&e, 1));
	rtw_sec_join_issued(&e);
	s = rtw_sec_reset_queued(&e);
	CHECK(rtw_sec_reset_due(&e, s));

	/* a stale reset leaves alone what a newer one owes */
	memset(&e, 0, sizeof(e));
	s = rtw_sec_reset_queued(&e);
	CHECK(rtw_sec_connect_begin(&e));
	s2 = rtw_sec_reset_queued(&e);
	CHECK(!rtw_sec_reset_due(&e, s));
	CHECK(e.reset_owed);
	CHECK(rtw_sec_connect_begin(&e));
	CHECK(!rtw_sec_reset_due(&e, s2));

	/*
	 * A connect while linked: its settings are written, then the join
	 * the user asked for ends the old link. The reset that disconnect
	 * queued is void, nothing is cleared and nothing is owed.
	 */
	memset(&e, 0, sizeof(e));
	rtw_sec_join_issued(&e);
	CHECK(!rtw_sec_connect_begin(&e));
	s = rtw_sec_reset_queued(&e);
	CHECK(!rtw_sec_join_asked(&e, 1));
	CHECK(!e.reset_owed);
	CHECK(!rtw_sec_reset_due(&e, s));
	CHECK(!rtw_sec_join_asked(&e, 0));
	rtw_sec_join_issued(&e);
	CHECK(!rtw_sec_reset_due(&e, s));

	/*
	 * The user asks for a join after a link ended, and no connect has
	 * written anything since: the settings in place are the old link's.
	 * The reset still owed for it runs first, there and then.
	 */
	memset(&e, 0, sizeof(e));
	rtw_sec_join_issued(&e);
	s = rtw_sec_reset_queued(&e);
	CHECK(rtw_sec_join_asked(&e, 1));
	CHECK(!e.reset_owed);
	CHECK(!rtw_sec_reset_due(&e, s));
	CHECK(!rtw_sec_connect_begin(&e));
	/* nothing owed: nothing to run */
	memset(&e, 0, sizeof(e));
	rtw_sec_join_issued(&e);
	CHECK(!rtw_sec_join_asked(&e, 1));

	/*
	 * The driver asks for a join itself, on the settings of the link it
	 * tries to keep: a roam, or the next try after a join timed out. It
	 * never clears them, and a reset queued before is void.
	 */
	memset(&e, 0, sizeof(e));
	rtw_sec_join_issued(&e);
	s = rtw_sec_reset_queued(&e);
	CHECK(!rtw_sec_join_asked(&e, 0));
	CHECK(!e.reset_owed);
	CHECK(!rtw_sec_reset_due(&e, s));
	rtw_sec_join_issued(&e);
	CHECK(!rtw_sec_join_asked(&e, 0));	/* the join timed out: one more try */
	rtw_sec_join_issued(&e);
	s = rtw_sec_reset_queued(&e);		/* the last try timed out too */
	CHECK(rtw_sec_reset_due(&e, s));

	/*
	 * An access point or an ad hoc network is started: its settings are
	 * in use from the start command on, as a join's are from its issue.
	 * The reset queued when it stops clears them.
	 */
	memset(&e, 0, sizeof(e));
	CHECK(!rtw_sec_connect_begin(&e));
	rtw_sec_join_issued(&e);
	s = rtw_sec_reset_queued(&e);
	CHECK(rtw_sec_reset_due(&e, s));

	/* the same when the reset is queued between the asking and the issue (a survey came first) */
	memset(&e, 0, sizeof(e));
	CHECK(!rtw_sec_join_asked(&e, 1));
	s = rtw_sec_reset_queued(&e);
	rtw_sec_join_issued(&e);
	CHECK(!e.reset_owed);
	CHECK(!rtw_sec_reset_due(&e, s));

	/* the link of an issued join ends later: its reset clears */
	memset(&e, 0, sizeof(e));
	rtw_sec_join_issued(&e);
	s = rtw_sec_reset_queued(&e);
	CHECK(rtw_sec_reset_due(&e, s));

	/* an issued join that could not start clears its settings */
	memset(&e, 0, sizeof(e));
	CHECK(!rtw_sec_connect_begin(&e));
	rtw_sec_join_issued(&e);
	s = rtw_sec_reset_queued(&e);
	CHECK(rtw_sec_join_failed_due(&e));
	CHECK(!e.reset_owed);
	(void)s;

	/*
	 * An AP's start is issued as a join (rtw_startbss_cmd()). One that found
	 * no channel did not start: the caller behind the wait hands the join
	 * back (rtw_sec_join_failed()), which clears the start's settings, once.
	 * What the start's caller gives up after that (rtw_sec_assoc_abandoned())
	 * finds no writes open and clears nothing more; no reset stays owed, and
	 * the next start's first setting begins a connect of its own.
	 */
	memset(&e, 0, sizeof(e));
	CHECK(!rtw_sec_setting_begin(&e, 0));
	rtw_sec_join_issued(&e);
	CHECK(!e.writes_open);
	CHECK(rtw_sec_join_failed_due(&e));
	CHECK(!rtw_sec_connect_abandoned(&e));
	CHECK(!e.reset_owed);
	CHECK(!rtw_sec_setting_begin(&e, 0));
	CHECK(e.writes_open);
	CHECK(!rtw_sec_join_failed_due(&e));

	/* not when a connect has begun since */
	memset(&e, 0, sizeof(e));
	rtw_sec_join_issued(&e);
	CHECK(!rtw_sec_connect_begin(&e));
	CHECK(!rtw_sec_join_failed_due(&e));

	/* nor when another join was asked for since, and what is owed then stays owed */
	memset(&e, 0, sizeof(e));
	rtw_sec_join_issued(&e);
	CHECK(!rtw_sec_join_asked(&e, 0));
	s = rtw_sec_reset_queued(&e);
	CHECK(!rtw_sec_join_failed_due(&e));
	CHECK(e.reset_owed);
	CHECK(rtw_sec_reset_due(&e, s));

	/*
	 * Settings written one request at a time (WEXT). The station is linked,
	 * the user writes a key and then asks for a join: the disconnect inside
	 * that join queues the old link's reset, and neither it nor the join
	 * clears the key.
	 */
	memset(&e, 0, sizeof(e));
	rtw_sec_join_issued(&e);
	CHECK(!rtw_sec_setting_begin(&e, 0));
	s = rtw_sec_reset_queued(&e);
	CHECK(!rtw_sec_join_asked(&e, 1));
	CHECK(!rtw_sec_reset_due(&e, s));
	/* the link had ended on its own and its reset is still queued: it runs before the key is written, not after */
	memset(&e, 0, sizeof(e));
	rtw_sec_join_issued(&e);
	s = rtw_sec_reset_queued(&e);
	CHECK(rtw_sec_setting_begin(&e, 0));
	CHECK(!rtw_sec_join_asked(&e, 1));
	CHECK(!rtw_sec_reset_due(&e, s));
	/* a second setting is the same connect's: a reset that came to be owed after the first does not clear the first */
	memset(&e, 0, sizeof(e));
	CHECK(!rtw_sec_setting_begin(&e, 0));
	s = rtw_sec_reset_queued(&e);
	CHECK(!rtw_sec_setting_begin(&e, 0));
	CHECK(e.reset_owed);
	CHECK(!rtw_sec_join_asked(&e, 1));
	CHECK(!rtw_sec_reset_due(&e, s));
	/* once the join is issued, the next setting begins the next connect */
	rtw_sec_join_issued(&e);
	s = rtw_sec_reset_queued(&e);
	CHECK(rtw_sec_setting_begin(&e, 0));
	CHECK(!rtw_sec_reset_due(&e, s));
	/*
	 * A setting a live link takes (a WEP key a dynamic WEP rekey or the user
	 * sets on it) while a reset is owed: what is owed ends an older link or
	 * join, not the live one, whose keys are in use. It clears nothing,
	 * there or when its turn comes; the setting still begins the next
	 * connect.
	 */
	memset(&e, 0, sizeof(e));
	rtw_sec_join_issued(&e);
	s = rtw_sec_reset_queued(&e);
	CHECK(!rtw_sec_setting_begin(&e, 1));
	CHECK(!e.reset_owed && e.writes_open);
	CHECK(!rtw_sec_reset_due(&e, s));
	/* the same with the link's end owed from before its join was issued */
	memset(&e, 0, sizeof(e));
	s = rtw_sec_reset_queued(&e);
	rtw_sec_join_issued(&e);
	e.reset_owed = 1;
	CHECK(!rtw_sec_setting_begin(&e, 1));
	CHECK(!rtw_sec_reset_due(&e, s));
	/* with no link up, the owed reset runs before the setting, as above */
	memset(&e, 0, sizeof(e));
	rtw_sec_join_issued(&e);
	s = rtw_sec_reset_queued(&e);
	CHECK(rtw_sec_setting_begin(&e, 0));
	/*
	 * A setting the live link takes is that link's until a join asked for
	 * on it says otherwise: the link ends with no join (lost, or the user
	 * disconnects), and its reset is due. The settings it carried are not a
	 * next connect's waiting for their join, and do not outlive the link.
	 */
	memset(&e, 0, sizeof(e));
	rtw_sec_join_issued(&e);
	CHECK(!rtw_sec_setting_begin(&e, 1));
	s = rtw_sec_reset_queued(&e);
	CHECK(!e.writes_open);
	CHECK(rtw_sec_reset_due(&e, s));
	CHECK(!e.reset_owed);
	/* the next connect's first setting comes before that reset's turn: it runs there, and the queued one is void */
	memset(&e, 0, sizeof(e));
	rtw_sec_join_issued(&e);
	CHECK(!rtw_sec_setting_begin(&e, 1));
	CHECK(!rtw_sec_setting_begin(&e, 1));
	s = rtw_sec_reset_queued(&e);
	CHECK(rtw_sec_setting_begin(&e, 0));
	CHECK(!e.reset_owed && e.writes_open);
	CHECK(!rtw_sec_reset_due(&e, s));
	/* a join the user asks for with nothing written since, before that reset's turn: it clears there */
	memset(&e, 0, sizeof(e));
	rtw_sec_join_issued(&e);
	CHECK(!rtw_sec_setting_begin(&e, 1));
	s = rtw_sec_reset_queued(&e);
	CHECK(rtw_sec_join_asked(&e, 1));
	CHECK(!rtw_sec_reset_due(&e, s));
	/*
	 * Settings the live link takes for a join the user then asks for on
	 * another network (a key, then a set-SSID): the request ends the link
	 * itself, and says so first. The reset that end queues is void, and the
	 * join goes out on those settings.
	 */
	memset(&e, 0, sizeof(e));
	rtw_sec_join_issued(&e);
	CHECK(!rtw_sec_setting_begin(&e, 1));
	CHECK(!rtw_sec_setting_begin(&e, 1));
	rtw_sec_link_left(&e);
	s = rtw_sec_reset_queued(&e);
	CHECK(e.writes_open);
	CHECK(!rtw_sec_join_asked(&e, 1));
	CHECK(!rtw_sec_reset_due(&e, s));
	CHECK(!e.reset_owed);
	/* a join asked for on them makes them its own: a reset queued after that is void too */
	memset(&e, 0, sizeof(e));
	rtw_sec_join_issued(&e);
	CHECK(!rtw_sec_setting_begin(&e, 1));
	CHECK(!rtw_sec_join_asked(&e, 0));
	s = rtw_sec_reset_queued(&e);
	CHECK(!rtw_sec_reset_due(&e, s));
	/* a cfg80211 connect's writes are never a live link's */
	memset(&e, 0, sizeof(e));
	rtw_sec_join_issued(&e);
	CHECK(!rtw_sec_setting_begin(&e, 1));
	CHECK(!rtw_sec_connect_begin(&e));
	s = rtw_sec_reset_queued(&e);
	CHECK(e.writes_open);
	CHECK(!rtw_sec_reset_due(&e, s));

	/* with nothing written since the link ended, the user's join clears: the settings are the old link's */
	memset(&e, 0, sizeof(e));
	CHECK(!rtw_sec_setting_begin(&e, 0));
	rtw_sec_join_issued(&e);
	s = rtw_sec_reset_queued(&e);
	CHECK(rtw_sec_join_asked(&e, 1));

	/*
	 * A connect that gives up before its join (a setting is refused, the
	 * join cannot be started): no join will follow. Its writes are over
	 * and what it wrote goes, there and then.
	 */
	memset(&e, 0, sizeof(e));
	CHECK(!rtw_sec_connect_begin(&e));
	CHECK(rtw_sec_connect_abandoned(&e));
	CHECK(!e.writes_open && !e.reset_owed);
	/* once only, and not when no connect was writing */
	CHECK(!rtw_sec_connect_abandoned(&e));
	memset(&e, 0, sizeof(e));
	CHECK(!rtw_sec_connect_abandoned(&e));
	rtw_sec_join_issued(&e);
	CHECK(!rtw_sec_connect_abandoned(&e));
	/* a join the user asks for after it, with nothing written since, finds nothing of that connect to join on */
	memset(&e, 0, sizeof(e));
	CHECK(!rtw_sec_connect_begin(&e));
	s = rtw_sec_reset_queued(&e);		/* an older join's failure, inside the writes: void, owed */
	CHECK(rtw_sec_connect_abandoned(&e));
	CHECK(!e.reset_owed);
	CHECK(!rtw_sec_reset_due(&e, s));
	CHECK(!rtw_sec_join_asked(&e, 1));	/* cleared already */
	/* a reset queued after it is of nothing newer: it clears */
	memset(&e, 0, sizeof(e));
	CHECK(!rtw_sec_connect_begin(&e));
	CHECK(rtw_sec_connect_abandoned(&e));
	s = rtw_sec_reset_queued(&e);
	CHECK(rtw_sec_reset_due(&e, s));
	/* a setting written after it begins the next connect */
	CHECK(!rtw_sec_setting_begin(&e, 0));
	CHECK(e.writes_open);

	/*
	 * The join that was asked for finds no BSS and is never issued. It
	 * is the join the connect's settings waited for: the connect is over,
	 * and the reset its failure queues next is due.
	 */
	memset(&e, 0, sizeof(e));
	CHECK(!rtw_sec_connect_begin(&e));
	CHECK(!rtw_sec_join_asked(&e, 1));
	CHECK(!rtw_sec_join_asked(&e, 0));
	CHECK(rtw_sec_join_dropped(&e));
	CHECK(!e.writes_open);
	s = rtw_sec_reset_queued(&e);
	CHECK(rtw_sec_reset_due(&e, s));
	/* without it (as before) that reset was void and the settings stayed for a join with nothing written */
	memset(&e, 0, sizeof(e));
	CHECK(!rtw_sec_connect_begin(&e));
	CHECK(!rtw_sec_join_asked(&e, 1));
	s = rtw_sec_reset_queued(&e);
	CHECK(!rtw_sec_reset_due(&e, s));
	CHECK(!rtw_sec_join_asked(&e, 1));
	/*
	 * A newer connect has begun to write since the join was asked for
	 * (the old join's scan outlived the wait for its abort): the
	 * settings in place are the newer connect's and stay, open.
	 */
	memset(&e, 0, sizeof(e));
	CHECK(!rtw_sec_connect_begin(&e));
	CHECK(!rtw_sec_join_asked(&e, 1));
	CHECK(!rtw_sec_connect_begin(&e));
	CHECK(!rtw_sec_join_dropped(&e));
	CHECK(e.writes_open);
	/* and that connect's own join, once asked for, is the one that may be dropped */
	CHECK(!rtw_sec_join_asked(&e, 1));
	CHECK(rtw_sec_join_dropped(&e));
	/*
	 * A setting written after the join was asked for, while its scan runs
	 * (a key for the next network): it is a newer connect's. The number
	 * moves, once; the join that then finds no BSS leaves the settings in
	 * place, the ones written before the ask with them, and they go on
	 * waiting for the next join.
	 */
	memset(&e, 0, sizeof(e));
	CHECK(!rtw_sec_setting_begin(&e, 0));
	CHECK(!rtw_sec_join_asked(&e, 1));
	s2 = e.gen;
	CHECK(!rtw_sec_setting_begin(&e, 0));
	CHECK(e.gen == s2 + 1);
	CHECK(!rtw_sec_setting_begin(&e, 0));
	CHECK(e.gen == s2 + 1);
	s = rtw_sec_reset_queued(&e);		/* an older link's: void, as for any connect's writes */
	CHECK(!rtw_sec_join_dropped(&e));
	CHECK(e.writes_open);
	CHECK(!rtw_sec_reset_due(&e, s));
	/* the next join asked for is theirs, and it is the one that may be dropped */
	CHECK(!rtw_sec_join_asked(&e, 1));
	CHECK(rtw_sec_join_dropped(&e));
	CHECK(!e.writes_open);
	/* with no join asked for since the connect began, a setting moves nothing */
	memset(&e, 0, sizeof(e));
	CHECK(!rtw_sec_join_asked(&e, 1));
	CHECK(!rtw_sec_connect_begin(&e));
	s2 = e.gen;
	CHECK(!rtw_sec_setting_begin(&e, 0));
	CHECK(e.gen == s2);
	/* a join asked for on a link's own settings (a roam, a join with nothing written) has no connect to end */
	memset(&e, 0, sizeof(e));
	rtw_sec_join_issued(&e);
	CHECK(!rtw_sec_join_asked(&e, 0));
	CHECK(!rtw_sec_join_dropped(&e));
	/* nor has a join that was issued */
	memset(&e, 0, sizeof(e));
	CHECK(!rtw_sec_connect_begin(&e));
	CHECK(!rtw_sec_join_asked(&e, 1));
	rtw_sec_join_issued(&e);
	CHECK(!rtw_sec_join_dropped(&e));

	/*
	 * A key written on a live link, then a request that ends the link
	 * itself for a join (a reassociate, a mode change): said first, the
	 * reset the end queues is void and the key goes into the join. Not
	 * said, the reset is due and the join goes out with no key.
	 */
	memset(&e, 0, sizeof(e));
	CHECK(!rtw_sec_setting_begin(&e, 1));
	rtw_sec_link_left(&e);
	s = rtw_sec_reset_queued(&e);
	CHECK(!rtw_sec_reset_due(&e, s));
	CHECK(!rtw_sec_setting_begin(&e, 0));
	CHECK(!rtw_sec_join_asked(&e, 1));
	memset(&e, 0, sizeof(e));
	CHECK(!rtw_sec_setting_begin(&e, 1));
	s = rtw_sec_reset_queued(&e);
	CHECK(rtw_sec_reset_due(&e, s));

	/*
	 * What a join was asked for on (protected or open), and whether the
	 * settings its scan ends on are less than that.
	 */
	memset(&e, 0, sizeof(e));
	CHECK(!rtw_sec_join_lesser(&e, 0));	/* nothing asked yet */
	rtw_sec_join_prot_asked(&e, 1, 0);	/* asked open */
	CHECK(!rtw_sec_join_lesser(&e, 0));
	CHECK(!rtw_sec_join_lesser(&e, 1));	/* a key after it: more, not less */
	rtw_sec_join_prot_asked(&e, 1, 1);	/* asked protected */
	CHECK(!rtw_sec_join_lesser(&e, 1));	/* the key replaced by another */
	CHECK(rtw_sec_join_lesser(&e, 0));	/* encryption turned off, or a reset */
	rtw_sec_join_prot_asked(&e, 0, 0);	/* the driver asks again: it does not lower it */
	CHECK(rtw_sec_join_lesser(&e, 0));
	rtw_sec_join_prot_asked(&e, 1, 0);	/* the user asks again: what is asked now */
	CHECK(!rtw_sec_join_lesser(&e, 0));
	rtw_sec_join_prot_asked(&e, 0, 1);	/* the driver asks on protected settings: raised */
	CHECK(rtw_sec_join_lesser(&e, 0));
	CHECK(!rtw_sec_join_lesser(&e, 1));

	/*
	 * The join's command is issued in the same step that looks at the
	 * settings: on lesser ones it is not issued and nothing moves (the
	 * request that turned encryption off came after the scan's end looked,
	 * and before this); otherwise it is the issue rtw_sec_join_issued()
	 * makes, and a reset queued before it is void.
	 */
	{
		struct rtw_sec_epoch was, want;
		int ask, prot, owed, open;

		for (ask = 0; ask < 2; ask++)
			for (prot = 0; prot < 2; prot++)
				for (owed = 0; owed < 2; owed++)
					for (open = 0; open < 2; open++) {
						memset(&e, 0, sizeof(e));
						e.gen = 7 + ask + 2 * prot;
						e.reset_owed = owed;
						e.writes_open = open;
						rtw_sec_join_prot_asked(&e, 1, ask);
						was = e;
						want = e;
						rtw_sec_join_issued(&want);
						if (ask && !prot) {
							CHECK(!rtw_sec_join_issue(&e, prot));
							CHECK(!memcmp(&e, &was, sizeof(e)));
						} else {
							CHECK(rtw_sec_join_issue(&e, prot));
							CHECK(!memcmp(&e, &want, sizeof(e)));
							CHECK(!e.reset_owed && !e.writes_open && e.join_gen == e.gen);
						}
					}

		/* asked protected, a reset queued, encryption off at the issue: the reset stays due */
		memset(&e, 0, sizeof(e));
		rtw_sec_connect_begin(&e);
		rtw_sec_join_asked(&e, 1);
		rtw_sec_join_prot_asked(&e, 1, 1);
		CHECK(!rtw_sec_join_issue(&e, 0));
		CHECK(rtw_sec_join_dropped(&e));	/* it ends as a join with no BSS: its settings go */
		/* and the wait is over: the next link's reset is due, not stamped past */
		s = rtw_sec_reset_queued(&e);
		CHECK(rtw_sec_reset_due(&e, s));

		/* left waiting (the refused IBSS start that did not end its join), every later reset was void */
		memset(&e, 0, sizeof(e));
		rtw_sec_connect_begin(&e);
		rtw_sec_join_asked(&e, 1);
		rtw_sec_join_prot_asked(&e, 1, 1);
		CHECK(!rtw_sec_join_issue(&e, 0));
		s = rtw_sec_reset_queued(&e);
		CHECK(!rtw_sec_reset_due(&e, s));
		CHECK(!rtw_sec_join_asked(&e, 1));	/* nor did the user's next join clear what it left */
	}

	/* the number wraps without losing its meaning */
	memset(&e, 0, sizeof(e));
	e.gen = 0xffffffffu;
	s = rtw_sec_reset_queued(&e);
	CHECK(s == 0xffffffffu);
	CHECK(rtw_sec_connect_begin(&e));
	CHECK(e.gen == 0);
	CHECK(!rtw_sec_reset_due(&e, s));
	/* in the connect's window the stamp is the number before the wrap: past */
	s = rtw_sec_reset_queued(&e);
	CHECK(s == 0xffffffffu);
	CHECK(!rtw_sec_reset_due(&e, s));
	rtw_sec_join_issued(&e);
	s = rtw_sec_reset_queued(&e);
	CHECK(rtw_sec_reset_due(&e, s));
}

/*
 * Random sequences against a model that keeps the history instead of a
 * number: every queued reset remembers how many times the settings had
 * changed hands, and may clear only if that count is still the same.
 */
#define MAX_PENDING 8

static u32 rnd_state = 0x1234567u;

static u32 rnd(void)
{
	rnd_state ^= rnd_state << 13;
	rnd_state ^= rnd_state >> 17;
	rnd_state ^= rnd_state << 5;
	return rnd_state;
}

static void test_random(unsigned long rounds)
{
	struct rtw_sec_epoch e;
	u32 stamp[MAX_PENDING];
	unsigned long hands_at[MAX_PENDING], hands = 0, join_hands = 0, ask_hands = 0;
	int void_at[MAX_PENDING];	/* queued while a connect's settings waited for their join */
	int pending = 0, owed = 0, writes = 0, wlive = 0, by_user, live;
	unsigned long r;

	memset(&e, 0, sizeof(e));
	e.gen = rnd();
	e.join_gen = e.gen;
	e.ask_gen = e.gen;

	for (r = 0; r < rounds; r++) {
		switch (rnd() % 11) {
		case 0: /* a disconnect queues a reset */
			if (pending == MAX_PENDING)
				break;
			stamp[pending] = rtw_sec_reset_queued(&e);
			if (wlive) {
				/* the live link's own writes end with it */
				writes = 0;
				wlive = 0;
			}
			hands_at[pending] = hands;
			void_at[pending] = writes;
			pending++;
			owed = 1;
			break;
		case 1: /* the oldest queued reset runs */
			if (!pending)
				break;
			if (hands_at[0] == hands && !void_at[0]) {
				CHECK(rtw_sec_reset_due(&e, stamp[0]));
				owed = 0;
			} else {
				CHECK(!rtw_sec_reset_due(&e, stamp[0]));
			}
			pending--;
			memmove(stamp, stamp + 1, pending * sizeof(stamp[0]));
			memmove(hands_at, hands_at + 1, pending * sizeof(hands_at[0]));
			memmove(void_at, void_at + 1, pending * sizeof(void_at[0]));
			break;
		case 2: /* a connect begins to write */
			CHECK(rtw_sec_connect_begin(&e) == owed);
			owed = 0;
			writes = 1;
			wlive = 0;
			hands++;
			break;
		case 3: /* a join is asked for, by the user or by the driver */
		case 6:
			by_user = rnd() & 1;
			CHECK(rtw_sec_join_asked(&e, by_user) == (by_user && owed && !writes));
			owed = 0;
			wlive = 0;
			hands++;
			ask_hands = hands;
			break;
		case 8: /* the connect gives up before its join */
			CHECK(rtw_sec_connect_abandoned(&e) == writes);
			if (writes) {
				owed = 0;
				writes = 0;
				wlive = 0;
			}
			break;
		case 9: /* the join that was asked for finds no BSS */
			CHECK(rtw_sec_join_dropped(&e) == (writes && ask_hands == hands));
			if (writes && ask_hands == hands) {
				owed = 0;
				writes = 0;
				wlive = 0;
			}
			break;
		case 4: /* a join is issued */
			rtw_sec_join_issued(&e);
			owed = 0;
			writes = 0;
			wlive = 0;
			hands++;
			join_hands = hands;
			break;
		case 7: /* one setting is written by a request of its own, maybe on a live link */
			live = rnd() & 1;
			CHECK(rtw_sec_setting_begin(&e, live) == (writes ? 0 : owed && !live));
			if (!writes) {
				owed = 0;
				writes = 1;
				wlive = live;
				hands++;
			} else if (ask_hands == hands) {
				/* the first setting after a join was asked for: a newer connect's */
				hands++;
			}
			break;
		case 10: /* the user's join request ends the live link itself */
			rtw_sec_link_left(&e);
			wlive = 0;
			break;
		case 5: /* the issued join could not start */
			if (join_hands == hands) {
				CHECK(rtw_sec_join_failed_due(&e));
				owed = 0;
			} else {
				CHECK(!rtw_sec_join_failed_due(&e));
			}
			break;
		}
		CHECK(e.reset_owed == owed);
		CHECK(e.writes_open == writes);
		CHECK(e.writes_live == wlive);
	}
}

int main(void)
{
	test_fixed();
	test_random(2000000);

	printf("%lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}

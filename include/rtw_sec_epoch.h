/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __RTW_SEC_EPOCH_H__
#define __RTW_SEC_EPOCH_H__

/*
 * Whose settings an interface's security state holds.
 *
 * A link that ends has its security state reset, but not on the spot: the
 * reset is a command of its own, queued to the command thread behind what
 * that thread still has to do for the old link. A connect does not wait for
 * that command. It writes the next association's settings (WPA
 * version, AKM, ciphers, the RSN element) into the same state, and a reset
 * that runs after those writes clears them: the join goes out as an open
 * association and a protected AP refuses it.
 *
 * So the state carries a number that moves whenever its settings change
 * hands, and a queued reset carries the number it was queued under. When its
 * turn comes it clears the state only if the number has not moved.
 *
 * The number moves in two places:
 *
 * - A connect begins to write (rtw_sec_connect_begin()). The state is
 *   nobody's at that point, so a reset that is still owed runs right there,
 *   before the first write, instead of after it.
 *   Where the settings come one request at a time (WEXT), the first of
 *   them is that beginning (rtw_sec_setting_begin()).
 * - A join is asked for or issued on the settings in place
 *   (rtw_sec_join_asked(), rtw_sec_join_issued()). A disconnect that is part
 *   of such a join (the station was still linked) has queued its reset after
 *   the settings were written; that reset is void, and the join goes out on
 *   the state a roam joins on: settings kept, and the join itself starts
 *   over what it starts over for a roam (rtw_joinbss_update_stainfo(): the
 *   group key, TKIP key and group handshake flags of an 802.1X association;
 *   not the management group key's).
 *
 * From the connect's first write until its join is issued, the settings in
 * place wait for that join (writes_open), and two more rules follow:
 *
 * - A reset queued in that time ends an older link or join, not this one
 *   (a join that outlived the wait for its abort, and timed out since). It
 *   is stamped with a number that is already past, so it clears nothing
 *   whenever its turn comes. It stays owed for the next connect to begin
 *   with.
 * - A connect that never gets to its join does not leave its settings
 *   waiting: where it gives up, they are cleared and the wait ends
 *   (rtw_sec_connect_abandoned(), and rtw_sec_join_dropped() when the join
 *   it asked for finds no BSS). Left open, the wait made every later reset
 *   void, and a join the user then asked for with nothing written went out
 *   on what that connect had got to write. A setting written after the
 *   join was asked for is a newer connect's, not that one's: it moves the
 *   number, and the join that finds no BSS then leaves the settings to wait
 *   for the next join. Cleared, they were half the next network's, and that
 *   network was joined without them.
 * - A reset owed when the user asks for a join outside that time (a
 *   set-SSID or set-BSSID request with no connect before it) is of a link
 *   that ended with nothing written since: the settings in place are the
 *   old link's. It runs there and then instead of being void. A join the
 *   driver asks for itself, a roam or the next try after a timeout, is on
 *   the settings of the link it tries to keep and never clears them.
 *
 * An access point or ad hoc network the interface starts counts as a join
 * issued: its settings are in use from the start command on.
 *
 * All under the interface's security_key_mutex.
 */
struct rtw_sec_epoch {
	u32 gen;	/* moves when the settings change hands */
	u32 join_gen;	/* gen when the last join was issued */
	u32 ask_gen;	/* gen when the last join was asked for */
	u8 reset_owed;	/* a reset was queued and has not run */
	u8 writes_open;	/* a connect has begun to write and its join is not issued yet */
	u8 writes_live;	/* those writes began on a live link, and no join was asked for on them */
	u8 ask_prot;	/* the last join was asked for on protected settings */
};

/* a disconnect queues the reset: returns the number its command carries */
static inline u32 rtw_sec_reset_queued(struct rtw_sec_epoch *e)
{
	if (e->writes_live) {
		/* the live link's own settings: they end with it (rtw_sec_setting_begin()) */
		e->writes_open = 0;
		e->writes_live = 0;
	}
	e->reset_owed = 1;
	return e->writes_open ? e->gen - 1 : e->gen;
}

/* the queued reset's turn has come: whether it clears the state */
static inline int rtw_sec_reset_due(struct rtw_sec_epoch *e, u32 stamp)
{
	if (stamp != e->gen)
		return 0;
	e->reset_owed = 0;
	return 1;
}

/* a connect is about to write the next association's settings: whether the state is cleared first */
static inline int rtw_sec_connect_begin(struct rtw_sec_epoch *e)
{
	int owed = e->reset_owed;

	e->reset_owed = 0;
	e->writes_open = 1;
	e->writes_live = 0;
	e->gen++;
	return owed;
}

/*
 * One setting of the next association is written by a request of its own
 * (the WEXT handlers: a request per setting, and none that says "connect").
 * The first one begins the connect, as above. Those after it, until the
 * join, are the same connect's: a reset that came to be owed between them
 * ends an older link (rtw_sec_reset_queued() stamped it past), and to run
 * it here would clear what the first ones wrote. Returns whether the state
 * is cleared first.
 *
 * live: the interface has a link up (a WEP key a dynamic WEP rekey or the
 * user sets on it). Its settings are in use: a reset owed then ends an older
 * link or join, never this one, and it is void instead of run, or it would
 * clear the live link's WEP and group keys under it.
 *
 * Whose such a setting is, the live link's (a rekey) or a next connect's (a
 * key, then a join to another BSS), only what follows tells. Until a join
 * is asked for on it, it is the live link's (writes_live): when that link
 * ends with no join (lost, or the user disconnects), its reset is due and
 * the writes end with it. Left waiting, the link's own reset was void and
 * every setting after it was the same connect's, so the reset never ran and
 * the link's keys went into the next association. A join request that ends
 * the live link itself says so first (rtw_sec_link_left()).
 */
static inline int rtw_sec_setting_begin(struct rtw_sec_epoch *e, int live)
{
	int owed;

	if (e->writes_open) {
		/*
		 * The first setting after a join was asked for, before that
		 * join is issued, is a newer connect's: the next network's,
		 * written while the asked join's scan runs. The number moves,
		 * so that a join that then finds no BSS does not take these
		 * settings for its own and clear them (rtw_sec_join_dropped()).
		 * Nothing is cleared here: what was written before the ask
		 * stays, as one connect's writes.
		 */
		if (e->ask_gen == e->gen)
			e->gen++;
		return 0;
	}
	owed = rtw_sec_connect_begin(e);
	e->writes_live = !!live;
	return owed && !live;
}

/*
 * The user asks for a join that ends the live link first (a set-SSID or
 * set-BSSID request for another network): what was written on that link is
 * the join's, and the reset its end queues is void, as for any connect's
 * writes.
 */
static inline void rtw_sec_link_left(struct rtw_sec_epoch *e)
{
	e->writes_live = 0;
}

/*
 * A join is asked for on the settings in place, by the user or by the driver
 * itself: a reset queued before is void. Returns whether the state is
 * cleared first (the user asks, and what is owed is of a link that ended
 * with nothing written since).
 */
static inline int rtw_sec_join_asked(struct rtw_sec_epoch *e, int by_user)
{
	int clear = by_user && e->reset_owed && !e->writes_open;

	e->reset_owed = 0;
	e->writes_live = 0;
	e->gen++;
	e->ask_gen = e->gen;
	return clear;
}

/*
 * What the join just asked for is asked on: whether the settings in place
 * are protected (prot: encryption is set). The user's request says what the
 * join is. A join the driver asks for again (a roam, the next try after a
 * timeout) is on the settings of the link it keeps: it may raise this,
 * never lower it.
 */
static inline void rtw_sec_join_prot_asked(struct rtw_sec_epoch *e, int by_user, int prot)
{
	if (by_user)
		e->ask_prot = !!prot;
	else
		e->ask_prot |= !!prot;
}

/*
 * The scan of an asked join has ended, and the join is about to be made on
 * the settings in place: whether they are less than what it was asked for
 * on (protected then, open now). With the legacy ioctls the settings are
 * written one request at a time, and a request that turns encryption off,
 * or a reset, while the scan runs would have the join go out open, to an
 * open BSS of the same name. Such a join is not made: it ends as one that
 * finds no BSS, and the user asks again on the settings now in place.
 */
static inline int rtw_sec_join_lesser(const struct rtw_sec_epoch *e, int prot)
{
	return e->ask_prot && !prot;
}

/* the join command is issued: a reset queued before is void, and the join is remembered */
static inline void rtw_sec_join_issued(struct rtw_sec_epoch *e)
{
	e->reset_owed = 0;
	e->writes_open = 0;
	e->writes_live = 0;
	e->gen++;
	e->join_gen = e->gen;
}

/*
 * The command of a join that was asked for is about to be issued on the
 * settings in place (prot: encryption is set): it is not, when they are less
 * than what the join was asked for on (rtw_sec_join_lesser()). The scan's
 * end asks that too, but before the BSS is chosen: a request that turns
 * encryption off between that look and the issue had the join choose an open
 * BSS of the same name and go out open. The look and the issue are one step
 * of the caller's hold here. Returns whether the join is issued; one that is
 * not leaves the state as it was, for the caller to end as a join with no
 * BSS.
 */
static inline int rtw_sec_join_issue(struct rtw_sec_epoch *e, int prot)
{
	if (rtw_sec_join_lesser(e, prot))
		return 0;
	rtw_sec_join_issued(e);
	return 1;
}

/*
 * The join that was issued could not start: whether the state is still that
 * join's to clear (no connect has begun and no join was asked for since).
 */
static inline int rtw_sec_join_failed_due(struct rtw_sec_epoch *e)
{
	if (e->join_gen != e->gen)
		return 0;
	e->reset_owed = 0;
	return 1;
}

/*
 * The connect whose settings wait for their join gives up: a setting was
 * refused, the join could not be started, the user took the request back,
 * or the AP the settings were for stops before its start came
 * (stop_ap_mode(), which clears them whole itself). No join will follow,
 * so its writes are over, and what it wrote is
 * nobody's. Returns whether the state is cleared, there and then: no reset
 * is queued for a connect that never had a link, and one queued for an
 * older link meanwhile was stamped past.
 */
static inline int rtw_sec_connect_abandoned(struct rtw_sec_epoch *e)
{
	if (!e->writes_open)
		return 0;
	e->writes_open = 0;
	e->writes_live = 0;
	e->reset_owed = 0;
	return 1;
}

/*
 * The join that was asked for ends before it is issued: there is no BSS to
 * join. When it is the join the settings in place wait for, their connect
 * is over like one that gave up. When a newer connect has begun to write
 * since this join was asked for (the old join's scan outlived the wait for
 * its abort), or a setting was written since (rtw_sec_setting_begin()), the
 * settings are the newer one's, and they stay and go on waiting. Returns
 * whether the state is cleared.
 */
static inline int rtw_sec_join_dropped(struct rtw_sec_epoch *e)
{
	if (e->ask_gen != e->gen)
		return 0;
	return rtw_sec_connect_abandoned(e);
}

#endif /* __RTW_SEC_EPOCH_H__ */

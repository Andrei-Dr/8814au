/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __RTW_PMF_H__
#define __RTW_PMF_H__

/*
 * Management frame protection (802.11w): the rules that are plain logic,
 * apart from the frames and the timers, so that a user-space test can run
 * them as the module has them (tools/pmf-test).
 */

/*
 * Whether a received management frame is held to the protection rules at
 * all: an unprotected deauthentication, disassociation or robust action
 * frame of a peer is then refused, a protected one decrypted, a
 * group-addressed one verified with the BIP key.
 *
 * bip_key: a BIP key (IGTK) is installed. mfp_peer: the frame comes from a
 * station entry marked as protecting management frames (WLAN_STA_MFP): an
 * AP marks a station by the association request it accepted, a station
 * marks its AP by a key of the association: the management group key, or
 * the pairwise key where the connect request required protection of the
 * BSS it names and user space's own side shows it negotiated
 * (rtw_pmf_sta_mark(), below). peer_keyed: that entry's pairwise key is
 * installed.
 *
 * The rules hold from the BIP key on, and also for a marked peer with its
 * pairwise key when no BIP key is in: an AP's station is marked before any
 * BIP key need be there, a station's AP can be marked by its pairwise key
 * ahead of the BIP key or with none to come, and a station's BIP key can
 * be taken away while the association it marked goes on. Asking for the
 * BIP key alone left such a link without any of the rules, its unicast
 * frames included, which the pairwise key protects.
 *
 * With neither, nothing is checked, as before: a frame with the Protected
 * bit can be a shared-key authentication frame of a network without
 * protection, and its handler decrypts it.
 */
static inline int rtw_pmf_rx_checked(int bip_key, int mfp_peer, int peer_keyed)
{
	return bip_key || (mfp_peer && peer_keyed);
}

/*
 * A group-addressed robust frame of a protecting peer is verified with the
 * BIP key and its packet number. Where the rules hold without a BIP key
 * there is nothing to verify it with: it is refused, not checked against
 * the empty key slot.
 */
static inline int rtw_pmf_bip_verifiable(int bip_key)
{
	return bip_key != 0;
}

/*
 * Whether a group-addressed robust frame the driver sends is protected
 * (rtw_mgmt_xmitframe_coalesce()): from the BIP key on, as a receiver
 * verifies it. Every other one goes as given.
 *
 * The Action categories with group addressed privacy (IEEE Std 802.11-2020
 * 9.4.1.11, Table 9-51: Mesh and Multihop, CATEGORY_IS_GROUP_PRIVACY()) are
 * a mesh's frames, encrypted with its group key, not BIP: a mesh vif
 * protects them whatever the BIP key. A vif that is not a mesh protects them
 * as any other robust frame, from the BIP key on (then with its group key,
 * as before b8c3859e); without one they go as given, as they did.
 *
 * group_privacy: an Action frame of such a category. mesh: the vif is a
 * mesh. bip_key: a BIP key (IGTK) is installed.
 *
 * The sender asks before it allocates or takes the key lock: a frame that
 * goes as given cannot be dropped on either.
 */
static inline int rtw_pmf_tx_group_protected(int group_privacy, int mesh, int bip_key)
{
	return (group_privacy && mesh) || bip_key;
}

/*
 * A station's record that the association with its AP protects management
 * frames (WLAN_STA_MFP of the AP's entry; mfp_peer above, and what the
 * station's own unicast robust frames are encrypted by): what moves it.
 *
 * It is decided by a key, never by an element. The management group key
 * (IGTK) is the one key a handshake delivers only when both ends agreed on
 * protection, and it arrives inside a message the pairwise key has verified.
 * What a beacon or a probe response advertises proves nothing: anyone can
 * send one in the AP's name, with or without the capability, and the entry
 * of the scan takes it.
 *
 * mark: the record as it is. own_mfp: this station takes part (the RSN
 * element it associates with says so). peer_keyed: the pairwise key of this
 * association is installed. required: the connect request that asked for
 * this association required protection of the BSS it named
 * (rtw_pmf_sta_required()). negotiated: user space's own side shows that
 * protection was negotiated for this association
 * (rtw_pmf_sta_negotiated()).
 *
 * RTW_PMF_STA_ASSOC, an association begins (a first join, a reassociation,
 * a roam the driver makes by itself): clear, whatever the association
 * before left, and whatever keys of it are still in their slots.
 * RTW_PMF_STA_REQUIRED, the join is the one a connect request asked for
 * with protection required, to the BSS it named
 * (rtw_pmf_connect_required()): the mark does not move, the word is kept.
 * RTW_PMF_STA_CIPHER, the RSN element of that request names a management
 * group cipher: the mark does not move, that is kept.
 * RTW_PMF_STA_PTK, user space hands the pairwise key of the association
 * over: set, if this station takes part, the request required protection
 * and user space's own side shows that protection was negotiated. The
 * request is user space's own decision for one BSS, and the pairwise key
 * is its proof: a supplicant that requires protection installs that key
 * only once a message the key verified has confirmed the RSN element it
 * decided on. So a link whose handshake hands no management group key over
 * is marked as well, and no frame passes between the two keys. The word
 * alone does not mark: a supplicant may say "required" of an AP it
 * negotiated no protection with (one whose element sets the required bit
 * without the capable bit), and such a link runs without protection, as
 * its AP does.
 * RTW_PMF_STA_IGTK, user space hands a management group key over: set, if
 * this station takes part and the association has its pairwise key. A
 * set-key request names no association; the pairwise key is what ties it to
 * this one. A join forgets the pairwise key of the association before, so a
 * management group key that is handed over late for the AP that was left (a
 * group rekey that crossed a roam the driver made by itself) finds none and
 * marks nothing.
 *
 * Nothing else moves it: once set it stays until the association ends. A
 * group rekey hands over the next key and finds the mark set; no key that
 * is taken away clears it.
 *
 * Where the mark is clear the AP's management frames are taken as those of
 * a link without protection. That is so on an association no connect
 * request required protection of (a roam the driver makes by itself, a
 * request that names no BSS, user space that does not say): between the
 * pairwise key and the management group key of a first handshake; for good
 * on a link whose handshake delivers no management group key the driver
 * takes; and, with a supplicant that hands the management group key over
 * ahead of the pairwise key, until the first group rekey of the link.
 * And on one a request did require protection of: for good where its RSN
 * element names no management group cipher and no management group key is
 * handed over.
 *
 * A limit: a management group key handed over for the association before
 * once this one has its pairwise key cannot be told from this one's. Nor
 * can one handed over between this one's join and its pairwise key: it
 * counts as showing that protection was negotiated for this one.
 */
enum rtw_pmf_sta_event {
	RTW_PMF_STA_ASSOC,
	RTW_PMF_STA_REQUIRED,
	RTW_PMF_STA_CIPHER,
	RTW_PMF_STA_IGTK,
	RTW_PMF_STA_PTK,
};

static inline int rtw_pmf_sta_mark(int mark, enum rtw_pmf_sta_event event, int own_mfp, int peer_keyed, int required, int negotiated)
{
	if (event == RTW_PMF_STA_ASSOC)
		return 0;
	if (event == RTW_PMF_STA_IGTK && own_mfp && peer_keyed)
		return 1;
	if (event == RTW_PMF_STA_PTK && own_mfp && peer_keyed && required && negotiated)
		return 1;
	return mark != 0;
}

/*
 * What the connect request said of an association, kept with the AP's entry
 * beside the mark and moved by the same events. It is of one association:
 * every join forgets it, and only the event of a request's own join sets it
 * again. Kept from the AP that was left, it would mark the next AP by its
 * pairwise key whether that AP protects or not, and the frames of an honest
 * link would be refused.
 */
static inline int rtw_pmf_sta_required(int kept, enum rtw_pmf_sta_event event)
{
	switch (event) {
	case RTW_PMF_STA_ASSOC:
		return 0;
	case RTW_PMF_STA_REQUIRED:
		return 1;
	default:
		return kept != 0;
	}
}

/*
 * Whether user space's own side shows that management frame protection was
 * negotiated for an association, kept with the AP's entry beside what the
 * connect request said and moved by the same events. Two things show it,
 * neither of them an element the driver's scan holds (what user space took
 * from scan results of its own is its to verify before it hands the
 * pairwise key over): the RSN element of the
 * connect request, which user space built for this association, names a
 * management group cipher (RTW_PMF_STA_CIPHER); or user space handed a
 * management group key over in this association (RTW_PMF_STA_IGTK), which
 * a supplicant that hands that key over ahead of the pairwise key has done
 * by the time the pairwise key comes. The join forgets it with the mark it
 * clears (RTW_PMF_STA_ASSOC); a fast transition, whose reassociation
 * response settles the mark, leaves it and what the request said as they
 * are.
 */
static inline int rtw_pmf_sta_negotiated(int kept, enum rtw_pmf_sta_event event)
{
	switch (event) {
	case RTW_PMF_STA_ASSOC:
		return 0;
	case RTW_PMF_STA_CIPHER:
	case RTW_PMF_STA_IGTK:
		return 1;
	default:
		return kept != 0;
	}
}

/*
 * Whether a join that completed is the one a connect request asked for with
 * protection required. req_waits: a connect request waits for its answer;
 * it is in place from the connect operation until the result of its join is
 * reported, so a join the driver starts later by itself finds none.
 * req_required: that request required protection and named a BSS; one that
 * names none leaves the choice of the BSS to the driver, and what user
 * space knew of another BSS says nothing of the one chosen. bssid_same: the
 * BSS that was joined is the one it named. roaming: the driver is on a roam
 * of its own.
 */
static inline int rtw_pmf_connect_required(int req_waits, int req_required, int bssid_same, int roaming)
{
	return req_waits && req_required && bssid_same && !roaming;
}

/*
 * The SA Query procedure with one station (802.11-2020 11.13): asked "are
 * you still associated with me" in a protected request, the peer answers
 * with the transaction identifier of the request. It runs when something
 * unprotected claims the association is over (a station that receives an
 * unprotected deauthentication or disassociation with a "not associated"
 * reason; an AP that gets an authentication frame or an association request
 * from a station it has keys with). An answer proves the claim wrong and
 * stops the timer that would end the association.
 *
 * The identifiers of the requests are kept as they went out, and a response
 * is the answer only if it carries one of them: any SA Query response used
 * to stop the timer, whatever it answered.
 *
 * A request is sent every RTW_SA_QUERY_RETRY_MS until an answer to any of
 * them arrives, RTW_SA_QUERY_TRIES of them in all: the retry timeout (201
 * TU) within the maximum timeout (1000 TU) of 802.11, a TU taken as a
 * millisecond. One request and a second of waiting, as it was, ended the
 * association over one exchange that did not get through. A cause that
 * comes while a procedure runs starts no second one: each used to send its
 * own request and push the timeout out again.
 *
 * The caller serializes these (the station entry's lock) and tells whether
 * the requests are of the association the station has now (live): the
 * entry outlives associations, and the requests of an earlier one are
 * forgotten without a word.
 */
#define RTW_SA_QUERY_RETRY_MS	201
#define RTW_SA_QUERY_TRIES	5
/*
 * While transmission is not handed back to the interface's operating channel
 * (a scan holds the radio), the retry timer neither sends a request nor ends
 * the association: it waits, and a request's retry interval counts on the
 * channel only (sa_query_timer_hdl()). For at most this long from the
 * procedure's first request, longer than a scan of both bands takes at the
 * driver's dwell times; held for longer, the procedure is abandoned with no
 * verdict, since the peer was not asked.
 */
#define RTW_SA_QUERY_DEFER_MAX_MS	10000
/*
 * One procedure ends no later than this after its first request, or after
 * the radio's last return to the operating channel when that came later
 * (the time away is not charged): every arm of its retry timer on the
 * channel is cut to the time left (rtw_sa_query_cap()). A station that
 * never dozes is not touched (RTW_SA_QUERY_TRIES retry intervals,
 * 1005 ms). A dozing station's waits are longer (rtw_sa_query_wait()), but
 * four of its tries end by 4 x (410 + 201) = 2444 ms at the most: only the
 * fifth is ever cut short, and the verdict comes at the deadline. An AP
 * refuses the association request of a station whose association is
 * protected and starts the procedure (OnAssocReq()), with an association
 * comeback time of 3000 (issue_asocrsp()); read as milliseconds, the
 * smaller reading, the procedure has ended 500 ms before the station comes
 * back (the BUILD_BUG_ON() in rtw_sa_query_arm_ms()).
 */
#define RTW_SA_QUERY_DEADLINE_MS	2500

struct rtw_sa_query {
	u16 tid[RTW_SA_QUERY_TRIES];	/* of the requests out, in the frame's byte order */
	u8 sent;			/* how many of them; 0: no procedure runs */
	u8 owed;			/* the newest of them waits for its station to wake (rtw_sa_query_park()) */
};

/* what the retry timer finds when it fires */
enum rtw_sa_query_due {
	RTW_SA_QUERY_IDLE,	/* no procedure: answered meanwhile, or one of an earlier association */
	RTW_SA_QUERY_RESEND,	/* another request is due */
	RTW_SA_QUERY_TIMEOUT,	/* every request went unanswered: the association is over */
};

/* the procedure is over, or never ran: nothing is out, nothing is owed */
static inline void rtw_sa_query_end(struct rtw_sa_query *q)
{
	q->sent = 0;
	q->owed = 0;
}

/* a cause for a query: 1 if a procedure starts with it, 0 if one runs already */
static inline int rtw_sa_query_begin(struct rtw_sa_query *q, int live)
{
	if (live && q->sent)
		return 0;
	rtw_sa_query_end(q);
	return 1;
}

/*
 * A request was due and could not be sent: it counts as one of the tries,
 * so that the procedure still comes to its end, and has no identifier of
 * its own.
 */
static inline void rtw_sa_query_missed(struct rtw_sa_query *q)
{
	if (q->sent && q->sent < RTW_SA_QUERY_TRIES) {
		q->tid[q->sent] = q->tid[q->sent - 1];
		q->sent++;
	}
}

/*
 * The retry timer has been stopped for an answer, and its handler waited
 * for. While the response was being taken, that handler may have been
 * sending the next request on another CPU: the request puts itself on
 * record and arms the timer again, and the stop that waits for the handler
 * then takes that timer away. A request on record with no timer behind it
 * would hold off every later procedure of the association
 * (rtw_sa_query_begin()). The procedure is answered and over: nothing is
 * asked, whatever was put on record meanwhile.
 *
 * What is on record then is the answered procedure's, never a new one's: a
 * cause is a received frame (validate_mgmt_protect(), OnAuth(),
 * OnAssocReq()), as the answer is (OnAction_sa_query()), and the receive
 * path handles its frames one at a time, so no cause starts a procedure
 * between the answer and this step. tools/pmf-test holds the callers to that; a cause handled
 * anywhere else needs more than this step (a count of the causes, taken
 * with the answer).
 */
static inline void rtw_sa_query_settled(struct rtw_sa_query *q)
{
	rtw_sa_query_end(q);
}

/* the retry timer fired; a timeout ends the procedure */
static inline enum rtw_sa_query_due rtw_sa_query_expired(struct rtw_sa_query *q, int live)
{
	if (!live)
		rtw_sa_query_end(q);
	if (!q->sent)
		return RTW_SA_QUERY_IDLE;
	if (q->sent < RTW_SA_QUERY_TRIES)
		return RTW_SA_QUERY_RESEND;
	rtw_sa_query_end(q);
	return RTW_SA_QUERY_TIMEOUT;
}

/* a request went out with this identifier; more than the table holds, and the oldest is forgotten */
static inline void rtw_sa_query_sent(struct rtw_sa_query *q, int live, u16 tid)
{
	u8 i;

	if (!live)
		rtw_sa_query_end(q);
	if (q->sent == RTW_SA_QUERY_TRIES) {
		for (i = 1; i < RTW_SA_QUERY_TRIES; i++)
			q->tid[i - 1] = q->tid[i];
		q->sent--;
	}
	q->tid[q->sent++] = tid;
}

/* a response arrived: 1 if it answers one of the requests, and then nothing is asked any more */
static inline int rtw_sa_query_answer(struct rtw_sa_query *q, int live, u16 tid)
{
	u8 i;

	if (!live)
		rtw_sa_query_end(q);
	for (i = 0; i < q->sent; i++) {
		if (q->tid[i] == tid) {
			rtw_sa_query_end(q);
			return 1;
		}
	}
	return 0;
}

/*
 * An AP's request to a station in power save (issue_action_SA_Query()) is
 * not sent while the station dozes: it would be lost, and five of them,
 * one retry interval apart, ended a dozing station's association. It is
 * put on record as one that went out, the station is told in the TIM, and
 * the mark says that it is owed: it goes out when the station polls,
 * triggers a service period or wakes (rtw_sa_query_release()), with the
 * identifier of the newest request on record. Every end of the procedure
 * clears the mark (rtw_sa_query_end()).
 */
static inline void rtw_sa_query_park(struct rtw_sa_query *q, int live, u16 tid)
{
	rtw_sa_query_sent(q, live, tid);
	q->owed = 1;
}

/* the station polls, triggers or wakes: 1 and the identifier to send when a request is owed */
static inline int rtw_sa_query_take(struct rtw_sa_query *q, int live, u16 *tid)
{
	if (!live)
		rtw_sa_query_end(q);
	if (!q->owed || !q->sent) {
		q->owed = 0;
		return 0;
	}
	q->owed = 0;
	*tid = q->tid[q->sent - 1];
	return 1;
}

/* the request taken could not be sent: it is owed again while the procedure runs */
static inline void rtw_sa_query_owe_again(struct rtw_sa_query *q)
{
	q->owed = q->sent != 0;
}

/*
 * 1 while a request is owed to the station: the TIM bit that told it of
 * the request is not cleared then (rtw_sa_query_owes()). A look only,
 * unlike rtw_sa_query_take(): it changes nothing, and a request of an
 * earlier association is not owed.
 */
static inline int rtw_sa_query_is_owed(const struct rtw_sa_query *q, int live)
{
	return live && q->owed && q->sent;
}

/*
 * The wait for an answer to a request (ms): RTW_SA_QUERY_RETRY_MS, and
 * while the request is owed to a dozing station a fifth of the time that
 * station may doze, if that is longer. That time is its listen interval in
 * beacon intervals, as its association request gave it, capped at
 * 2000 TU: at most 410 ms, whatever the station claims. A request that
 * goes out at the end of that wait (rtw_sa_query_release()) then has the
 * retry interval for its answer; the procedure's deadline
 * (RTW_SA_QUERY_DEADLINE_MS) cuts its fifth try short when every earlier
 * one took both whole. The interval is read as at least 1 (a claim of 0 gets the
 * wait of the shortest doze), the beacon interval too. Doze time counts:
 * a station told in the TIM that does not answer in that time has had
 * its chance. u32 only: the build of a 32-bit kernel has no 64-bit
 * division.
 */
static inline u32 rtw_sa_query_wait(int owed, u16 listen_interval, u16 beacon_interval)
{
	u32 li = listen_interval ? listen_interval : 1;
	u32 bi = beacon_interval ? beacon_interval : 1;
	u32 tu, ms;

	if (!owed)
		return RTW_SA_QUERY_RETRY_MS;
	tu = li * bi;	/* two u16: no overflow */
	if (tu > 2000)
		tu = 2000;
	/* a fifth of tu TU, rounded up: one TU is 1024 microseconds */
	ms = (tu * 1024 + 4999) / 5000;
	return ms > RTW_SA_QUERY_RETRY_MS ? ms : RTW_SA_QUERY_RETRY_MS;
}

/*
 * How far into its deadline a procedure is (ms): the time since its first
 * request (since_ms) or since the radio's last return to the operating
 * channel (back_ms), whichever is shorter. A negative time could not be
 * read and is not taken; with neither read, the result is negative.
 */
static inline s32 rtw_sa_query_elapsed(s32 since_ms, s32 back_ms)
{
	if (back_ms >= 0 && (since_ms < 0 || back_ms < since_ms))
		return back_ms;
	return since_ms;
}

/*
 * An arm of the retry timer for ms, elapsed ms into the procedure's
 * deadline: no later than the deadline, 0 when it has passed. An elapsed
 * time that could not be read cuts nothing.
 */
static inline u32 rtw_sa_query_cap(u32 ms, s32 elapsed)
{
	u32 left;

	if (elapsed < 0)
		return ms;
	if ((u32)elapsed >= RTW_SA_QUERY_DEADLINE_MS)
		return 0;
	left = RTW_SA_QUERY_DEADLINE_MS - (u32)elapsed;
	return ms < left ? ms : left;
}

/*
 * Whether an unprotected deauthentication or disassociation from a peer
 * whose link protects its management frames starts the SA Query procedure
 * (validate_mgmt_protect()). The frame is refused either way. Its reason
 * can say that the sender holds no association with this device (6: a
 * class 2 frame from a station that is not authenticated; 7: a class 3
 * frame from one that is not associated), and the query asks whether that
 * is so.
 *
 * That is a station's question to the AP of its link: the timeout of the
 * query ends the station's link with that AP (clnt_sa_query_timeout()),
 * whoever the query went to. So it starts only on a station with a link
 * and for a frame of that AP, as wpa_supplicant starts its own
 * (sme_event_unprot_disconnect()). On any other vif it starts none: an AP
 * used to question a protected station on such a frame whoever sent it,
 * and to remove the station when no answer came, where nothing with a key
 * had asked for it. An AP still questions a station it has keys with when
 * an authentication frame or an association request comes in that
 * station's name (OnAuth(), OnAssocReq()).
 *
 * sta: the vif is a station; linked: it has a link; from_ap: the frame's
 * transmitter is the BSSID of that link. reason: the frame's reason code.
 */
static inline int rtw_sa_query_on_unprot_leave(int sta, int linked, int from_ap, u16 reason)
{
	if (!sta || !linked || !from_ap)
		return 0;
	return reason == 6 || reason == 7;
}

/*
 * Whether validate_mgmt_protect() refuses an unprotected robust action frame
 * on a station because it does not come from the AP of the link. The
 * protection rules are read off the station entry of the frame's
 * transmitter: an entry that negotiated protection and has its pairwise key
 * gets its unprotected robust frames refused, any other entry, or none, gets
 * them through. On a station the AP's entry is the one entry of that kind,
 * so a frame naming another transmitter (an entry without protection of its
 * own, or no entry at all) went to its handler unprotected on a link that
 * protects its management frames. Such a frame is judged by the link
 * instead, and refused as an unprotected robust frame of the AP is.
 *
 * sta: the vif is an infrastructure station. unicast: the receiver address
 * is an individual one (a group-addressed frame is judged as before).
 * unprotected: the Protected bit is clear. robust_action: an Action frame of
 * a robust category (CATEGORY_IS_ROBUST()). from_ap: the transmitter is the
 * BSSID of the link. tdls_peer: the transmitter is a TDLS peer, whose direct
 * link has no management frame protection. link_checked: the protection
 * rules hold for the AP's entry (rtw_pmf_rx_checked()).
 */
static inline int rtw_pmf_rx_stranger_refused(int sta, int unicast, int unprotected, int robust_action,
					      int from_ap, int tdls_peer, int link_checked)
{
	return sta && unicast && unprotected && robust_action && !from_ap && !tdls_peer && link_checked;
}

#ifdef CONFIG_RTW_80211R
/*
 * Fast BSS transition (CONFIG_RTW_80211R, built by no default
 * configuration; tools/pmf-test builds with it).
 *
 * rtw_ft_mfp_rsp - whether the association a fast transition makes protects
 * its management frames (WLAN_STA_MFP of the target AP's entry), settled by
 * the reassociation response (OnAssocRsp()). The transition makes the
 * target's entry before the join (rtw_ft_update_stainfo()) and the join
 * leaves such an entry's flags as they are, so the flag is the transition's
 * to set; without it the link sends its robust management frames in the
 * clear, and takes unprotected deauthentication, disassociation and robust
 * action frames, for as long as it lasts. A scanned entry of the target is
 * anyone's to send, so nothing of it counts: until the response the entry
 * carries this station's own part. The response's RSN element is covered by
 * the MIC of its FT element, which the supplicant checks before the link
 * goes on. Inputs: this station takes part (securitypriv.mfp_opt at least
 * optional), requires it (required), the response's RSN element parsed (one
 * element, read whole), the AP takes part by it (at least optional).
 * - this station does not take part: RTW_FT_MFP_OFF;
 * - the element did not parse: RTW_FT_MFP_ON, closed (an AP that does not
 *   protect the link then has no link, rather than an unprotected one);
 * - the AP takes part: RTW_FT_MFP_ON;
 * - it does not, and this station requires it: RTW_FT_MFP_REFUSE, the join
 *   ends;
 * - else RTW_FT_MFP_OFF.
 */
enum rtw_ft_mfp_verdict {
	RTW_FT_MFP_OFF,
	RTW_FT_MFP_ON,
	RTW_FT_MFP_REFUSE,
};

static inline enum rtw_ft_mfp_verdict rtw_ft_mfp_rsp(int sta_takes_part, int sta_requires, int rsne_parsed,
						     int ap_takes_part)
{
	if (!sta_takes_part)
		return RTW_FT_MFP_OFF;
	if (!rsne_parsed)
		return RTW_FT_MFP_ON;
	if (ap_takes_part)
		return RTW_FT_MFP_ON;
	if (sta_requires)
		return RTW_FT_MFP_REFUSE;
	return RTW_FT_MFP_OFF;
}

/*
 * What an FT Action response may do: the station acts on one (it leaves its
 * AP for the target the response names) only when
 * - it asked: an FT Action request is out (RTW_FT_REQUESTING_STA);
 * - the response comes from the AP of the link, the one asked: transmitter
 *   and BSSID are that AP's, and the AP has an entry here;
 * - it came protected, when that AP's link protects its management frames:
 *   an FT Action frame is a robust one, and the protection rules hold only
 *   for a transmitter with an entry (validate_mgmt_protect());
 * - it names the target AP the request named;
 * - it fits whole into the copy the join hands to user space (ft_action[]):
 *   a longer one is refused, not cut inside an element.
 * Any frame that passed the length and address checks of the body used to
 * end the association: one forged frame dropped the link, on a link that
 * protects its frames too. The first rule that fails is the verdict.
 */
enum rtw_ft_rsp {
	RTW_FT_RSP_TAKE = 0,
	RTW_FT_RSP_NOT_ASKED,		/* no FT Action request is out */
	RTW_FT_RSP_NOT_AP,		/* not from the AP of the link */
	RTW_FT_RSP_CLEAR,		/* unprotected, on a link that protects its management frames */
	RTW_FT_RSP_OTHER_TARGET,	/* for a target AP the request did not name */
	RTW_FT_RSP_TOO_LONG,		/* longer than ft_action[] */
};

static inline enum rtw_ft_rsp rtw_ft_rsp_check(int requesting, int from_ap, int ap_mfp, int protected_frame,
					       int target_asked, unsigned int len, unsigned int room)
{
	if (!requesting)
		return RTW_FT_RSP_NOT_ASKED;
	if (!from_ap)
		return RTW_FT_RSP_NOT_AP;
	if (ap_mfp && !protected_frame)
		return RTW_FT_RSP_CLEAR;
	if (!target_asked)
		return RTW_FT_RSP_OTHER_TARGET;
	if (len > room)
		return RTW_FT_RSP_TOO_LONG;
	return RTW_FT_RSP_TAKE;
}
#endif /* CONFIG_RTW_80211R */

#endif /* __RTW_PMF_H__ */

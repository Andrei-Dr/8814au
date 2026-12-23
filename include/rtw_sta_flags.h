/* SPDX-License-Identifier: GPL-2.0 */
/*
 * The state of a peer as nl80211 station flags, for get_station and
 * dump_station. No driver around it: tools/sta-info-test runs it on the build
 * host.
 *
 * cfg80211 passes on only the flags a driver names in the mask; a station
 * dump without them shows no "authorized:" / "associated:" line at all. The
 * mask names what the driver knows for the role it is in:
 * - AP (or GO): the entry is a client. authenticated: it passed
 *   authentication (it may not be associated yet); associated: the
 *   association completed (_FW_LINKED); short preamble from its capability.
 * - station, linked: the entry is the AP. Its preamble is not kept here, so
 *   short preamble is left out of the mask.
 * - anything else (ad-hoc, mesh, a station that is not linked): no flag;
 *   nothing here models those entries.
 * Authorized is the 802.1X port as the data path sees it (ieee8021x_blocked:
 * nothing but EAPOL is sent to a blocked entry), and only for an associated
 * entry: a new entry's port is open until the association decides it.
 * WME and MFP are what the association agreed (qos_option, WLAN_STA_MFP).
 *
 * Needs u32 and bool from the includer.
 */
#ifndef __RTW_STA_FLAGS_H_
#define __RTW_STA_FLAGS_H_

/* bit numbers of enum nl80211_sta_flags (the kernel side checks them) */
#define RTW_STA_FLAG_AUTHORIZED		1
#define RTW_STA_FLAG_SHORT_PREAMBLE	2
#define RTW_STA_FLAG_WME		3
#define RTW_STA_FLAG_MFP		4
#define RTW_STA_FLAG_AUTHENTICATED	5
#define RTW_STA_FLAG_ASSOCIATED		7

struct rtw_sta_flags_in {
	bool ap_role;		/* this interface is an AP or GO */
	bool sta_linked;	/* this interface is a station linked to the entry */
	bool authenticated;	/* AP: the entry passed authentication */
	bool associated;	/* the entry is linked (_FW_LINKED) */
	bool port_blocked;	/* ieee8021x_blocked */
	bool wme;		/* qos_option */
	bool mfp;		/* WLAN_STA_MFP */
	bool short_preamble;	/* WLAN_STA_SHORT_PREAMBLE */
};

/*
 * rtw_sta_flags - the nl80211 station flags of one entry
 * @in: the entry's state
 * @mask: gets the flags reported (bit n = enum nl80211_sta_flags n)
 * @set: gets those of them that are set
 */
static inline void rtw_sta_flags(const struct rtw_sta_flags_in *in, u32 *mask,
				 u32 *set)
{
	u32 m = 0, s = 0;

	if (in->ap_role || in->sta_linked) {
		m = (1u << RTW_STA_FLAG_AUTHORIZED) | (1u << RTW_STA_FLAG_WME)
		    | (1u << RTW_STA_FLAG_MFP) | (1u << RTW_STA_FLAG_AUTHENTICATED)
		    | (1u << RTW_STA_FLAG_ASSOCIATED);
		if (in->ap_role)
			m |= 1u << RTW_STA_FLAG_SHORT_PREAMBLE;

		if (in->associated) {
			s |= (1u << RTW_STA_FLAG_ASSOCIATED)
			     | (1u << RTW_STA_FLAG_AUTHENTICATED);
			if (!in->port_blocked)
				s |= 1u << RTW_STA_FLAG_AUTHORIZED;
			if (in->wme)
				s |= 1u << RTW_STA_FLAG_WME;
			if (in->mfp)
				s |= 1u << RTW_STA_FLAG_MFP;
			if (in->ap_role && in->short_preamble)
				s |= 1u << RTW_STA_FLAG_SHORT_PREAMBLE;
		} else if (in->ap_role && in->authenticated) {
			s |= 1u << RTW_STA_FLAG_AUTHENTICATED;
		}
	}
	*mask = m;
	*set = s;
}

/*
 * rtw_sta_port_blocked_after - AP side: a client's 802.1X port
 * (ieee8021x_blocked) after the daemon's station change (SET_STATION)
 * @blocked: the port now
 * @mask: the request's flag mask (bit n = enum nl80211_sta_flags n)
 * @set: those of them it sets
 * @key_rule_blocked: what a key install stores for the entry now
 *	(rtw_tx_key_ap_blocked(): a station of an 802.1X BSS without its
 *	pairwise key is refused)
 * @stopping: the AP stops (rtw_ap_stopping())
 *
 * A request without AUTHORIZED in its mask leaves the port as it is. A
 * clear closes it on every BSS: the daemon de-authorized the station, and
 * nothing but EAPOL is sent to it. A set opens a closed port only where a
 * key install would, so never for a station of an 802.1X BSS without its
 * pairwise key (an EAP method that succeeded sets the flag before the key
 * handshake), and never on an AP that stops (its close of every port runs
 * beside the request, so there a request with AUTHORIZED closes the port).
 * Outside a stop a set never closes an open one.
 *
 * Returns whether the port is blocked after the request.
 */
static inline bool rtw_sta_port_blocked_after(bool blocked, u32 mask, u32 set,
					      bool key_rule_blocked, bool stopping)
{
	if (!(mask & (1u << RTW_STA_FLAG_AUTHORIZED)))
		return blocked;
	if (!(set & (1u << RTW_STA_FLAG_AUTHORIZED)) || stopping)
		return true;
	return blocked && key_rule_blocked;
}

#endif /* __RTW_STA_FLAGS_H_ */

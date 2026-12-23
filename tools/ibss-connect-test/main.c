// SPDX-License-Identifier: GPL-2.0
/*
 * Telling cfg80211 an IBSS was joined (rtw_cfg80211_ibss_indicate_connect(),
 * cut out of os_dep/linux/ioctl_cfg80211.c): the scan entry the join names,
 * or the join's own copy when no entry is named, is reported only when its
 * name and address are the joined BSS's; one that beacons rewrote is not
 * reported, with no kernel warning; the join is told in every case. See the
 * Makefile.
 */
#include "ibss_shim.h"

unsigned int t_warnings;
struct t_calls t_calls;
int t_bss_known;
struct ieee80211_channel t_chan;

#include "ibss_extract.h"

static unsigned int checks, failures;

#define CHECK(cond, ...) do { \
	checks++; \
	if (!(cond)) { \
		failures++; \
		if (failures <= 20) { \
			printf("FAIL %s:%d: ", __func__, __LINE__); \
			printf(__VA_ARGS__); \
			printf("\n"); \
		} \
	} \
} while (0)

static _adapter t_ad;
static struct wireless_dev t_wdev;
static struct wiphy t_wiphy;
static struct net_device t_ndev;
static struct wlan_network t_entry;

static const u8 joined_mac[ETH_ALEN] = { 0x02, 0x11, 0x22, 0x33, 0x44, 0x55 };
static const u8 other_mac[ETH_ALEN] = { 0x02, 0x11, 0x22, 0x33, 0x44, 0x66 };

static NDIS_802_11_SSID ssid(const char *name)
{
	NDIS_802_11_SSID s;

	memset(&s, 0, sizeof(s));
	s.SsidLength = (u32)strlen(name);
	memcpy(s.Ssid, name, s.SsidLength);
	return s;
}

/*
 * An IBSS joined as its creator (master) or as a member, the join's BSS in
 * the mlme_ext copy; the entry the join named (or the join's copy when
 * none is named) with the same name and address or another one.
 */
static void run(int adhoc, int master, int known, int named, int same_ssid, int same_mac)
{
	WLAN_BSSID_EX *p = &t_ad.mlmeextpriv.mlmext_info.network;
	struct wlan_network *target;
	unsigned int w0 = t_warnings;
	char what[160];

	memset(&t_ad, 0, sizeof(t_ad));
	memset(&t_entry, 0, sizeof(t_entry));
	memset(&t_calls, 0, sizeof(t_calls));
	t_wdev.wiphy = &t_wiphy;
	t_wdev.iftype = adhoc ? NL80211_IFTYPE_ADHOC : NL80211_IFTYPE_STATION;
	t_ad.rtw_wdev = &t_wdev;
	t_ad.pnetdev = &t_ndev;
	t_ad.mlmepriv.fw_state = master ? WIFI_ADHOC_MASTER_STATE : 0;
	t_bss_known = known;

	p->Ssid = ssid("ibss-a");
	memcpy(p->MacAddress, joined_mac, ETH_ALEN);
	p->Configuration.DSConfig = 6;

	target = named ? &t_entry : &t_ad.mlmepriv.cur_network;
	target->network.Ssid = ssid(same_ssid ? "ibss-a" : "ibss-b");
	memcpy(target->network.MacAddress, same_mac ? joined_mac : other_mac, ETH_ALEN);
	target->network.Configuration.DSConfig = 6;
	t_ad.mlmepriv.cur_network_scanned = named ? &t_entry : NULL;

	snprintf(what, sizeof(what), "%s, %s, cfg80211 %s it, entry %s, name %s, address %s",
		 adhoc ? "ad hoc" : "station", master ? "creator" : "member", known ? "knows" : "lacks",
		 named ? "named" : "not named", same_ssid ? "same" : "other", same_mac ? "same" : "other");

	rtw_cfg80211_ibss_indicate_connect(&t_ad);

	CHECK(t_warnings == w0, "%s: %u kernel warnings", what, t_warnings - w0);
	if (!adhoc) {
		CHECK(!t_calls.inform && !t_calls.joined && !t_calls.check_bss, "%s: cfg80211 was told", what);
		return;
	}
	CHECK(t_calls.joined == 1, "%s: the join was told %u times", what, t_calls.joined);
	if (known) {
		CHECK(!t_calls.inform, "%s: a BSS cfg80211 knows was reported again", what);
	} else if (master) {
		/* the creator's copy is the BSS it made */
		CHECK(!memcmp(&t_ad.mlmepriv.cur_network.network, p, sizeof(*p)), "%s: the copy is not the BSS made", what);
		CHECK(t_calls.inform == 1 && t_calls.informed == &t_ad.mlmepriv.cur_network,
		      "%s: the BSS made was reported %u times", what, t_calls.inform);
	} else if (same_ssid && same_mac) {
		CHECK(t_calls.inform == 1 && t_calls.informed == target, "%s: the entry was reported %u times%s", what,
		      t_calls.inform, t_calls.inform && t_calls.informed != target ? " (another one)" : "");
	} else {
		CHECK(!t_calls.inform, "%s: an entry that is not the BSS joined was reported", what);
	}
	CHECK(!memcmp(t_calls.joined_bssid, t_ad.mlmepriv.cur_network.network.MacAddress, ETH_ALEN),
	      "%s: the join was told with an address other than the copy's", what);
}

int main(void)
{
	int adhoc, master, known, named, same_ssid, same_mac;

	for (adhoc = 0; adhoc < 2; adhoc++)
		for (master = 0; master < 2; master++)
			for (known = 0; known < 2; known++)
				for (named = 0; named < 2; named++)
					for (same_ssid = 0; same_ssid < 2; same_ssid++)
						for (same_mac = 0; same_mac < 2; same_mac++)
							run(adhoc, master, known, named, same_ssid, same_mac);
	CHECK(t_warnings == 0, "%u kernel warnings", t_warnings);
	printf("ibss-connect-test: %u checks, %u failures\n", checks, failures);
	return failures ? 1 : 0;
}

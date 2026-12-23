// SPDX-License-Identifier: GPL-2.0
/*
 * What a (re)association request may do to the entry of its station.
 *
 * The module's OnAssocReq(), its element parsers and the getters under them
 * run here as they are (extract.h), on requests built below, against an AP's
 * station table of this file. Every case runs twice: for a station that has
 * authenticated only, and for one that is associated; in both the entry is
 * filled with a pattern first (a different one each), so that a member the
 * handler leaves alone, takes from the request, or carries over from the
 * association before shows as exactly that.
 *
 *   refused requests    the entry is byte for byte what it was, at every
 *                       exit; the answer, its status and what it states of
 *                       the station are what they always were
 *   accepted requests   the entry, the answer and the calls into the rest of
 *                       the driver are what they always were
 *
 * "What they always were" is golden.h: one line per run, printed by this
 * program (--print) from the handler as it was before a request was parsed
 * into a scratch entry. A line that changes is a change of behavior.
 */
#include "shim.h"

static unsigned long checks, failures;

#define CHECK(cond, ...) do { \
		checks++; \
		if (!(cond)) { \
			failures++; \
			fprintf(stderr, "FAIL %s:%d: %s: ", __FILE__, __LINE__, #cond); \
			fprintf(stderr, __VA_ARGS__); \
			fputc('\n', stderr); \
		} \
	} while (0)

unsigned long shim_warnings;
int shim_lock_errors;

/* ---- the AP and its table ------------------------------------------------ */

#define NTBL 2
static _adapter ad;
static struct sta_info tbl[NTBL];
static const u8 bssid[ETH_ALEN] = { 0x02, 0, 0, 0, 0, 0x01 };
static const u8 sta_mac[ETH_ALEN] = { 0x02, 0, 0, 0, 0, 0x10 };

/* ---- the rest of the driver: recorders and knobs -------------------------- */

static long live;                  /* allocations held */
static int alloc_fail_at;          /* the Nth allocation from now fails (0: none) */
static u32 alloc_fail_size;        /* an allocation of this size fails (0: none) */
static int allocs;                 /* allocations asked for, given or not */
static u16 force_fail;             /* the linking test's forced status */
static bool pmksa_cached;
static struct rtw_mlme_ie wps_bcn;
static bool wps_bcn_set;
static int wps_bcn_held;
static int role_calls, role_flip_after; /* the role check answers "no" from call N + 1 on (0: never) */
static unsigned long seq;

struct answer {
	int n;
	unsigned long at;
	const struct sta_info *of;
	u16 status;
	int type;
	u8 mac[ETH_ALEN];
	u16 aid;
	u32 ratelen;
	u8 rates[16];
	int ht, vht, wme;
	int wpa_pairwise, wpa2_pairwise;
	u8 p2p, p2p_status;
};

static struct {
	struct answer rsp;
	int deauth_n;
	u16 deauth_reason;
	int deauth_limited;	/* of them, through the per-interface limit */
	int sa_query_n;
	int join_n, update_n, event_n;
	unsigned long join_at, update_at, event_at;
	struct sta_info joined;
	int wfd_n;
	unsigned long wfd_at;
	long wfd_off;
	uint wfd_len;
} rec;

static u8 frame[640];
static uint flen;

void *rtw_zmalloc(u32 sz)
{
	void *p;

	allocs++;
	if (alloc_fail_at && --alloc_fail_at == 0)
		return NULL;
	if (alloc_fail_size && sz == alloc_fail_size)
		return NULL;
	p = calloc(1, sz);
	if (p)
		live++;
	return p;
}

void rtw_mfree(void *pbuf, u32 sz)
{
	if (pbuf)
		live--;
	free(pbuf);
}

struct sta_info *rtw_get_stainfo(struct sta_priv *pstapriv, const u8 *hwaddr)
{
	int i;

	for (i = 0; i < NTBL; i++)
		if (tbl[i].state && !memcmp(tbl[i].cmn.mac_addr, hwaddr, ETH_ALEN))
			return &tbl[i];
	return NULL;
}

void rtw_sa_query_start(_adapter *padapter, struct sta_info *psta)
{
	rec.sa_query_n++;
}

/* what the driver's issue_asocrsp() reads of the station it is given, and no more */
void issue_asocrsp(_adapter *padapter, unsigned short status, struct sta_info *pstat, int pkt_type)
{
	struct answer *a = &rec.rsp;

	a->n++;
	a->at = ++seq;
	a->of = pstat;
	a->status = status;
	a->type = pkt_type;
	memcpy(a->mac, pstat->cmn.mac_addr, ETH_ALEN);
	a->aid = pstat->cmn.aid;
	a->ratelen = pstat->bssratelen;
	memcpy(a->rates, pstat->bssrateset, sizeof(a->rates));
	a->ht = !!(pstat->flags & WLAN_STA_HT);
	a->vht = !!(pstat->flags & WLAN_STA_VHT);
	a->wme = !!(pstat->flags & WLAN_STA_WME);
	a->wpa_pairwise = pstat->wpa_pairwise_cipher;
	a->wpa2_pairwise = pstat->wpa2_pairwise_cipher;
	a->p2p = pstat->is_p2p_device;
	a->p2p_status = pstat->p2p_status_code;
}

int issue_deauth(_adapter *padapter, unsigned char *da, unsigned short reason)
{
	rec.deauth_n++;
	rec.deauth_reason = reason;
	return _SUCCESS;
}

/*
 * The refusal of a station the AP does not take goes out through the limit
 * the class 3 answer has (tools/ap-auth-test and tools/rx-answer-test test
 * the limit itself): a recorder, counted as a deauthentication.
 */
void rtw_rx_answer_deauth(_adapter *adapter, u8 *da, u16 reason)
{
	rec.deauth_limited++;
	issue_deauth(adapter, da, reason);
}

/* while a scan has the radio away from the operating channel (tools/ap-auth-test tests the AP's answers) */
static bool radio_away;
bool rtw_radio_on_oper_ch(_adapter *adapter)
{
	return radio_away ? _FALSE : _TRUE;
}

void bss_cap_update_on_sta_join(_adapter *padapter, struct sta_info *psta)
{
	rec.join_n++;
	rec.join_at = ++seq;
	memcpy(&rec.joined, psta, sizeof(rec.joined));
}

void sta_info_update(_adapter *padapter, struct sta_info *psta)
{
	rec.update_n++;
	rec.update_at = ++seq;
}

void report_add_sta_event(_adapter *padapter, unsigned char *MacAddr)
{
	rec.event_n++;
	rec.event_at = ++seq;
}

u16 rtw_ap_linking_test_force_asoc_fail(void)
{
	return force_fail;
}

bool rtw_sec_pmksa_cached(_adapter *adapter, const u8 *bssid_or_sta)
{
	return pmksa_cached;
}

struct rtw_mlme_ie *rtw_mlme_get_ie(struct mlme_priv *mlme, u32 id)
{
	if (id != RTW_MLME_IE_WPS_BEACON || !wps_bcn_set)
		return NULL;
	wps_bcn_held++;
	return &wps_bcn;
}

void rtw_mlme_put_ie(struct rtw_mlme_ie *blk)
{
	if (blk)
		wps_bcn_held--;
}

void rtw_process_wfd_ies(_adapter *adapter, u8 *ies, uint ies_len, const char *tag)
{
	rec.wfd_n++;
	rec.wfd_at = ++seq;
	rec.wfd_off = ies - frame;
	rec.wfd_len = ies_len;
}

int shim_p2p_chk_role(struct wifidirect_info *wdinfo, int role)
{
	role_calls++;
	if (role_flip_after && role_calls > role_flip_after)
		return 0;
	return wdinfo->role == role;
}

/*
 * The driver's own code, as the kernel build takes it: it reuses a name in an
 * inner block and hands a uint length to a getter that takes an int one.
 */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wshadow"
#pragma GCC diagnostic ignored "-Wpointer-sign"
#include "extract.h"
#pragma GCC diagnostic pop

/* the members a request's parsers touch, and the members the entry takes from the scratch (Makefile) */
#include "members.h"

/* ---- requests ------------------------------------------------------------- */

enum { RSN_NONE, RSN_OK, RSN_BROKEN };

struct spec {
	u8 re;          /* a reassociation request */
	u16 cap;        /* the capability field */
	u8 ssid;        /* 0: the AP's; 1: another; 2: none */
	u8 rates;       /* 0: none; 1: the CCK rates; 2: CCK and OFDM, with the extended element */
	u8 rsn;         /* RSN_* */
	u8 rsn_group;   /* suite types: 4 CCMP, 2 TKIP */
	u8 rsn_pair;
	u8 rsn_akm;     /* 2 PSK, 6 PSK-SHA256, 8 SAE */
	u8 rsn_cap;     /* the first byte of the RSN capabilities: 0x80 MFP capable, 0x40 MFP required */
	u8 rsn_pmkid;   /* the RSN element names a PMKID */
	u8 wpa;         /* a WPA element, TKIP */
	u8 wps;         /* a WPS element */
	u16 wmm;        /* 0: none; 0x100 | QoS info; 0x200: an element that ends ahead of the QoS info */
	u8 ht;          /* 1: capabilities; 2: and the operation element; 3: capabilities that are too short */
	u8 vht;         /* 1: capabilities; 2: and operation and mode notification; 3: capabilities of another length */
	u8 vendor;      /* the chip vendor's element */
	u8 p2p;         /* a P2P element, capability and device info: 1 two secondary types and a short name; 2 all the entry holds */
	u8 trail;       /* a last element that states more bytes than the frame has */
};

static void put(const void *b, uint n)
{
	memcpy(frame + flen, b, n);
	flen += n;
}

static void el(u8 id, const void *body, u8 n)
{
	frame[flen++] = id;
	frame[flen++] = n;
	put(body, n);
}

static void seq_bytes(u8 *b, uint n, u8 first)
{
	uint i;

	for (i = 0; i < n; i++)
		b[i] = (u8)(first + i);
}

/* the listen interval a request carries: varied with the capability field, both bytes, so that a stale value shows */
static u16 listen_of(const struct spec *q)
{
	return (u16)(10 + (q->cap & 7) * 0x101);
}

static void build(const struct spec *q)
{
	u8 b[200];
	uint n;

	memset(frame, 0, sizeof(frame));
	flen = 0;
	frame[0] = q->re ? 0x20 : 0x00;
	memcpy(frame + 4, bssid, ETH_ALEN);
	memcpy(frame + 10, sta_mac, ETH_ALEN);
	memcpy(frame + 16, bssid, ETH_ALEN);
	flen = 24;
	frame[flen++] = q->cap & 0xff;
	frame[flen++] = q->cap >> 8;
	frame[flen++] = listen_of(q) & 0xff;     /* listen interval */
	frame[flen++] = listen_of(q) >> 8;
	if (q->re)
		put(bssid, ETH_ALEN);

	if (q->ssid == 0)
		el(0, "net", 3);
	else if (q->ssid == 1)
		el(0, "ten", 3);
	if (q->rates == 1)
		el(1, "\x02\x04\x0b\x16", 4);
	else if (q->rates == 2) {
		el(1, "\x82\x84\x8b\x96\x0c\x12\x18\x24", 8);
		el(50, "\x30\x48\x60\x6c", 4);
	}
	if (q->rsn) {
		n = 0;
		b[n++] = 1; b[n++] = 0;
		b[n++] = 0x00; b[n++] = 0x0f; b[n++] = 0xac; b[n++] = q->rsn_group;
		b[n++] = q->rsn == RSN_BROKEN ? 2 : 1; b[n++] = 0;
		b[n++] = 0x00; b[n++] = 0x0f; b[n++] = 0xac; b[n++] = q->rsn_pair;
		if (q->rsn != RSN_BROKEN) {
			b[n++] = 1; b[n++] = 0;
			b[n++] = 0x00; b[n++] = 0x0f; b[n++] = 0xac; b[n++] = q->rsn_akm;
			b[n++] = q->rsn_cap; b[n++] = 0;
			if (q->rsn_pmkid) {
				b[n++] = 1; b[n++] = 0;
				seq_bytes(b + n, 16, 0xc0); n += 16;
			}
		}
		el(48, b, n);
	}
	if (q->ht) {
		seq_bytes(b, 26, 0x10);
		el(45, b, q->ht == 3 ? 20 : 26);
		if (q->ht == 2) {
			seq_bytes(b, 22, 0x40);
			el(61, b, 22);
		}
	}
	if (q->vht) {
		seq_bytes(b, 12, 0x70);
		el(191, b, q->vht == 3 ? 11 : 12);
		if (q->vht == 2) {
			seq_bytes(b, 5, 0x90);
			el(192, b, 5);
			el(199, "\x13", 1);
		}
	}
	if (q->wpa)
		el(221, "\x00\x50\xf2\x01\x01\x00\x00\x50\xf2\x02\x01\x00\x00\x50\xf2\x02\x01\x00\x00\x50\xf2\x02", 22);
	if (q->wps)
		el(221, "\x00\x50\xf2\x04\x10\x4a\x00\x01\x10", 9);
	if (q->wmm & 0x100) {
		memcpy(b, "\x00\x50\xf2\x02\x00\x01", 6);
		b[6] = q->wmm & 0xff;
		el(221, b, 7);
	} else if (q->wmm & 0x200)
		el(221, "\x00\x50\xf2\x02\x00\x01", 6);
	if (q->vendor)
		el(221, "\x00\xe0\x4c\x01\x02\x00\x04", 7);
	if (q->p2p) {
		uint types = q->p2p == 2 ? 4 : 2, name = q->p2p == 2 ? 32 : 5;

		memcpy(b, "\x50\x6f\x9a\x09", 4); n = 4;
		b[n++] = 0x02; b[n++] = 2; b[n++] = 0; b[n++] = 0x25; b[n++] = 0x01;
		b[n++] = 0x0d; b[n++] = 17 + 8 * types + 4 + name; b[n++] = 0;
		seq_bytes(b + n, 6, 0xd0); n += 6;               /* the device's address */
		b[n++] = 0x01; b[n++] = 0x88;                    /* config methods */
		seq_bytes(b + n, 8, 0xe0); n += 8;               /* primary device type */
		b[n++] = types;                                  /* secondary types */
		seq_bytes(b + n, 8 * types, 0xb0); n += 8 * types;
		b[n++] = 0x10; b[n++] = 0x11; b[n++] = 0; b[n++] = name;
		seq_bytes(b + n, name, 'a'); n += name;
		el(221, b, n);
	}
	if (q->trail) {
		frame[flen++] = 221;
		frame[flen++] = 40;
		frame[flen++] = 0;
	}
}

/* ---- the world ------------------------------------------------------------- */

enum { AP_OPEN, AP_WPA2, AP_WPA2_PMF_OPT, AP_WPA2_PMF_REQ, AP_MIXED, AP_SAE, AP_SAE_PSK };

static void world(int ap, int plain)
{
	struct sta_priv *sp = &ad.stapriv;
	struct security_priv *sec = &ad.securitypriv;
	int i;

	for (i = 0; i < NTBL; i++)
		if (tbl[i].passoc_req)
			rtw_mfree(tbl[i].passoc_req, tbl[i].assoc_req_len);
	memset(&ad, 0, sizeof(ad));
	memset(tbl, 0, sizeof(tbl));
	memset(&rec, 0, sizeof(rec));
	ad.is_ap = 1;
	ad.mlmeextpriv.mlmext_info.state = WIFI_FW_AP_STATE;
	ad.mlmeextpriv.mlmext_info.network.Ssid.SsidLength = 3;
	memcpy(ad.mlmeextpriv.mlmext_info.network.Ssid.Ssid, "net", 3);
	ad.mlmepriv.qospriv.qos_option = !plain;
	ad.mlmepriv.htpriv.ht_option = !plain;
	ad.mlmepriv.vhtpriv.vht_option = !plain;
	_rtw_init_listhead(&sp->asoc_list);
	_rtw_init_listhead(&sp->auth_list);
	sp->expire_to = 30;
	sp->max_aid = NUM_STA;
	sp->started_aid = 1;
	sp->max_num_sta = NUM_STA;

	switch (ap) {
	case AP_OPEN:
		break;
	case AP_MIXED:
		sec->wpa_psk = BIT(0) | BIT(1);
		sec->wpa_group_cipher = WPA_CIPHER_TKIP;
		sec->wpa_pairwise_cipher = WPA_CIPHER_TKIP;
		sec->wpa2_group_cipher = WPA_CIPHER_TKIP;
		sec->wpa2_pairwise_cipher = WPA_CIPHER_TKIP | WPA_CIPHER_CCMP;
		break;
	default:
		sec->wpa_psk = BIT(1);
		sec->wpa2_group_cipher = WPA_CIPHER_CCMP;
		sec->wpa2_pairwise_cipher = WPA_CIPHER_CCMP;
		sec->mfp_opt = ap == AP_WPA2 ? MFP_NO : (ap == AP_WPA2_PMF_OPT || ap == AP_SAE_PSK) ? MFP_OPTIONAL : MFP_REQUIRED;
		if (ap == AP_SAE || ap == AP_SAE_PSK)
			sec->auth_type = NL80211_AUTHTYPE_SAE;
	}

	live = 0;
	alloc_fail_at = 0;
	alloc_fail_size = 0;
	force_fail = 0;
	pmksa_cached = false;
	wps_bcn_set = false;
	wps_bcn_held = 0;
	role_calls = 0;
	role_flip_after = 0;
	seq = 0;
	shim_warnings = 0;
	shim_lock_errors = 0;
}

/*
 * The station's entry: every byte of it the pattern, then the members that
 * have a meaning to the handler or to this file. An associated station holds
 * an AID, the request of its association, and its place on the list.
 */
static struct sta_info *station(u8 pattern, int associated, unsigned int authalg)
{
	struct sta_info *s = &tbl[0];
	struct sta_priv *sp = &ad.stapriv;

	memset(s, pattern, sizeof(*s));
	s->lock = 0;
	memcpy(s->cmn.mac_addr, sta_mac, ETH_ALEN);
	s->cmn.aid = 0;
	s->authalg = authalg;
	s->bpairwise_key_installed = 0;
	s->bssratelen = pattern & 0x0f;
	s->vendor_8812 = pattern & 1;
	s->passoc_req = NULL;
	s->assoc_req_len = 0;
	s->expire_to = 7;
	_rtw_init_listhead(&s->asoc_list);
	_rtw_init_listhead(&s->auth_list);
	if (associated) {
		s->state = WIFI_FW_ASSOC_SUCCESS;
		s->cmn.aid = 3;
		sp->sta_aid[2] = s;
		rtw_list_insert_tail(&s->asoc_list, &sp->asoc_list);
		sp->asoc_list_cnt++;
		s->assoc_req_len = 30;
		s->passoc_req = rtw_zmalloc(s->assoc_req_len);
	} else {
		s->state = WIFI_FW_AUTH_SUCCESS;
		rtw_list_insert_tail(&s->auth_list, &sp->auth_list);
		sp->auth_list_cnt++;
	}
	return s;
}

static unsigned int rx(void)
{
	union recv_frame rf;

	memset(&rf, 0, sizeof(rf));
	rf.u.hdr.rx_data = frame;
	rf.u.hdr.len = flen;
	return OnAssocReq(&ad, &rf);
}

/* ---- what a run left, as one line ------------------------------------------ */

struct line {
	char s[2048];
	size_t n;
};

static void say(struct line *l, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void say(struct line *l, const char *fmt, ...)
{
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vsnprintf(l->s + l->n, sizeof(l->s) - l->n, fmt, ap);
	va_end(ap);
	if (n < 0 || (size_t)n >= sizeof(l->s) - l->n) {
		fprintf(stderr, "a line of %zu bytes is too short\n", sizeof(l->s));
		exit(2);
	}
	l->n += n;
}

/* bytes in hex; a run of four or more of one value as [value*count] */
static void hex(struct line *l, const char *label, const void *buf, size_t n)
{
	const u8 *b = buf;
	size_t i, run;

	say(l, " %s=", label);
	for (i = 0; i < n; i += run) {
		for (run = 1; i + run < n && b[i + run] == b[i]; run++)
			;
		if (run >= 4)
			say(l, "[%02x*%zu]", b[i], run);
		else {
			run = 1;
			say(l, "%02x", b[i]);
		}
	}
}

/* every member of the entry that a request speaks of */
static void say_entry(struct line *l, const struct sta_info *s)
{
	const struct ht_priv *h = &s->htpriv;
	const struct vht_priv *v = &s->vhtpriv;

	say(l, "cap=%04x flags=%08x ratelen=%u", s->capability, (unsigned int)s->flags, s->bssratelen);
	hex(l, "rates", s->bssrateset, sizeof(s->bssrateset));
	say(l, " alg=%d psk=%d wg=%d w2g=%d wp=%d w2p=%d akm=%08x", s->dot8021xalg, s->wpa_psk, s->wpa_group_cipher,
	    s->wpa2_group_cipher, s->wpa_pairwise_cipher, s->wpa2_pairwise_cipher, s->akm_suite_type);
	hex(l, "ie", s->wpa_ie, sizeof(s->wpa_ie));
	say(l, " qos=%u info=%02x sp=%u vo=%u vi=%u be=%u bk=%u legacy=%u", s->qos_option, s->qos_info, s->max_sp_len,
	    s->uapsd_vo, s->uapsd_vi, s->uapsd_be, s->uapsd_bk, s->has_legacy_ac);
	hex(l, "htcap", &h->ht_cap, sizeof(h->ht_cap));
	hex(l, "htop", h->ht_op, sizeof(h->ht_op));
	say(l, " htop?=%u", h->op_present);
	say(l, " vht=%u/%u/%u/%04x/%u/%u/%u/%u/%02x%02x op?=%u notify?=%u", v->vht_option, v->ldpc_cap, v->stbc_cap,
	    v->beamform_cap, v->ap_is_mu_bfer, v->sgi_80m, v->ampdu_len, v->vht_highest_rate, v->vht_mcs_map[0],
	    v->vht_mcs_map[1], v->op_present, v->notify_present);
	hex(l, "vhtcap", v->vht_cap, sizeof(v->vht_cap));
	hex(l, "vhtop", v->vht_op, sizeof(v->vht_op));
	say(l, " notify=%02x", v->vht_op_mode_notify);
	say(l, " p2p=%u/%u devcap=%02x cfg=%04x", s->is_p2p_device, s->p2p_status_code, s->dev_cap, s->config_methods);
	hex(l, "dev", s->dev_addr, sizeof(s->dev_addr));
	hex(l, "type", s->primary_dev_type, sizeof(s->primary_dev_type));
	say(l, " types=%u", s->num_of_secdev_type);
	hex(l, "list", s->secdev_types_list, sizeof(s->secdev_types_list));
	say(l, " namelen=%u", s->dev_name_len);
	hex(l, "name", s->dev_name, sizeof(s->dev_name));
	say(l, " vendor=%u", s->vendor_8812);
}

/* the answer, and the calls into the rest of the driver */
static void say_calls(struct line *l)
{
	const struct answer *a = &rec.rsp;

	say(l, "rsp=%d status=%u type=%02x aid=%u ratelen=%u", a->n, a->status, (unsigned int)a->type, a->aid, a->ratelen);
	hex(l, "rates", a->rates, a->ratelen < sizeof(a->rates) ? a->ratelen : sizeof(a->rates));
	say(l, " ht=%d vht=%d wme=%d wp=%d w2p=%d p2p=%u/%u", a->ht, a->vht, a->wme, a->wpa_pairwise, a->wpa2_pairwise,
	    a->p2p, a->p2p_status);
	say(l, " deauth=%d/%u saquery=%d join=%d update=%d event=%d", rec.deauth_n, rec.deauth_reason, rec.sa_query_n,
	    rec.join_n, rec.update_n, rec.event_n);
}

struct golden {
	const char *name;
	const char *line;
};
#include "golden.h"

static int print;

/*
 * The one thing an accepted request does that the lines of golden.h do not
 * say: the mark of management frame protection in the entry's flags. The
 * handler those lines were printed from only ever set it, so an entry kept
 * the mark of an association before; now the request that is accepted sets
 * or clears it. The line of golden.h is taken with that one bit as the rule
 * has it (mark: 1 set, 0 cleared), and with every other bit as it was
 * printed. mark < 0: the line is taken as printed (a refusal's line names no
 * flags).
 */
static void as_the_mark_is_settled(char *line, int mark)
{
	char *f = strstr(line, "flags=");
	char hex[9];
	unsigned long flags;

	if (mark < 0 || !f || strlen(f) < 6 + 8)
		return;
	memcpy(hex, f + 6, 8);
	hex[8] = 0;
	flags = strtoul(hex, NULL, 16);
	flags = mark ? (flags | WLAN_STA_MFP) : (flags & ~(unsigned long)WLAN_STA_MFP);
	snprintf(hex, sizeof(hex), "%08lx", flags);
	memcpy(f + 6, hex, 8);
}

/* compare a run's line with the one the handler always left (--print: say it instead) */
static void same_as_ever(const char *name, const struct line *l, int mark)
{
	const struct golden *g;
	static char was[sizeof(l->s)];

	if (print) {
		printf("\t{ \"%s\",\n\t  \"%s\" },\n", name, l->s);
		return;
	}
	for (g = golden; g->name; g++)
		if (!strcmp(g->name, name))
			break;
	CHECK(g->name != NULL, "%s: no line in golden.h", name);
	if (!g->name)
		return;
	CHECK(strlen(g->line) < sizeof(was), "%s: the line of golden.h is longer than a line can be", name);
	snprintf(was, sizeof(was), "%s", g->line);
	as_the_mark_is_settled(was, mark);
	CHECK(!strcmp(was, l->s), "%s:\n  was %s\n  now %s", name, was, l->s);
}

/* ---- the cases -------------------------------------------------------------- */

struct tcase {
	const char *name;
	int ap;
	u8 plain;       /* an AP without QoS, HT and VHT */
	u8 sae;         /* the station authenticated with SAE */
	u8 pmksa;       /* the AP holds a PMKSA for the station */
	u8 wps;         /* the AP's beacon has a WPS element: 1 with a selected registrar, 2 without */
	u8 go;          /* the interface is a P2P group owner */
	u8 flip;        /* ... until the request's P2P element is read */
	u8 full;        /* every AID is taken */
	u16 force;      /* the linking test forces this status */
	u16 status;     /* the answer: 0 accepts */
	u8 only;        /* 1: only for a station that is not associated yet; 2: only for one that is */
	struct spec q;
};

#define CAP 0x0431
#define RSN(akm, cap) .rsn = RSN_OK, .rsn_group = 4, .rsn_pair = 4, .rsn_akm = (akm), .rsn_cap = (cap)
#define ALL_OF_IT .rates = 2, .wmm = 0x10f, .ht = 2, .vht = 2, .vendor = 1

static const struct tcase cases[] = {
	/* accepted: every kind of join an AP takes */
	{ "open, CCK rates only", AP_OPEN, .q = { .cap = 0x0001, .rates = 1 } },
	{ "open, long preamble, WMM, HT and VHT with their operation elements", AP_OPEN, .q = { .cap = 0x0401, ALL_OF_IT } },
	{ "open, HT and VHT capabilities alone, no WMM element", AP_OPEN, .q = { .cap = CAP, .rates = 2, .ht = 1, .vht = 1 } },
	{ "open, HT and VHT capabilities of the wrong length, a WMM element that ends early", AP_OPEN,
	  .q = { .cap = CAP, .rates = 2, .wmm = 0x200, .ht = 3, .vht = 3 } },
	{ "open, an AP without QoS, HT and VHT", AP_OPEN, .plain = 1, .q = { .cap = CAP, ALL_OF_IT } },
	{ "open, WMM with two power-save categories", AP_OPEN, .q = { .cap = CAP, .rates = 2, .wmm = 0x145 } },
	{ "WPA2-PSK", AP_WPA2, .q = { .cap = CAP, ALL_OF_IT, RSN(2, 0) } },
	{ "WPA2-PSK, reassociation", AP_WPA2, .q = { .re = 1, .cap = CAP, ALL_OF_IT, RSN(2, 0) } },
	{ "WPA2-PSK, reassociation with CCK rates and nothing else", AP_WPA2, .q = { .re = 1, .cap = 0x0011, .rates = 1, RSN(2, 0) } },
	{ "WPA2-PSK, a station that offers management frame protection to an AP without", AP_WPA2,
	  .q = { .cap = CAP, .rates = 2, RSN(2, 0x80) } },
	{ "WPA with TKIP: HT and VHT are not taken", AP_MIXED, .q = { .cap = CAP, .rates = 2, .wmm = 0x100, .ht = 2, .vht = 2, .wpa = 1 } },
	{ "WPA2 with TKIP: HT and VHT are not taken", AP_MIXED,
	  .q = { .cap = CAP, .rates = 2, .ht = 1, .vht = 1, .rsn = RSN_OK, .rsn_group = 2, .rsn_pair = 2, .rsn_akm = 2 } },
	{ "WPA2 and WPA elements both: the RSN element counts", AP_MIXED,
	  .q = { .cap = CAP, .rates = 2, .wpa = 1, .rsn = RSN_OK, .rsn_group = 2, .rsn_pair = 4, .rsn_akm = 2 } },
	{ "PMF optional, a station with it", AP_WPA2_PMF_OPT, .q = { .cap = CAP, ALL_OF_IT, RSN(2, 0x80) } },
	{ "PMF optional, a station without it", AP_WPA2_PMF_OPT, .q = { .cap = CAP, ALL_OF_IT, RSN(2, 0) } },
	{ "PMF required, a station that requires it", AP_WPA2_PMF_REQ, .q = { .cap = CAP, ALL_OF_IT, RSN(6, 0xc0) } },
	{ "SAE", AP_SAE, .sae = 1, .q = { .cap = CAP, ALL_OF_IT, RSN(8, 0xc0) } },
	{ "SAE, open authentication on a cached PMKSA", AP_SAE, .pmksa = 1, .q = { .cap = CAP, ALL_OF_IT, RSN(8, 0xc0) } },
	{ "SAE and PSK AP, a PSK station", AP_SAE_PSK, .pmksa = 1, .q = { .cap = CAP, .rates = 2, RSN(2, 0) } },
	{ "SAE and PSK AP, a request without an RSN element, PMKSA cached", AP_SAE_PSK, .pmksa = 1, .q = { .cap = CAP, .rates = 2 } },
	{ "WPS on a WPA2 AP whose registrar is selected", AP_WPA2, .wps = 1, .q = { .cap = CAP, .rates = 2, .wps = 1 } },
	{ "WPS element beside the RSN element", AP_WPA2, .wps = 1, .q = { .cap = CAP, .rates = 2, .wps = 1, RSN(2, 0) } },
	{ "no RSN and no WPS element on a WPA2 AP without a WPS element of its own", AP_WPA2, .q = { .cap = CAP, .rates = 2 } },
	{ "WPS on an open AP", AP_OPEN, .q = { .cap = CAP, .rates = 2, .wps = 1 } },
	{ "an RSN element on an open AP: not read", AP_OPEN, .q = { .cap = CAP, ALL_OF_IT, RSN(2, 0x80) } },
	{ "a WPA element on an AP with WPA2 alone: not read", AP_WPA2, .q = { .cap = CAP, ALL_OF_IT, .wpa = 1 } },
	{ "group owner, a P2P client", AP_WPA2, .go = 1, .q = { .cap = CAP, ALL_OF_IT, RSN(2, 0), .p2p = 1 } },
	{ "group owner, a P2P client with four secondary types, a long name and a PMKID", AP_WPA2, .go = 1,
	  .q = { .cap = CAP, ALL_OF_IT, RSN(2, 0), .rsn_pmkid = 1, .p2p = 2 } },
	{ "group owner, a client without a P2P element", AP_WPA2, .go = 1, .q = { .cap = CAP, ALL_OF_IT, RSN(2, 0) } },
	{ "not a group owner, a request with a P2P element", AP_WPA2, .q = { .cap = CAP, ALL_OF_IT, RSN(2, 0), .p2p = 1 } },

	/* refused: one case at least for every exit */
	{ "refused: the linking test forces a status", AP_WPA2, .force = 17, .status = 17, .q = { .cap = CAP, ALL_OF_IT, RSN(2, 0) } },
	{ "refused: an element runs past the end of the request", AP_WPA2, .status = 1, .q = { .cap = CAP, ALL_OF_IT, RSN(2, 0), .trail = 1 } },
	{ "refused: no SSID", AP_WPA2, .status = 1, .q = { .cap = 0x0001, .ssid = 2, ALL_OF_IT, RSN(2, 0) } },
	{ "refused: another SSID, long preamble", AP_WPA2, .status = 1, .q = { .cap = 0x0401, .ssid = 1, ALL_OF_IT, RSN(2, 0) } },
	{ "refused: another SSID, short preamble", AP_WPA2, .status = 1, .q = { .cap = CAP, .ssid = 1, ALL_OF_IT, RSN(2, 0) } },
	{ "refused: no supported rates", AP_WPA2, .status = 1, .q = { .cap = CAP, .wmm = 0x10f, .ht = 2, .vht = 2, RSN(2, 0) } },
	{ "refused: an RSN element that is cut short", AP_WPA2, .status = 40,
	  .q = { .cap = CAP, ALL_OF_IT, .rsn = RSN_BROKEN, .rsn_group = 4, .rsn_pair = 4 } },
	{ "refused: a group cipher the AP does not use", AP_WPA2, .status = 41,
	  .q = { .cap = CAP, ALL_OF_IT, .rsn = RSN_OK, .rsn_group = 2, .rsn_pair = 4, .rsn_akm = 2 } },
	{ "refused: a pairwise cipher the AP does not use", AP_WPA2, .status = 42,
	  .q = { .cap = CAP, ALL_OF_IT, .rsn = RSN_OK, .rsn_group = 4, .rsn_pair = 2, .rsn_akm = 2 } },
	{ "refused: no management frame protection where the AP requires it", AP_WPA2_PMF_REQ, .status = 31,
	  .q = { .cap = CAP, ALL_OF_IT, RSN(2, 0) } },
	{ "refused: management frame protection required and not capable", AP_WPA2_PMF_OPT, .status = 31,
	  .q = { .cap = CAP, ALL_OF_IT, RSN(2, 0x40) } },
	{ "refused: management frame protection offered, a cipher the AP does not use", AP_WPA2_PMF_OPT, .status = 42,
	  .q = { .cap = CAP, ALL_OF_IT, .rsn = RSN_OK, .rsn_group = 4, .rsn_pair = 2, .rsn_akm = 2, .rsn_cap = 0x80 } },
	{ "refused: SAE without management frame protection", AP_SAE_PSK, .sae = 1, .status = 31, .q = { .cap = CAP, ALL_OF_IT, RSN(8, 0) } },
	{ "refused: SAE, open authentication and no PMKSA", AP_SAE, .status = 53, .q = { .cap = CAP, ALL_OF_IT, RSN(8, 0xc0) } },
	{ "refused: no RSN element, the AKM of the association before was SAE, no PMKSA", AP_SAE_PSK, .status = 53, .only = 2,
	  .q = { .cap = CAP, ALL_OF_IT } },
	{ "refused: WPS while the AP's registrar is not selected", AP_WPA2, .wps = 2, .status = 17, .q = { .cap = CAP, ALL_OF_IT, .wps = 1 } },
	{ "refused: no RSN element while the AP's registrar is not selected", AP_WPA2, .wps = 2, .status = 17, .q = { .cap = CAP, ALL_OF_IT } },
	{ "refused: the group ends while the request's P2P element is read", AP_WPA2, .go = 1, .flip = 1, .status = 10,
	  .q = { .cap = CAP, ALL_OF_IT, RSN(2, 0x80), .p2p = 1 } },
	{ "refused: no AID left", AP_WPA2_PMF_OPT, .full = 1, .status = 17, .only = 1, .q = { .cap = CAP, ALL_OF_IT, RSN(2, 0x80) } },
	{ "refused: no AID left, group owner", AP_WPA2, .go = 1, .full = 1, .status = 17, .only = 1,
	  .q = { .cap = CAP, ALL_OF_IT, RSN(2, 0), .p2p = 1 } },
};

/*
 * Whether the association a request makes protects its management frames:
 * the BSS takes part, and the RSN element of the request says the station
 * does. Not asked of the parser: read from what the case says of the BSS and
 * of the request.
 */
static int protects(const struct tcase *c)
{
	int bss = c->ap == AP_WPA2_PMF_OPT || c->ap == AP_WPA2_PMF_REQ || c->ap == AP_SAE || c->ap == AP_SAE_PSK;

	return bss && c->q.rsn == RSN_OK && (c->q.rsn_cap & 0x80);
}

/* the members of an entry that are the link's own: no request moves them */
static int links_own_kept(const struct sta_info *was, const struct sta_info *is)
{
	const struct ht_priv *a = &was->htpriv, *b = &is->htpriv;

	return !memcmp(was->link_state, is->link_state, sizeof(is->link_state)) &&
	       was->bpairwise_key_installed == is->bpairwise_key_installed && was->authalg == is->authalg &&
	       !memcmp(was->cmn.mac_addr, is->cmn.mac_addr, ETH_ALEN) && was->lock == is->lock &&
	       a->ht_option == b->ht_option && a->ampdu_enable == b->ampdu_enable && a->tx_amsdu_enable == b->tx_amsdu_enable &&
	       a->bss_coexist == b->bss_coexist && a->tx_amsdu_maxlen == b->tx_amsdu_maxlen &&
	       a->rx_ampdu_maxlen == b->rx_ampdu_maxlen && a->rx_ampdu_min_spacing == b->rx_ampdu_min_spacing &&
	       a->ch_offset == b->ch_offset && a->sgi_20m == b->sgi_20m && a->sgi_40m == b->sgi_40m &&
	       a->agg_enable_bitmap == b->agg_enable_bitmap && a->candidate_tid_bitmap == b->candidate_tid_bitmap &&
	       a->ldpc_cap == b->ldpc_cap && a->stbc_cap == b->stbc_cap && a->beamform_cap == b->beamform_cap &&
	       a->smps_cap == b->smps_cap;
}

/* The marker every byte of the interface's scratch entry holds when a request comes in: what the request before left. */
#define STALE 0xee

/* the AP, the station and the request of a case, ready to be received */
static struct sta_info *arrange(const struct tcase *c, int associated)
{
	struct sta_priv *sp = &ad.stapriv;
	struct sta_info *s;
	int i;

	world(c->ap, c->plain);
	s = station(associated ? 0xa5 : 0x5a, associated, c->sae ? WLAN_AUTH_SAE : WLAN_AUTH_OPEN);
	pmksa_cached = c->pmksa;
	if (c->wps) {
		wps_bcn_set = true;
		memcpy(wps_bcn.data, "\xdd\x09\x00\x50\xf2\x04\x10\x41\x00\x01", 10);
		wps_bcn.data[10] = c->wps == 1;
		wps_bcn.len = 11;
	}
	ad.wdinfo.role = c->go ? P2P_ROLE_GO : 0;
	role_flip_after = c->flip;
	force_fail = c->force;
	if (c->full)
		for (i = 0; i < NUM_STA; i++)
			sp->sta_aid[i] = &tbl[1];
	build(&c->q);
	memset(&sp->assoc_req_sta, STALE, sizeof(sp->assoc_req_sta));
	allocs = 0;
	return s;
}

/*
 * What the scratch entry names of its station (its address, its AID, how it
 * authenticated) is for the parsers and the answer to read: the entry takes
 * none of it back, so a parser that wrote one of them would write into
 * nothing. They are as the entry had them when the request came in. A request
 * that was refused ahead of the parsers never loaded the scratch entry.
 */
static int scratch_names_its_station(const struct sta_info *before)
{
	const struct sta_info *q = &ad.stapriv.assoc_req_sta;
	static const u8 stale[ETH_ALEN] = { STALE, STALE, STALE, STALE, STALE, STALE };

	if (!memcmp(q->cmn.mac_addr, stale, ETH_ALEN))
		return 1;
	return !memcmp(q->cmn.mac_addr, before->cmn.mac_addr, ETH_ALEN) && q->cmn.aid == before->cmn.aid &&
	       q->authalg == before->authalg;
}

static void run(const struct tcase *c, int associated)
{
	struct sta_priv *sp = &ad.stapriv;
	struct sta_info *s, before;
	struct line l = { .n = 0 }, at_join = { .n = 0 }, after = { .n = 0 };
	char name[200];
	unsigned int ret;
	long held;
	/* the parser of a group owner takes a buffer for the device info of a P2P element while it reads it, as it always did */
	int p2p_buf = c->go && c->q.p2p && !c->flip;

	snprintf(name, sizeof(name), "%s; %s", c->name, associated ? "associated" : "authenticated");
	s = arrange(c, associated);
	memcpy(&before, s, sizeof(before));
	held = live;

	ret = rx();

	CHECK(rec.rsp.n == 1 && rec.rsp.status == c->status, "%s: %d answers, status %u, not one with status %u", name,
	      rec.rsp.n, rec.rsp.status, c->status);
	CHECK(rec.rsp.type == (c->q.re ? WIFI_REASSOCRSP : WIFI_ASSOCRSP) && !memcmp(rec.rsp.mac, sta_mac, ETH_ALEN),
	      "%s: the answer is not the one to this request", name);
	CHECK(!shim_lock_errors && !shim_warnings && !wps_bcn_held, "%s: a lock or the AP's WPS element left held", name);
	CHECK(scratch_names_its_station(&before), "%s: a parser changed what the scratch entry names of its station", name);

	if (c->status) {
		/* refused: the entry is what it was, and so are the table and the interface */
		CHECK(ret == _FAIL, "%s: a refused request reported as taken", name);
		CHECK(!memcmp(&before, s, sizeof(before)), "%s: a refused request changed the entry of its station", name);
		/* the listen interval of the association before, not the request's: an AP's SA Query wait reads it */
		CHECK(s->listen_interval == before.listen_interval && before.listen_interval != listen_of(&c->q),
		      "%s: a refused request wrote its listen interval %u into the station's entry", name, listen_of(&c->q));
		if (memcmp(&before, s, sizeof(before))) {
			struct line w = { .n = 0 }, n = { .n = 0 };

			say_entry(&w, &before);
			say_entry(&n, s);
			fprintf(stderr, "  was %s\n  now %s\n", w.s, n.s);
		}
		CHECK(live == held, "%s: %ld allocations more held after a refusal", name, live - held);
		CHECK(allocs == p2p_buf, "%s: a refused request had the AP ask for memory %d times", name, allocs);
		CHECK(!rec.join_n && !rec.update_n && !rec.event_n, "%s: a refused request joined its station", name);
		CHECK(!rec.wfd_n, "%s: a refused request reached the interface's display session", name);
		CHECK(sp->asoc_list_cnt == associated && sp->auth_list_cnt == !associated &&
		      rtw_is_list_empty(&s->asoc_list) == !associated && rtw_is_list_empty(&s->auth_list) == !!associated,
		      "%s: a refused request moved its station between the lists", name);
		CHECK(c->full || sp->sta_aid[2] == (associated ? s : NULL), "%s: a refused request moved an AID", name);
		say_calls(&l);
		same_as_ever(name, &l, -1);
		return;
	}

	/* accepted */
	CHECK(ret == _SUCCESS, "%s: an accepted request reported as refused", name);
	CHECK(rec.join_n == 1 && rec.update_n == 1 && rec.event_n == 1 && rec.join_at < rec.update_at &&
	      rec.update_at < rec.rsp.at && rec.rsp.at < rec.event_at,
	      "%s: not one join, one update, the answer and the event, in this order", name);
	CHECK(rec.rsp.of == s, "%s: the answer to an accepted request is not built from the entry", name);
	CHECK((s->state & WIFI_FW_ASSOC_SUCCESS) && !(s->state & WIFI_FW_AUTH_SUCCESS), "%s: state %#x", name, s->state);
	CHECK(sp->asoc_list_cnt == 1 && sp->auth_list_cnt == 0 && !rtw_is_list_empty(&s->asoc_list) &&
	      rtw_is_list_empty(&s->auth_list), "%s: not on the list of associated stations alone", name);
	CHECK(s->expire_to == (associated ? 7 : 30), "%s: expiry %u", name, s->expire_to);
	CHECK(s->cmn.aid == (associated ? 3 : 1) && sp->sta_aid[s->cmn.aid - 1] == s, "%s: AID %u", name, s->cmn.aid);
	CHECK(s->passoc_req && s->assoc_req_len == flen && !memcmp(s->passoc_req, frame, flen), "%s: the request is not kept", name);
	/* the listen interval it gave, which an AP's SA Query wait reads (rtw_sa_query_wait()), there when the BSS took the station in */
	CHECK(s->listen_interval == listen_of(&c->q) && rec.joined.listen_interval == listen_of(&c->q),
	      "%s: listen interval %u kept (%u at the join), not %u", name, s->listen_interval, rec.joined.listen_interval, listen_of(&c->q));
	CHECK(live == held + !associated, "%s: %ld allocations more held, not the kept request alone", name, live - held);
	CHECK(allocs == 1 + p2p_buf, "%s: memory asked for %d times, not for the kept request alone", name, allocs);
	CHECK(links_own_kept(&before, s), "%s: the request moved a member that is the link's own", name);
	CHECK(rec.wfd_n == !!c->go && (!c->go || (rec.wfd_off == (c->q.re ? 34 : 28) && rec.wfd_len == flen - rec.wfd_off)),
	      "%s: %d calls for the display session's elements (offset %ld, %u bytes)", name, rec.wfd_n, rec.wfd_off, rec.wfd_len);

	/* the entry was complete when the BSS counted the station in */
	say_entry(&at_join, &rec.joined);
	say_entry(&after, s);
	CHECK(!strcmp(at_join.s, after.s), "%s: the entry changed after the BSS took the station in", name);

	/* the mark of management frame protection is this request's, whatever the entry had */
	CHECK(!!(s->flags & WLAN_STA_MFP) == protects(c),
	      "%s: the entry had the mark of management frame protection %s, the request %s it, and the entry has it %s", name,
	      (before.flags & WLAN_STA_MFP) ? "set" : "clear", protects(c) ? "negotiates" : "does not negotiate",
	      (s->flags & WLAN_STA_MFP) ? "set" : "clear");

	say_entry(&l, s);
	say(&l, " | ");
	say_calls(&l);
	same_as_ever(name, &l, protects(c));
}

/* ---- exits that never reach the parsers ------------------------------------- */

static const struct spec full_join = { .cap = CAP, ALL_OF_IT, RSN(2, 0x80) };

static void test_exits_ahead_of_the_request(void)
{
	struct sta_info *s, before;

	/* not an AP, or one that stops */
	world(AP_WPA2, 0);
	s = station(0xa5, 1, WLAN_AUTH_OPEN);
	build(&full_join);
	memcpy(&before, s, sizeof(before));
	ad.mlmeextpriv.mlmext_info.state = 0;
	CHECK(rx() == _FAIL && !rec.rsp.n && !rec.deauth_n && !memcmp(&before, s, sizeof(before)), "a request to an interface that is no AP did something");
	ad.mlmeextpriv.mlmext_info.state = WIFI_FW_AP_STATE;
	ad.mlmeextpriv.ap_stopping = 1;
	CHECK(rx() == _FAIL && !rec.rsp.n && !rec.deauth_n && !memcmp(&before, s, sizeof(before)), "a request to an AP that stops did something");
	ad.mlmeextpriv.ap_stopping = 0;
	radio_away = 1;
	CHECK(rx() == _FAIL && !rec.rsp.n && !rec.deauth_n && !memcmp(&before, s, sizeof(before)), "a request taken while the radio is away from the operating channel did something");
	radio_away = 0;

	/* shorter than its fixed fields */
	flen = 27;
	CHECK(rx() == _FAIL && !rec.rsp.n && !rec.deauth_n && !memcmp(&before, s, sizeof(before)), "a request without its fixed fields did something");

	/* a station the AP does not know, and one that has not authenticated */
	build(&full_join);
	frame[15] ^= 1;
	CHECK(rx() == _FAIL && !rec.rsp.n && rec.deauth_n == 1 && rec.deauth_limited == 1 && rec.deauth_reason == _RSON_CLS2_ && !memcmp(&before, s, sizeof(before)),
	      "a request of an unknown station: %d answers, %d deauthentications", rec.rsp.n, rec.deauth_n);
	world(AP_WPA2, 0);
	s = station(0x5a, 0, WLAN_AUTH_OPEN);
	s->state = 0x80;
	build(&full_join);
	memcpy(&before, s, sizeof(before));
	CHECK(rx() == _FAIL && !rec.rsp.n && rec.deauth_n == 1 && rec.deauth_limited == 1 && rec.deauth_reason == _RSON_CLS2_ && !memcmp(&before, s, sizeof(before)),
	      "a request of a station that has not authenticated: %d answers, %d deauthentications", rec.rsp.n, rec.deauth_n);

	/* SAE that waits for the verdict of its authentication */
	world(AP_SAE, 0);
	s = station(0x5a, 0, WLAN_AUTH_SAE);
	s->state = WIFI_FW_AUTH_NULL;
	build(&full_join);
	memcpy(&before, s, sizeof(before));
	CHECK(rx() == _SUCCESS && !rec.rsp.n && !rec.deauth_n && !memcmp(&before, s, sizeof(before)),
	      "a request ahead of the SAE verdict did something");

	/* a protected association: asked, and answered with the comeback, on the entry as it is */
	world(AP_WPA2_PMF_OPT, 0);
	s = station(0xa5, 1, WLAN_AUTH_OPEN);
	s->bpairwise_key_installed = _TRUE;
	build(&full_join);
	memcpy(&before, s, sizeof(before));
	CHECK(rx() == _FAIL && rec.sa_query_n == 1 && rec.rsp.n == 1 && rec.rsp.status == _STATS_REFUSED_TEMPORARILY_ &&
	      rec.rsp.of == s && !memcmp(&before, s, sizeof(before)) && live == 1,
	      "a request in the name of a protected association: %d queries, %d answers, status %u", rec.sa_query_n, rec.rsp.n, rec.rsp.status);
	world(AP_OPEN, 0);
}

/* ---- memory ----------------------------------------------------------------- */

static void test_no_memory(void)
{
	struct sta_info *s;
	int associated;

	for (associated = 0; associated < 2; associated++) {
		/*
		 * No memory at all: the handler asks for none until it has
		 * decided, so the request is taken as it always was, without
		 * the copy that is kept of it.
		 */
		world(AP_WPA2, 0);
		s = station(associated ? 0xa5 : 0x5a, associated, WLAN_AUTH_OPEN);
		build(&full_join);
		alloc_fail_at = 1;
		CHECK(rx() == _SUCCESS && rec.rsp.n == 1 && rec.rsp.status == _STATS_SUCCESSFUL_ && rec.join_n == 1 && rec.event_n == 1 &&
		      !s->passoc_req && !s->assoc_req_len && live == 0,
		      "no memory (%d): %d answers, status %u, %d joins", associated, rec.rsp.n, rec.rsp.status, rec.join_n);

		/* none for the copy of the request that is kept: the station joins without it, as it always did */
		world(AP_WPA2, 0);
		s = station(associated ? 0xa5 : 0x5a, associated, WLAN_AUTH_OPEN);
		build(&full_join);
		alloc_fail_size = flen;
		CHECK(rx() == _SUCCESS && rec.rsp.n == 1 && rec.rsp.status == _STATS_SUCCESSFUL_ && rec.join_n == 1 && rec.event_n == 1 &&
		      !s->passoc_req && !s->assoc_req_len && live == 0,
		      "no memory for the kept request (%d): %d answers, status %u, %d joins", associated, rec.rsp.n, rec.rsp.status, rec.join_n);
	}
	world(AP_OPEN, 0);
}

/* ---- the protection mark ---------------------------------------------------- */

/*
 * The runs above give an associated station an entry whose flags have the
 * mark of management frame protection set already, so a refusal that sets it
 * does not show there. Here every refused request meets an associated station
 * without the mark, and without the other flags a request can set: the entry
 * is what it was, to the bit.
 */
static void test_a_refusal_sets_no_flag(void)
{
	struct sta_info *s, before;
	size_t i;
	int n = 0;

	for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		const struct tcase *c = &cases[i];

		if (!c->status || c->only == 1)
			continue;
		s = arrange(c, 1);
		s->flags = 0;
		memcpy(&before, s, sizeof(before));
		rx();
		CHECK(rec.rsp.n == 1 && rec.rsp.status == c->status, "%s; no flags: %d answers, status %u", c->name, rec.rsp.n, rec.rsp.status);
		CHECK(s->flags == 0, "%s; no flags: a refused request set flags %#x of an associated station%s", c->name, s->flags,
		      (s->flags & WLAN_STA_MFP) ? ", the mark of management frame protection among them" : "");
		CHECK(!memcmp(&before, s, sizeof(before)), "%s; no flags: a refused request changed the entry of its station", c->name);
		n++;
	}
	CHECK(n >= 10, "only %d refusals met an associated station without flags", n);
	world(AP_OPEN, 0);
}

/* ---- what the entry says of its keys ---------------------------------------- */

/*
 * Whoever tells an entry that holds keys from one that never finished its
 * handshake reads the key management of the entry (dot8021xalg, wpa_psk) and
 * the mark of an installed pairwise key. The security parser clears the first
 * two before it reads a request: after a request that is refused each of them
 * is what the entry had. And no request, refused or accepted, moves the mark
 * of the key: only the key operations do.
 */
static void test_a_request_leaves_the_key_state(void)
{
	struct sta_info *s;
	size_t i;
	int refused = 0, accepted = 0;

	for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		const struct tcase *c = &cases[i];

		if (c->only == 1)
			continue;
		s = arrange(c, 1);
		/* a keyed association without management frame protection: its requests reach the parsers */
		s->flags = 0;
		s->bpairwise_key_installed = _TRUE;
		s->dot8021xalg = 1;
		s->wpa_psk = BIT(1);
		rx();
		CHECK(rec.rsp.n == 1 && rec.rsp.status == c->status, "%s; keyed: %d answers, status %u", c->name, rec.rsp.n, rec.rsp.status);
		CHECK(s->bpairwise_key_installed == _TRUE, "%s; keyed: the request took the mark of the pairwise key off the entry", c->name);
		if (!c->status) {
			accepted++;
			continue;
		}
		refused++;
		CHECK(s->dot8021xalg == 1, "%s; keyed: a refused request left dot8021xalg %d in the entry of its station, not 1", c->name,
		      (int)s->dot8021xalg);
		CHECK(s->wpa_psk == BIT(1), "%s; keyed: a refused request left wpa_psk %#x in the entry of its station, not %#x", c->name,
		      (unsigned int)s->wpa_psk, BIT(1));
	}
	CHECK(refused >= 10 && accepted >= 20, "only %d refused and %d accepted requests met a keyed station", refused, accepted);
	world(AP_OPEN, 0);
}

/* ---- the mark of an accepted request ---------------------------------------- */

/*
 * An entry outlives associations: a station that associated with management
 * frame protection once and comes back without it used to keep the mark, and
 * the AP then held the new association to the protection rules, which the
 * station does not follow. Every accepted request settles the mark, both
 * ways, from an entry that has it and from one that does not; a refused one
 * leaves it as it found it. The entry holds no key here: with the mark and a
 * key a request is not read at all (the exits ahead of the request).
 */
static void test_an_accepted_request_settles_the_mark(void)
{
	struct sta_info *s;
	size_t i;
	int associated, had, set = 0, cleared = 0, kept = 0;

	for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		const struct tcase *c = &cases[i];

		for (associated = 0; associated < 2; associated++) {
			if (c->only == 1 + !associated)
				continue;
			for (had = 0; had < 2; had++) {
				s = arrange(c, associated);
				s->bpairwise_key_installed = _FALSE;
				s->flags = had ? (s->flags | WLAN_STA_MFP) : (s->flags & ~WLAN_STA_MFP);
				rx();
				CHECK(rec.rsp.n == 1 && rec.rsp.status == c->status, "%s; mark %d: %d answers, status %u", c->name, had,
				      rec.rsp.n, rec.rsp.status);
				if (c->status) {
					CHECK(!!(s->flags & WLAN_STA_MFP) == had,
					      "%s; %s: a refused request %s the mark of management frame protection", c->name,
					      associated ? "associated" : "authenticated", had ? "cleared" : "set");
					kept++;
					continue;
				}
				CHECK(!!(s->flags & WLAN_STA_MFP) == protects(c),
				      "%s; %s: the mark of management frame protection was %s, the request %s it, and it is %s", c->name,
				      associated ? "associated" : "authenticated", had ? "set" : "clear",
				      protects(c) ? "negotiates" : "does not negotiate", (s->flags & WLAN_STA_MFP) ? "set" : "clear");
				if (had && !protects(c))
					cleared++;
				if (!had && protects(c))
					set++;
			}
		}
	}
	CHECK(set >= 6 && cleared >= 40 && kept >= 40, "only %d marks set, %d cleared and %d refusals met", set, cleared, kept);
	world(AP_OPEN, 0);
}

/* ---- the list --------------------------------------------------------------- */

/*
 * Every member of the entry that the parsers of a request touch is one the
 * entry takes from the scratch when the request is accepted, or one the
 * scratch is given for the parsers to read. A member a parser writes that is
 * not on the list would be lost; one it reads would be read as zero.
 */
static void test_every_parsed_member_is_taken(void)
{
	size_t i, j, missing = 0;

	CHECK(sizeof(parsed_members) / sizeof(parsed_members[0]) >= 30, "only %zu members found in the parsers",
	      sizeof(parsed_members) / sizeof(parsed_members[0]));
	for (i = 0; i < sizeof(parsed_members) / sizeof(parsed_members[0]); i++) {
		for (j = 0; j < sizeof(taken_members) / sizeof(taken_members[0]); j++)
			if (taken_members[j] && !strcmp(parsed_members[i], taken_members[j]))
				break;
		if (j == sizeof(taken_members) / sizeof(taken_members[0])) {
			missing++;
			fprintf(stderr, "  %s: parsed from a request, not on the list the entry takes\n", parsed_members[i]);
		}
	}
	CHECK(missing == 0, "%zu members a request's parsers touch are not taken through the scratch entry", missing);
}

int main(int argc, char **argv)
{
	size_t i;

	print = argc > 1 && !strcmp(argv[1], "--print");
	for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		if (cases[i].only != 2)
			run(&cases[i], 0);
		if (cases[i].only != 1)
			run(&cases[i], 1);
	}
	world(AP_OPEN, 0);
	if (print)
		return 0;
	test_exits_ahead_of_the_request();
	test_no_memory();
	test_a_refusal_sets_no_flag();
	test_a_request_leaves_the_key_state();
	test_an_accepted_request_settles_the_mark();
	test_every_parsed_member_is_taken();
	printf("assoc-req-test: %lu checks, %lu failures\n", checks, failures);
	return failures ? 1 : 0;
}

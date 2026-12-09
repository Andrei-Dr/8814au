// SPDX-License-Identifier: GPL-2.0
/*
 * WEXT setter tests: usage wext_setter_test [group]
 *
 * The groups (all by default):
 *   poc     the six bytes dd ff 00 50 f2 04 through SIOCSIWGENIE: a vendor
 *           element that claims 255 bytes in a buffer of 6
 *   bounds  every length of a WPS element, whole and cut short, alone and
 *           behind another element
 *
 * A request the handler refuses writes no setting and begins none: the
 * setting epoch (rtw_sec_epoch.h) is as it was, so a reset queued for the
 * last link still clears it, and one queued after is not stamped past.
 */
#include "wext_shim.h"

unsigned long t_getter_warnings;
struct t_point t_points[T_MAX_POINTS];
unsigned int t_npoints;

#include "setters_extract.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond, ...) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			fprintf(stderr, "%s:%d: %s: ", __FILE__, __LINE__, #cond); \
			fprintf(stderr, __VA_ARGS__); \
			fputc('\n', stderr); \
		} \
	} while (0)

static struct net_device t_dev;

/* a fresh interface: no settings, no link, no reset owed */
static _adapter *fresh(void)
{
	memset(&t_dev, 0, sizeof(t_dev));
	t_dev.priv.pwrctl.rf_pwrstate = rf_on;
	return &t_dev.priv;
}

/* SIOCSIWGENIE: the element run is in a buffer of exactly its length */
static int set_ie(_adapter *a, const u8 *ie, unsigned int n)
{
	char *p = malloc(n ? n : 1);
	int ret;

	memcpy(p, ie, n);
	ret = rtw_set_wpa_ie(a, p, (unsigned short)n);
	free(p);
	return ret;
}

struct snap {
	struct security_priv sec;
	struct rtw_sec_epoch epoch;
	u32 fw_state;
	unsigned int resets;
};

static void snap(const _adapter *a, struct snap *s)
{
	s->sec = a->securitypriv;
	s->epoch = a->sec_epoch;
	s->fw_state = a->mlmepriv.fw_state;
	s->resets = a->state_resets;
}

/* nothing written, no setting begun, no state cleared */
static int unchanged(const _adapter *a, const struct snap *s)
{
	return !memcmp(&a->securitypriv, &s->sec, sizeof(s->sec)) &&
	       !memcmp(&a->sec_epoch, &s->epoch, sizeof(s->epoch)) &&
	       a->mlmepriv.fw_state == s->fw_state && a->state_resets == s->resets;
}


static const u8 wps_oui[4] = { 0x00, 0x50, 0xf2, 0x04 };

/* WPA2-PSK, CCMP: version 1, group CCMP, one pairwise CCMP, one AKM PSK, capabilities */
static const u8 rsn_ccmp_psk[22] = {
	0x30, 0x14, 0x01, 0x00, 0x00, 0x0f, 0xac, 0x04, 0x01, 0x00, 0x00, 0x0f, 0xac, 0x04,
	0x01, 0x00, 0x00, 0x0f, 0xac, 0x02, 0x00, 0x00
};

static unsigned int put_wps(u8 *b, unsigned int len)
{
	unsigned int i;

	b[0] = 0xdd;
	b[1] = (u8)len;
	for (i = 0; i < len; i++)
		b[2 + i] = i < 4 ? wps_oui[i] : (u8)(0x40 + i);
	return 2 + len;
}

static void test_poc(void)
{
	static const u8 poc[6] = { 0xdd, 0xff, 0x00, 0x50, 0xf2, 0x04 };
	_adapter *a = fresh();
	struct snap s;

	snap(a, &s);
	CHECK(set_ie(a, poc, sizeof(poc)) == -EINVAL, "the 6-byte PoC is taken");
	CHECK(unchanged(a, &s), "the 6-byte PoC wrote a setting or began one (wps_ie_len %d)",
	      a->securitypriv.wps_ie_len);
	CHECK(a->securitypriv.wps_ie_len == 0 && !(a->mlmepriv.fw_state & WIFI_UNDER_WPS),
	      "the PoC's element is kept for the association request");
}

static void test_bounds(void)
{
	u8 b[MAX_WPA_IE_LEN + 8];
	unsigned int len, n, cut;
	struct snap s;

	/* a whole WPS element of every length that fits in a request */
	for (len = 0; 2 + len <= MAX_WPA_IE_LEN; len++) {
		_adapter *a = fresh();
		int ret;

		n = put_wps(b, len);
		ret = set_ie(a, b, n);
		if (n < RSN_HEADER_LEN) {
			CHECK(ret < 0, "a %u-byte request is taken", n);
			continue;
		}
		CHECK(ret == 0, "a whole vendor element of length %u is refused (%d)", len, ret);
		if (len >= 4) {
			CHECK(a->securitypriv.wps_ie_len == (int)n && !memcmp(a->securitypriv.wps_ie, b, n) &&
			      (a->mlmepriv.fw_state & WIFI_UNDER_WPS),
			      "the WPS element of length %u is not kept as handed over (kept %d bytes)",
			      len, a->securitypriv.wps_ie_len);
		} else {
			CHECK(a->securitypriv.wps_ie_len == 0 && !(a->mlmepriv.fw_state & WIFI_UNDER_WPS),
			      "a vendor element of length %u, too short for the WPS OUI, is kept as WPS", len);
		}
	}

	/* every WPS element cut short by every amount: refused, nothing written */
	for (len = 4; 2 + len <= MAX_WPA_IE_LEN; len++) {
		n = put_wps(b, len);
		for (cut = 1; cut <= len; cut++) {
			_adapter *a = fresh();

			if (n - cut < RSN_HEADER_LEN)
				break;
			snap(a, &s);
			CHECK(set_ie(a, b, n - cut) == -EINVAL, "a WPS element of length %u in %u bytes is taken",
			      len, n - cut);
			CHECK(unchanged(a, &s), "a WPS element of length %u in %u bytes wrote or began a setting",
			      len, n - cut);
		}
	}

	/* an RSN element alone: its settings are written, as a setting of the next association */
	{
		_adapter *a = fresh();

		CHECK(set_ie(a, rsn_ccmp_psk, sizeof(rsn_ccmp_psk)) == 0, "an RSN element is refused");
		CHECK(a->securitypriv.dot11AuthAlgrthm == dot11AuthAlgrthm_8021X &&
		      a->securitypriv.ndisauthtype == Ndis802_11AuthModeWPA2PSK &&
		      a->securitypriv.dot11PrivacyAlgrthm == _AES_ && a->securitypriv.dot118021XGrpPrivacy == _AES_ &&
		      !memcmp(a->securitypriv.supplicant_ie, rsn_ccmp_psk, sizeof(rsn_ccmp_psk)),
		      "the RSN element's settings are not written");
		CHECK(a->sec_epoch.writes_open == 1 && a->rcr_am_off == 1 && a->securitypriv.wps_ie_len == 0,
		      "the RSN element began no connect, or left a WPS element");
	}

	/* another element and a whole WPS element behind it: the WPS element is found and kept */
	b[0] = 0x7f;	/* extended capabilities */
	b[1] = 8;
	memset(b + 2, 0, 8);
	n = 10 + put_wps(b + 10, 20);
	{
		_adapter *a = fresh();

		CHECK(set_ie(a, b, n) == 0, "an element + WPS is refused");
		CHECK(a->securitypriv.wps_ie_len == 22 && !memcmp(a->securitypriv.wps_ie, b + 10, 22) &&
		      (a->mlmepriv.fw_state & WIFI_UNDER_WPS) && a->sec_epoch.writes_open == 1,
		      "the WPS element behind another element is not kept");
	}

	/* the same with the WPS element cut short by one byte, or with one byte left over: refused */
	{
		_adapter *a = fresh();

		snap(a, &s);
		CHECK(set_ie(a, b, n - 1) == -EINVAL, "an element + a WPS element cut by one byte is taken");
		CHECK(unchanged(a, &s), "an element + a cut WPS element wrote or began a setting");
		a = fresh();
		snap(a, &s);
		b[n] = 0xdd;
		CHECK(set_ie(a, b, n + 1) == -EINVAL, "an element + WPS + one byte is taken");
		CHECK(unchanged(a, &s), "an element + WPS + one byte wrote or began a setting");
	}
}









static const struct {
	const char *name;
	void (*run)(void);
} groups[] = {
	{ "poc", test_poc }, { "bounds", test_bounds }, 
	
};

int main(int argc, char **argv)
{
	unsigned int i, ran = 0;

	for (i = 0; i < sizeof(groups) / sizeof(groups[0]); i++) {
		if (argc > 1 && strcmp(argv[1], groups[i].name))
			continue;
		groups[i].run();
		ran++;
	}
	if (!ran) {
		fprintf(stderr, "no group %s\n", argv[1]);
		return 2;
	}
	printf("wext_setter_test: %lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}

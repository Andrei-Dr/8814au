// SPDX-License-Identifier: GPL-2.0
/*
 * Tests of include/rtw_pmf.h: the management frame protection rules that are
 * plain logic. See the Makefile.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int32_t s32;

#include "rtw_pmf.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond, ...) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			if (t_failures <= 20) { \
				fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); \
				fprintf(stderr, __VA_ARGS__); \
				fprintf(stderr, "\n"); \
			} \
		} \
	} while (0)

/*
 * rtw_pmf_rx_checked(): the protection rules hold from the BIP key on, and
 * from the pairwise key of a protecting peer on; with neither, nothing is
 * checked. rtw_pmf_bip_verifiable(): only with a BIP key.
 */
static void test_rx_checked(void)
{
	int bip, mfp, keyed;

	/* the link the rule was missing for: a peer marked as protecting, its pairwise key in, no BIP key in */
	CHECK(rtw_pmf_rx_checked(0, 1, 1), "a protecting peer with its pairwise key, no BIP key");
	/* a network without protection: a frame with the Protected bit is its handler's (shared-key authentication) */
	CHECK(!rtw_pmf_rx_checked(0, 0, 0), "no protection at all");
	CHECK(!rtw_pmf_rx_checked(0, 0, 1), "a peer with a pairwise key and no protection");
	/* the handshake is still on: the peer can protect nothing yet */
	CHECK(!rtw_pmf_rx_checked(0, 1, 0), "a protecting peer without its pairwise key");
	/* the callers hand over bits of flag words */
	CHECK(rtw_pmf_rx_checked(0, 0x400, 0x80), "flags given as bits");

	for (bip = 0; bip <= 1; bip++) {
		for (mfp = 0; mfp <= 1; mfp++) {
			for (keyed = 0; keyed <= 1; keyed++) {
				CHECK(!!rtw_pmf_rx_checked(bip, mfp, keyed) == (bip || (mfp && keyed)),
				      "checked: bip %d mfp %d keyed %d", bip, mfp, keyed);
				/* what is verified with the BIP key is checked at all */
				CHECK(!rtw_pmf_bip_verifiable(bip) || rtw_pmf_rx_checked(bip, mfp, keyed),
				      "verifiable and not checked: bip %d mfp %d keyed %d", bip, mfp, keyed);
			}
		}
	}
	CHECK(rtw_pmf_bip_verifiable(1) && rtw_pmf_bip_verifiable(0x10), "a BIP key verifies");
	CHECK(!rtw_pmf_bip_verifiable(0), "no BIP key verifies nothing");
}

/*
 * rtw_pmf_tx_group_protected(): a group-addressed robust frame the driver
 * sends is protected from the BIP key on, a group privacy Action frame of a
 * mesh vif whatever the BIP key; every other one goes as given.
 */
static void test_tx_group(void)
{
	int gp, mesh, bip;

	/* the frames that cost an allocation and the key lock for nothing: a deauthentication of a link without an IGTK */
	CHECK(!rtw_pmf_tx_group_protected(0, 0, 0), "a robust frame without a BIP key");
	CHECK(rtw_pmf_tx_group_protected(0, 0, 1), "a robust frame with the BIP key");
	/* a Mesh or Multihop Action frame of a STA or AP vif: as given without an IGTK, as before b8c3859e */
	CHECK(!rtw_pmf_tx_group_protected(1, 0, 0), "a group privacy frame of a vif that is not a mesh, no BIP key");
	CHECK(rtw_pmf_tx_group_protected(1, 0, 1), "a group privacy frame of a vif that is not a mesh, the BIP key in");
	/* a mesh vif protects its group privacy frames with the mesh group key, IGTK or not */
	CHECK(rtw_pmf_tx_group_protected(1, 1, 0), "a group privacy frame of a mesh vif");
	CHECK(!rtw_pmf_tx_group_protected(0, 1, 0), "a robust frame of a mesh vif without a BIP key");
	/* the callers hand over bits of flag words */
	CHECK(rtw_pmf_tx_group_protected(0, 0, 0x10), "the BIP key given as a bit");
	CHECK(rtw_pmf_tx_group_protected(1, 0x80, 0), "the mesh state given as a bit");

	for (gp = 0; gp <= 1; gp++)
		for (mesh = 0; mesh <= 1; mesh++)
			for (bip = 0; bip <= 1; bip++)
				CHECK(!!rtw_pmf_tx_group_protected(gp, mesh, bip) == ((gp && mesh) || bip),
				      "group: group privacy %d mesh %d bip %d", gp, mesh, bip);
}

/*
 * rtw_pmf_sta_mark(): a station's record that the association with its AP
 * protects management frames. What the driver holds for an AP's entry is
 * modeled here: the mark, whether this association's pairwise key is in,
 * whether a management group key sits in its slot (which the join empties,
 * and which the rule is not asked about), what the connect request said of
 * the association (rtw_pmf_sta_required()), and whether user space's own
 * side showed that protection was negotiated for it
 * (rtw_pmf_sta_negotiated()).
 */
struct sta_model {
	int mark, keyed, bip_slot, required, negotiated;
};

/* the one writer: the mark by the rule, with what the request said as it stands, then that */
static void m_event(struct sta_model *m, enum rtw_pmf_sta_event event, int own_mfp)
{
	m->mark = rtw_pmf_sta_mark(m->mark, event, own_mfp, m->keyed, m->required, m->negotiated);
	m->required = rtw_pmf_sta_required(m->required, event);
	m->negotiated = rtw_pmf_sta_negotiated(m->negotiated, event);
}

/* the driver's steps, as it takes them */
static void m_assoc(struct sta_model *m)
{
	/* a join with no connect request behind it: the keys of the last association are forgotten, then the mark settled */
	m->keyed = 0;
	m->bip_slot = 0;
	m_event(m, RTW_PMF_STA_ASSOC, 0);
}

/*
 * A join while a connect request may wait: what the request said, and
 * whether its own RSN element named a management group cipher (recorded
 * only beside the word), for the BSS that was joined.
 */
static void m_assoc_connect_cipher(struct sta_model *m, int req_waits, int req_required, int req_cipher, int bssid_same,
				   int roaming)
{
	m_assoc(m);
	if (rtw_pmf_connect_required(req_waits, req_required, bssid_same, roaming))
		m_event(m, RTW_PMF_STA_REQUIRED, 0);
	if (rtw_pmf_connect_required(req_waits, req_required && req_cipher, bssid_same, roaming))
		m_event(m, RTW_PMF_STA_CIPHER, 0);
}

/* a request whose element names the cipher, as a supplicant builds it for an AP it negotiates protection with */
static void m_assoc_connect(struct sta_model *m, int req_waits, int req_required, int bssid_same, int roaming)
{
	m_assoc_connect_cipher(m, req_waits, req_required, 1, bssid_same, roaming);
}

static void m_pairwise_own(struct sta_model *m, int own_mfp)
{
	m->keyed = 1;
	m_event(m, RTW_PMF_STA_PTK, own_mfp);
}

static void m_pairwise(struct sta_model *m)
{
	m_pairwise_own(m, 1);
}

static void m_igtk(struct sta_model *m, int own_mfp)
{
	m->bip_slot = 1;
	m_event(m, RTW_PMF_STA_IGTK, own_mfp);
}

static void test_sta_mark(void)
{
	struct sta_model m;
	int mark, own, keyed, req, i;
	int waits, same, roaming;

	/* every event, every input, against the rule written out; what user space's side showed is taken as shown here, and asked below */
	for (mark = 0; mark <= 1; mark++)
		for (own = 0; own <= 1; own++)
			for (keyed = 0; keyed <= 1; keyed++)
				for (req = 0; req <= 1; req++) {
					/* clear at every association: whatever the mark was, whoever takes part, whatever was kept */
					CHECK(!rtw_pmf_sta_mark(mark, RTW_PMF_STA_ASSOC, own, keyed, req, 1),
					      "an association begins with the mark set (was %d, own %d, keyed %d, required %d)", mark, own, keyed, req);
					CHECK(rtw_pmf_sta_mark(mark, RTW_PMF_STA_REQUIRED, own, keyed, req, 1) == mark,
					      "what the request said moves the mark: mark %d, own %d, keyed %d, required %d", mark, own, keyed, req);
					CHECK(rtw_pmf_sta_mark(mark, RTW_PMF_STA_IGTK, own, keyed, req, 1) == (mark || (own && keyed)),
					      "a management group key: mark %d, own %d, keyed %d, required %d", mark, own, keyed, req);
					CHECK(rtw_pmf_sta_mark(mark, RTW_PMF_STA_PTK, own, keyed, req, 1) == (mark || (own && keyed && req)),
					      "a pairwise key: mark %d, own %d, keyed %d, required %d", mark, own, keyed, req);
				}
	CHECK(!rtw_pmf_sta_mark(0x400, RTW_PMF_STA_ASSOC, 1, 1, 1, 1), "the mark given as a bit of the flags");
	/* the callers hand over bits of flag words; the answer is 0 or 1 */
	CHECK(rtw_pmf_sta_mark(0x400, RTW_PMF_STA_IGTK, 0, 0, 0, 0) == 1, "a mark given as a bit is not kept as 1");
	CHECK(rtw_pmf_sta_mark(0x400, RTW_PMF_STA_REQUIRED, 0, 0, 0, 0) == 1, "a mark given as a bit is not kept as 1 by the request's event");
	CHECK(rtw_pmf_sta_mark(0, RTW_PMF_STA_IGTK, 2, 0x80, 0, 0) == 1, "the inputs given as bits");
	CHECK(rtw_pmf_sta_mark(0, RTW_PMF_STA_PTK, 2, 0x80, 0x10, 0x20) == 1, "the inputs of the pairwise key given as bits");
	/* and with what user space's own side showed: only the pairwise key asks it, and the element's event moves no mark */
	for (i = 0; i < 32; i++) {
		int neg = (i >> 4) & 1;

		mark = i & 1;
		own = (i >> 1) & 1;
		keyed = (i >> 2) & 1;
		req = (i >> 3) & 1;
		CHECK(!rtw_pmf_sta_mark(mark, RTW_PMF_STA_ASSOC, own, keyed, req, neg), "an association begins with the mark set (inputs %x)", i);
		CHECK(rtw_pmf_sta_mark(mark, RTW_PMF_STA_REQUIRED, own, keyed, req, neg) == mark, "what the request said moves the mark (inputs %x)", i);
		CHECK(rtw_pmf_sta_mark(mark, RTW_PMF_STA_CIPHER, own, keyed, req, neg) == mark,
		      "what the request's element named moves the mark (inputs %x)", i);
		CHECK(rtw_pmf_sta_mark(mark, RTW_PMF_STA_IGTK, own, keyed, req, neg) == (mark || (own && keyed)),
		      "a management group key (inputs %x)", i);
		CHECK(rtw_pmf_sta_mark(mark, RTW_PMF_STA_PTK, own, keyed, req, neg) == (mark || (own && keyed && req && neg)),
		      "a pairwise key (inputs %x)", i);
	}
	CHECK(!rtw_pmf_sta_mark(0, RTW_PMF_STA_PTK, 1, 1, 1, 0), "the word of a request marks by itself at the pairwise key");

	/* what the request said: taken by its event, forgotten by every join, kept through the keys */
	for (req = 0; req <= 1; req++) {
		CHECK(rtw_pmf_sta_required(req, RTW_PMF_STA_ASSOC) == 0, "a join keeps what was said of the association before (%d)", req);
		CHECK(rtw_pmf_sta_required(req, RTW_PMF_STA_REQUIRED) == 1, "the request's word is not taken (%d)", req);
		CHECK(rtw_pmf_sta_required(req, RTW_PMF_STA_IGTK) == req, "a management group key moves what the request said (%d)", req);
		CHECK(rtw_pmf_sta_required(req, RTW_PMF_STA_CIPHER) == req, "what the request's element named moves what the request said (%d)", req);
		CHECK(rtw_pmf_sta_required(req, RTW_PMF_STA_PTK) == req, "a pairwise key moves what the request said (%d)", req);
	}
	CHECK(rtw_pmf_sta_required(0x10, RTW_PMF_STA_PTK) == 1, "what the request said, kept as a bit");

	/* what user space's side showed: the element's cipher and a management group key show it, every join forgets it */
	for (req = 0; req <= 1; req++) {
		CHECK(rtw_pmf_sta_negotiated(req, RTW_PMF_STA_ASSOC) == 0, "a join keeps what the association before showed (%d)", req);
		CHECK(rtw_pmf_sta_negotiated(req, RTW_PMF_STA_CIPHER) == 1, "a management group cipher in the request's element is not taken (%d)", req);
		CHECK(rtw_pmf_sta_negotiated(req, RTW_PMF_STA_IGTK) == 1, "a management group key that was handed over is not taken (%d)", req);
		CHECK(rtw_pmf_sta_negotiated(req, RTW_PMF_STA_REQUIRED) == req, "the word of a request shows by itself that protection was negotiated (%d)", req);
		CHECK(rtw_pmf_sta_negotiated(req, RTW_PMF_STA_PTK) == req, "a pairwise key shows by itself that protection was negotiated (%d)", req);
	}
	CHECK(rtw_pmf_sta_negotiated(0x10, RTW_PMF_STA_PTK) == 1, "what user space's side showed, kept as a bit");

	/* the join a request asked for: one that waits, that required protection of a BSS, that BSS, no roam */
	for (waits = 0; waits <= 1; waits++)
		for (req = 0; req <= 1; req++)
			for (same = 0; same <= 1; same++)
				for (roaming = 0; roaming <= 1; roaming++)
					CHECK(rtw_pmf_connect_required(waits, req, same, roaming) == (waits && req && same && !roaming),
					      "the join of a request: waits %d, required %d, same BSS %d, roaming %d", waits, req, same, roaming);
	CHECK(rtw_pmf_connect_required(2, 4, 8, 0) == 1, "the inputs of the request given as bits");

	/* a first handshake with an AP that protects: pairwise key, group key, management group key */
	memset(&m, 0, sizeof(m));
	m_assoc(&m);
	CHECK(!m.mark, "marked before any key");
	m_pairwise(&m);
	CHECK(!m.mark, "marked by the pairwise key: nothing says yet that the AP takes part");
	CHECK(!rtw_pmf_rx_checked(0, m.mark, m.keyed), "between the pairwise key and the management group key the rules hold");
	m_igtk(&m, 1);
	CHECK(m.mark, "the management group key of the association does not mark it");
	CHECK(rtw_pmf_rx_checked(0, m.mark, m.keyed), "a marked AP with its pairwise key is not held to the rules");

	/* (i) once marked, never cleared before the association ends: group rekeys, a pairwise rekey */
	for (i = 0; i < 4; i++) {
		m_igtk(&m, 1);
		CHECK(m.mark, "group rekey %d cleared the mark", i);
		m_pairwise(&m);
		CHECK(m.mark, "pairwise rekey %d cleared the mark", i);
	}
	for (own = 0; own <= 1; own++)
		for (keyed = 0; keyed <= 1; keyed++)
			CHECK(rtw_pmf_sta_mark(1, RTW_PMF_STA_IGTK, own, keyed, 0, 0) == 1,
			      "a mark that is set is cleared by a management group key (own %d, keyed %d)", own, keyed);

	/*
	 * (ii) the management group key of an earlier association is not this
	 * association's: the join forgets it, so the next association starts
	 * clear with an empty slot, and stays clear with its pairwise key in
	 * until a management group key is handed over in it.
	 */
	m_assoc(&m);
	CHECK(!m.bip_slot && !m.mark, "the key of the association before marks the next");
	m_pairwise(&m);
	/* the same AP again, without protection this time (another profile): no management group key comes */
	CHECK(!m.bip_slot && !m.mark, "the key of the association before marks the next once its pairwise key is in");
	CHECK(!rtw_pmf_rx_checked(m.bip_slot, m.mark, m.keyed),
	      "an association without a management group key of its own is held to the rules");

	/*
	 * (iii) a roam the driver makes by itself starts clear and is settled
	 * by the new handshake. A group rekey of the AP it left can cross the
	 * roam: its management group key arrives before the new association
	 * has a pairwise key, and marks nothing.
	 */
	memset(&m, 0, sizeof(m));
	m_assoc(&m);
	m_pairwise(&m);
	m_igtk(&m, 1);
	CHECK(m.mark, "the first AP is not marked");
	m_assoc(&m);					/* the roam */
	CHECK(!m.mark, "a roam keeps the mark of the AP it left");
	m_igtk(&m, 1);					/* the old AP's rekey, late */
	CHECK(!m.mark, "a management group key ahead of the pairwise key marks the new association");
	m_pairwise(&m);					/* the new handshake, with an AP that does not protect */
	CHECK(!m.mark, "the new association is marked with no management group key of its own");
	m_assoc(&m);					/* and on: an AP that protects */
	m_pairwise(&m);
	m_igtk(&m, 1);
	CHECK(m.mark, "the new handshake does not settle the mark");

	/*
	 * The keys in the other order (a supplicant that hands the management
	 * group key over ahead of the pairwise key): the first one finds no
	 * pairwise key and marks nothing, and the link is as one without
	 * protection until its first group rekey. Not a broken link: the BIP
	 * key is in its slot, so the receive rules hold, and they pass the
	 * unprotected frames of an AP that is not marked.
	 */
	memset(&m, 0, sizeof(m));
	m_assoc(&m);
	m_igtk(&m, 1);
	CHECK(!m.mark, "a management group key ahead of the pairwise key marks the association");
	m_pairwise(&m);
	CHECK(!m.mark && m.bip_slot, "the pairwise key marks the association");
	m_igtk(&m, 1);					/* the first group rekey */
	CHECK(m.mark, "the first group rekey does not mark the association");

	/*
	 * A connect request that requires protection and names the BSS: the
	 * pairwise key marks the association, with no wait for the management
	 * group key, and on a link whose handshake hands none over.
	 */
	memset(&m, 0, sizeof(m));
	m_assoc_connect(&m, 1, 1, 1, 0);
	CHECK(!m.mark && m.required, "the request's word marks before any key, or is not kept");
	m_pairwise(&m);
	CHECK(m.mark, "the pairwise key of an association that was required to protect does not mark it");
	CHECK(rtw_pmf_rx_checked(m.bip_slot, m.mark, m.keyed), "such a link without a management group key is not held to the rules");
	m_igtk(&m, 1);
	CHECK(m.mark && m.required, "the management group key behind it moved the mark or the word");
	/* the same with the keys in the other order: the pairwise key settles it, no group rekey is waited for */
	memset(&m, 0, sizeof(m));
	m_assoc_connect(&m, 1, 1, 1, 0);
	m_igtk(&m, 1);
	CHECK(!m.mark, "a management group key ahead of the pairwise key marks a required association");
	m_pairwise(&m);
	CHECK(m.mark, "the pairwise key behind the management group key does not mark a required association");

	/*
	 * The word is of one association. From that AP the driver roams by
	 * itself to one that does not protect: no request waits, so nothing
	 * is taken over, and the pairwise key of the new handshake marks
	 * nothing. Kept, the word would hold an honest AP to the rules.
	 */
	m_assoc_connect(&m, 0, 1, 1, 1);
	CHECK(!m.mark && !m.required, "a roam keeps the mark or the word of the request before");
	m_pairwise(&m);
	CHECK(!m.mark, "the pairwise key of a roam's handshake marks by the word of the request before");
	CHECK(!rtw_pmf_rx_checked(m.bip_slot, m.mark, m.keyed), "an AP without protection is held to the rules after a roam");
	/* and to one that protects: marked by its management group key, as any association without a request */
	m_assoc_connect(&m, 0, 1, 1, 1);
	m_pairwise(&m);
	CHECK(!m.mark, "the pairwise key of a roam's handshake marks");
	m_igtk(&m, 1);
	CHECK(m.mark, "the management group key of a roam's handshake does not mark");

	/* a request that names another BSS than the one joined, one without the word, a roam under a request that waits */
	memset(&m, 0, sizeof(m));
	m_assoc_connect(&m, 1, 1, 0, 0);
	m_pairwise(&m);
	CHECK(!m.mark && !m.required, "a request marks another BSS than the one it names");
	m_assoc_connect(&m, 1, 0, 1, 0);
	m_pairwise(&m);
	CHECK(!m.mark && !m.required, "a request that does not require protection marks");
	m_assoc_connect(&m, 1, 1, 1, 1);
	m_pairwise(&m);
	CHECK(!m.mark && !m.required, "a roam takes the word of a request");
	/* a reassociation by a new request starts over: forgotten, then taken again */
	m_assoc_connect(&m, 1, 1, 1, 0);
	m_pairwise(&m);
	CHECK(m.mark, "a second required association is not marked");
	m_assoc_connect(&m, 1, 0, 1, 0);
	m_pairwise(&m);
	CHECK(!m.mark, "the word of the request before marks the next association");

	/* a station that does not take part is never marked, whatever is asked of it and whatever key is handed to it */
	memset(&m, 0, sizeof(m));
	m_assoc_connect(&m, 1, 1, 1, 0);
	m_pairwise_own(&m, 0);
	m_igtk(&m, 0);
	CHECK(!m.mark, "a station that does not take part marks its AP");

	/*
	 * The link the scan's element used to decide: a profile that can
	 * protect and an AP that does not. No management group key comes, the
	 * AP's unprotected deauthentication and Block Ack action frames are
	 * taken, with its pairwise key in.
	 */
	memset(&m, 0, sizeof(m));
	m_assoc(&m);
	m_pairwise(&m);
	CHECK(!(rtw_pmf_rx_checked(0, m.mark, m.keyed) && m.mark), "an AP that does not protect is held to the rules");
	/* and an AP that does: its unprotected deauthentication is refused from the management group key on */
	m_igtk(&m, 1);
	CHECK(rtw_pmf_rx_checked(0, m.mark, m.keyed) && m.mark, "an AP that protects is not held to the rules");
}

/*
 * The word of a connect request does not mark by itself. The links a
 * request that requires protection of its BSS makes, by what user space's
 * own side shows of them. Nothing here is an element of the AP: the rule
 * has no such input, so a beacon or a probe response sent in the AP's name,
 * with the capability or without it, changes none of these rows.
 */
static void test_sta_links(void)
{
	static const struct {
		const char *what;
		int cipher;		/* the request's own RSN element names a management group cipher */
		int igtk;		/* a management group key: 0 none, 1 behind the pairwise key, 2 ahead of it */
		int at_ptk, at_end;	/* marked once the pairwise key is in; once every key is */
	} links[] = {
		/* a supplicant that selected a cipher for an AP whose element has the capable bit, and names it */
		{ "an AP that protects", 1, 1, 1, 1 },
		{ "an AP that protects and hands no management group key over", 1, 0, 1, 1 },
		/*
		 * a supplicant that says "required" of an AP whose element sets the
		 * required bit without the capable bit: no cipher selected, none
		 * named, no management group key taken
		 */
		{ "an AP that requires protection without the capability", 0, 0, 0, 0 },
		/* a supplicant that hands the management group key over first, the cipher named or not */
		{ "the management group key first, no cipher named", 0, 2, 1, 1 },
		{ "the management group key first, the cipher named", 1, 2, 1, 1 },
		/* no cipher named, the keys in the usual order: marked by the management group key, as without a request */
		{ "no cipher named, the management group key behind the pairwise key", 0, 1, 0, 1 },
	};
	struct sta_model m;
	unsigned int i;

	for (i = 0; i < sizeof(links) / sizeof(links[0]); i++) {
		memset(&m, 0, sizeof(m));
		m_assoc_connect_cipher(&m, 1, 1, links[i].cipher, 1, 0);
		CHECK(m.required && m.negotiated == links[i].cipher, "%s: the word or the element's cipher is not kept as given", links[i].what);
		if (links[i].igtk == 2)
			m_igtk(&m, 1);
		CHECK(!m.mark, "%s: marked ahead of the pairwise key", links[i].what);
		m_pairwise(&m);
		CHECK(m.mark == links[i].at_ptk, "%s: mark %d at the pairwise key, want %d", links[i].what, m.mark, links[i].at_ptk);
		if (links[i].igtk == 1)
			m_igtk(&m, 1);
		m_pairwise(&m);		/* a pairwise rekey moves nothing */
		CHECK(m.mark == links[i].at_end, "%s: mark %d with every key in, want %d", links[i].what, m.mark, links[i].at_end);
		/* an unmarked AP's unprotected deauthentication and Block Ack frames are taken, a marked one's refused */
		CHECK(rtw_pmf_rx_checked(0, m.mark, m.keyed) == links[i].at_end, "%s: held to the rules %d, want %d", links[i].what,
		      rtw_pmf_rx_checked(0, m.mark, m.keyed), links[i].at_end);
	}

	/* the cipher of a request without the word, for another BSS, or on a roam of the driver is not kept */
	memset(&m, 0, sizeof(m));
	m_assoc_connect_cipher(&m, 1, 0, 1, 1, 0);
	CHECK(!m.required && !m.negotiated, "the element's cipher is kept for a request that does not require protection");
	m_assoc_connect_cipher(&m, 1, 1, 1, 0, 0);
	CHECK(!m.required && !m.negotiated, "the element's cipher is kept for another BSS than the request names");
	m_assoc_connect_cipher(&m, 1, 1, 1, 1, 1);
	CHECK(!m.required && !m.negotiated, "the element's cipher is kept on a roam of the driver");

	/* what one association showed is not the next one's: a roam from an AP that protects to one that does not */
	memset(&m, 0, sizeof(m));
	m_assoc_connect_cipher(&m, 1, 1, 1, 1, 0);
	m_pairwise(&m);
	m_igtk(&m, 1);
	CHECK(m.mark && m.negotiated, "an AP that protects is not marked");
	m_assoc_connect_cipher(&m, 0, 1, 1, 1, 1);
	CHECK(!m.mark && !m.required && !m.negotiated, "a roam keeps what the association before showed");
	m_pairwise(&m);
	CHECK(!m.mark, "the pairwise key of a roam's handshake marks by what the association before showed");
}

/*
 * rtw_sa_query_sent() and rtw_sa_query_answer(): a response is the answer
 * only if it carries the identifier of a request that is out, of the
 * association the station has now.
 */
static void test_sa_query_answer(void)
{
	static const u16 ids[] = { 0, 1, 2, 0x00ff, 0x0100, 0x1234, 0x3412, 0x7fff, 0x8000, 0xfffe, 0xffff };
	struct rtw_sa_query q;
	unsigned int i, j, n;

	/* nothing is asked: nothing is an answer */
	memset(&q, 0, sizeof(q));
	for (i = 0; i < sizeof(ids) / sizeof(ids[0]); i++)
		CHECK(!rtw_sa_query_answer(&q, 1, ids[i]), "an answer to no request (%04x)", ids[i]);

	/* one request: its identifier answers, once; every other one does not, and leaves the request out */
	for (i = 0; i < sizeof(ids) / sizeof(ids[0]); i++) {
		memset(&q, 0, sizeof(q));
		rtw_sa_query_sent(&q, 1, ids[i]);
		for (j = 0; j < sizeof(ids) / sizeof(ids[0]); j++)
			if (j != i)
				CHECK(!rtw_sa_query_answer(&q, 1, ids[j]), "%04x answers a request with %04x", ids[j], ids[i]);
		CHECK(q.sent == 1, "a response that is no answer took the request away");
		CHECK(rtw_sa_query_answer(&q, 1, ids[i]), "the identifier %04x of the request is no answer", ids[i]);
		CHECK(q.sent == 0, "an answered request is still out");
		CHECK(!rtw_sa_query_answer(&q, 1, ids[i]), "the answer %04x counts twice", ids[i]);
	}

	/* several requests: the identifier of any of them answers, and then all of them are over */
	for (n = 2; n <= RTW_SA_QUERY_TRIES; n++) {
		for (i = 0; i < n; i++) {
			memset(&q, 0, sizeof(q));
			for (j = 0; j < n; j++)
				rtw_sa_query_sent(&q, 1, (u16)(0x100 + j));
			CHECK(q.sent == n, "%u requests are %u", n, q.sent);
			CHECK(!rtw_sa_query_answer(&q, 1, (u16)(0x100 + n)), "the next identifier answers");
			CHECK(!rtw_sa_query_answer(&q, 1, 0x00ff), "the identifier before the first answers");
			CHECK(rtw_sa_query_answer(&q, 1, (u16)(0x100 + i)), "request %u of %u is not answered by its identifier", i, n);
			for (j = 0; j < n; j++)
				CHECK(!rtw_sa_query_answer(&q, 1, (u16)(0x100 + j)), "request %u still out after the answer", j);
		}
	}

	/* more requests than the table holds: the oldest are forgotten, the newest answer */
	for (i = 0; i < RTW_SA_QUERY_TRIES + 2; i++) {
		memset(&q, 0, sizeof(q));
		for (j = 0; j < RTW_SA_QUERY_TRIES + 2; j++)
			rtw_sa_query_sent(&q, 1, (u16)(0x200 + j));
		CHECK(q.sent == RTW_SA_QUERY_TRIES, "the table holds %u", q.sent);
		CHECK(!!rtw_sa_query_answer(&q, 1, (u16)(0x200 + i)) == (i >= 2), "request %u of %u", i, RTW_SA_QUERY_TRIES + 2);
	}

	/* the requests of an earlier association: its answers are none, and a new request starts over */
	memset(&q, 0, sizeof(q));
	rtw_sa_query_sent(&q, 1, 0x300);
	rtw_sa_query_sent(&q, 1, 0x301);
	CHECK(!rtw_sa_query_answer(&q, 0, 0x300), "an answer to a request of an earlier association");
	CHECK(q.sent == 0 && !rtw_sa_query_answer(&q, 1, 0x301), "a request of an earlier association is still out");
	rtw_sa_query_sent(&q, 1, 0x300);
	rtw_sa_query_sent(&q, 0, 0x400);
	CHECK(q.sent == 1, "a request of an earlier association kept with the new one");
	CHECK(!rtw_sa_query_answer(&q, 1, 0x300) && rtw_sa_query_answer(&q, 1, 0x400), "the new association's request");
}

/*
 * The procedure in time, as the driver runs it: a cause starts it with a
 * request, the retry timer sends the next ones, an answer to any of them
 * ends it, and the timer that finds every try spent ends the association.
 * tick() is the timer firing; it answers what the driver does then.
 */
static u16 next_tid;

static enum rtw_sa_query_due tick(struct rtw_sa_query *q, int live, int can_send)
{
	enum rtw_sa_query_due due = rtw_sa_query_expired(q, live);

	if (due == RTW_SA_QUERY_RESEND) {
		if (can_send)
			rtw_sa_query_sent(q, live, next_tid++);
		else
			rtw_sa_query_missed(q);
	}
	return due;
}

static void test_sa_query_retry(void)
{
	struct rtw_sa_query q;
	unsigned int answer_at, i, t;
	u16 first;

	CHECK(RTW_SA_QUERY_TRIES * RTW_SA_QUERY_RETRY_MS >= 1000 && (RTW_SA_QUERY_TRIES - 1) * RTW_SA_QUERY_RETRY_MS < 1000,
	      "%d tries %d ms apart are not the tries of one second", RTW_SA_QUERY_TRIES, RTW_SA_QUERY_RETRY_MS);

	/* no answer: a request at the start and at every tick but the last, which is the timeout */
	memset(&q, 0, sizeof(q));
	next_tid = 0x500;
	CHECK(rtw_sa_query_begin(&q, 0), "a first cause starts nothing");
	rtw_sa_query_sent(&q, 0, next_tid++);
	for (t = 1; t < RTW_SA_QUERY_TRIES; t++) {
		CHECK(!rtw_sa_query_begin(&q, 1), "a cause starts a second procedure at tick %u", t);
		CHECK(tick(&q, 1, 1) == RTW_SA_QUERY_RESEND && q.sent == t + 1, "tick %u: no request %u", t, t + 1);
	}
	CHECK(tick(&q, 1, 1) == RTW_SA_QUERY_TIMEOUT, "every try spent is no timeout");
	CHECK(q.sent == 0 && tick(&q, 1, 1) == RTW_SA_QUERY_IDLE, "the procedure goes on behind its timeout");
	CHECK(rtw_sa_query_begin(&q, 1), "no new procedure after a timeout");

	/* an answer to the request of any try ends it at any tick: no more requests, no timeout */
	for (answer_at = 0; answer_at < RTW_SA_QUERY_TRIES; answer_at++) {
		for (i = 0; i <= answer_at; i++) {
			memset(&q, 0, sizeof(q));
			next_tid = first = 0x600;
			CHECK(rtw_sa_query_begin(&q, 1), "a cause with nothing running starts nothing");
			rtw_sa_query_sent(&q, 1, next_tid++);
			for (t = 0; t < answer_at; t++)
				tick(&q, 1, 1);
			CHECK(rtw_sa_query_answer(&q, 1, (u16)(first + i)), "request %u of %u is not answered", i, answer_at + 1);
			CHECK(tick(&q, 1, 1) == RTW_SA_QUERY_IDLE, "the timer acts after the answer");
			CHECK(rtw_sa_query_begin(&q, 1), "no new procedure after an answer");
		}
	}

	/* requests that could not be sent are tries all the same: the timeout comes at the same tick */
	memset(&q, 0, sizeof(q));
	next_tid = 0x700;
	rtw_sa_query_begin(&q, 1);
	rtw_sa_query_sent(&q, 1, next_tid++);
	for (t = 1; t < RTW_SA_QUERY_TRIES; t++)
		CHECK(tick(&q, 1, 0) == RTW_SA_QUERY_RESEND && q.sent == t + 1, "a missed try %u is not counted", t);
	CHECK(rtw_sa_query_answer(&q, 1, 0x700), "the one request that went out is not answered behind missed tries");
	rtw_sa_query_begin(&q, 1);
	rtw_sa_query_sent(&q, 1, next_tid++);
	for (t = 1; t < RTW_SA_QUERY_TRIES; t++)
		tick(&q, 1, 0);
	CHECK(tick(&q, 1, 0) == RTW_SA_QUERY_TIMEOUT, "missed tries put the timeout off");
	/* nothing was ever sent: nothing to miss */
	memset(&q, 0, sizeof(q));
	rtw_sa_query_missed(&q);
	CHECK(q.sent == 0, "a missed try with no procedure starts one");

	/* the procedure of an earlier association: its timer finds nothing, and a cause starts a new one */
	memset(&q, 0, sizeof(q));
	rtw_sa_query_begin(&q, 1);
	rtw_sa_query_sent(&q, 1, 0x800);
	CHECK(rtw_sa_query_begin(&q, 0) && q.sent == 0, "a procedure of an earlier association holds a new one off");
	rtw_sa_query_sent(&q, 1, 0x800);
	CHECK(tick(&q, 0, 1) == RTW_SA_QUERY_IDLE && q.sent == 0, "the timer acts for an earlier association");
}

/*
 * An answer arrives on one CPU while the retry timer's handler, on another,
 * is about to send the next request. The handler has decided to send; the
 * answer ends the procedure and stops the timer, waiting for the handler;
 * the handler's request puts itself on record and arms the timer, which the
 * waiting stop then takes away. What is on record then has no timer behind
 * it. The answer path settles it once the stop has returned: nothing is
 * asked, and the next cause starts a procedure.
 */
static void test_sa_query_answer_meets_retry(void)
{
	struct rtw_sa_query q;
	unsigned int before, t;

	for (t = 1; t < RTW_SA_QUERY_TRIES; t++) {
		memset(&q, 0, sizeof(q));
		next_tid = 0x900;
		rtw_sa_query_begin(&q, 1);
		rtw_sa_query_sent(&q, 1, next_tid++);
		for (before = 1; before < t; before++)
			tick(&q, 1, 1);

		/* the handler: the timer fired, another request is due; it lets the lock go to send it */
		CHECK(rtw_sa_query_expired(&q, 1) == RTW_SA_QUERY_RESEND, "try %u: no request due", t);
		before = q.sent;
		/* the other CPU: the answer to the first request; the stop of the timer waits for the handler */
		CHECK(rtw_sa_query_answer(&q, 1, 0x900), "try %u: the answer is not taken", t);
		/* the handler goes on: its request is on record, its timer armed; the same count reads as a missed try */
		rtw_sa_query_sent(&q, 1, next_tid++);
		if (q.sent == before)
			rtw_sa_query_missed(&q);
		CHECK(q.sent > 0, "try %u: the model lost the request the handler sent", t);
		/* the stop returns, having taken the timer the handler armed: the answer path settles */
		rtw_sa_query_settled(&q);
		CHECK(q.sent == 0, "try %u: a request is on record with no timer behind it", t);
		CHECK(rtw_sa_query_begin(&q, 1), "try %u: the next cause starts no procedure", t);
		CHECK(rtw_sa_query_expired(&q, 1) == RTW_SA_QUERY_IDLE, "try %u: a timer that survived acts", t);
	}
}

/*
 * rtw_sa_query_on_unprot_leave(): an unprotected deauthentication or
 * disassociation of a protecting peer starts the SA Query procedure only on
 * a station with a link, from the AP of that link, with a reason that says
 * the sender holds no association (6, 7). Any other vif (an AP, a group
 * owner, an IBSS member), a station without a link and any other sender
 * start none: the frame is refused and nothing is sent.
 */
static void test_sa_query_on_unprot_leave(void)
{
	int sta, linked, from_ap;
	unsigned int reason;

	/* the station's question to its AP: as before */
	CHECK(rtw_sa_query_on_unprot_leave(1, 1, 1, 6), "a linked station, from its AP, reason 6");
	CHECK(rtw_sa_query_on_unprot_leave(1, 1, 1, 7), "a linked station, from its AP, reason 7");
	/* an AP questioned a protected station on a frame anyone could have sent, and removed it unanswered */
	CHECK(!rtw_sa_query_on_unprot_leave(0, 1, 0, 6), "an AP, reason 6");
	CHECK(!rtw_sa_query_on_unprot_leave(0, 1, 0, 7), "an AP, reason 7");
	CHECK(!rtw_sa_query_on_unprot_leave(0, 1, 1, 7), "a vif that is not a station, from the address of a link");
	CHECK(!rtw_sa_query_on_unprot_leave(0, 0, 0, 6), "a vif that is not a station and has no link");
	/* a station without a link: there is no link for a query to ask about */
	CHECK(!rtw_sa_query_on_unprot_leave(1, 0, 1, 6), "a station without a link, reason 6");
	CHECK(!rtw_sa_query_on_unprot_leave(1, 0, 1, 7), "a station without a link, reason 7");
	/* a station, another sender: the timeout would end the link with the AP, not with that sender */
	CHECK(!rtw_sa_query_on_unprot_leave(1, 1, 0, 6), "a linked station, another sender, reason 6");
	CHECK(!rtw_sa_query_on_unprot_leave(1, 1, 0, 7), "a linked station, another sender, reason 7");
	/* the callers hand over truth values of flag tests */
	CHECK(rtw_sa_query_on_unprot_leave(0x8, 0x1, 1, 7), "flags given as bits");

	for (sta = 0; sta <= 1; sta++) {
		for (linked = 0; linked <= 1; linked++) {
			for (from_ap = 0; from_ap <= 1; from_ap++) {
				int ok = 1;

				for (reason = 0; reason <= 0xffff && ok; reason++) {
					int want = sta && linked && from_ap && (reason == 6 || reason == 7);

					ok = !!rtw_sa_query_on_unprot_leave(sta, linked, from_ap, (u16)reason) == want;
				}
				/* reason is one past the first one that failed */
				CHECK(ok, "sta %d linked %d from_ap %d reason %u: %s", sta, linked, from_ap,
				      reason - 1, sta && linked && from_ap ? "no query" : "a query");
			}
		}
	}
}

/*
 * rtw_pmf_rx_stranger_refused(): on a station whose link protects its
 * management frames, an unprotected robust unicast action frame from a
 * transmitter that is neither the AP of the link nor a TDLS peer is refused,
 * whatever that transmitter's own entry says. The AP's own frames are left
 * to the rules behind (which refuse them by the AP's entry), and so are
 * protected and group-addressed frames, frames of the categories anyone may
 * send unprotected, a link without protection, and every vif that is no
 * station.
 */
static void test_rx_stranger_refused(void)
{
	int sta, uc, unprot, robust, from_ap, tdls, link;

	/* an entry with no protection of its own, or none, on a protected link: refused */
	CHECK(rtw_pmf_rx_stranger_refused(1, 1, 1, 1, 0, 0, 1), "a robust frame of another transmitter");
	/* the AP of the link: the rules behind judge it by its entry, as before */
	CHECK(!rtw_pmf_rx_stranger_refused(1, 1, 1, 1, 1, 0, 1), "the AP's own frame");
	/* a link without protection: every frame as before */
	CHECK(!rtw_pmf_rx_stranger_refused(1, 1, 1, 1, 0, 0, 0), "a link without protection");
	/* public, HT, VHT, Wi-Fi Direct: anyone may send them unprotected */
	CHECK(!rtw_pmf_rx_stranger_refused(1, 1, 1, 0, 0, 0, 1), "a frame of a category that is not robust");
	/* protected, or group-addressed: not this rule's */
	CHECK(!rtw_pmf_rx_stranger_refused(1, 1, 0, 1, 0, 0, 1), "a protected frame");
	CHECK(!rtw_pmf_rx_stranger_refused(1, 0, 1, 1, 0, 0, 1), "a group-addressed frame");
	/* an AP, an ad hoc member, a P2P group owner: not a station */
	CHECK(!rtw_pmf_rx_stranger_refused(0, 1, 1, 1, 0, 0, 1), "a vif that is not a station");
	/* a TDLS peer: its direct link protects no management frame */
	CHECK(!rtw_pmf_rx_stranger_refused(1, 1, 1, 1, 0, 1, 1), "a TDLS peer");
	/* the callers hand over truth values of flag tests */
	CHECK(rtw_pmf_rx_stranger_refused(0x8, 1, 1, 1, 0, 0, 1), "flags given as bits");

	for (sta = 0; sta <= 1; sta++)
		for (uc = 0; uc <= 1; uc++)
			for (unprot = 0; unprot <= 1; unprot++)
				for (robust = 0; robust <= 1; robust++)
					for (from_ap = 0; from_ap <= 1; from_ap++)
						for (tdls = 0; tdls <= 1; tdls++)
							for (link = 0; link <= 1; link++) {
								int want = sta && uc && unprot && robust && !from_ap && !tdls && link;

								CHECK(!!rtw_pmf_rx_stranger_refused(sta, uc, unprot, robust, from_ap,
												    tdls, link) == want,
								      "sta %d unicast %d unprotected %d robust %d from_ap %d tdls %d link %d: %s",
								      sta, uc, unprot, robust, from_ap, tdls, link,
								      want ? "taken" : "refused");
							}
}

/*
 * rtw_ft_mfp_rsp(): the reassociation response settles a fast transition's
 * management frame protection, and fails closed. Every input, against a
 * table written out by hand: a station that does not take part is never
 * protected; one that does is protected unless the response's RSN element
 * parsed and says the AP does not take part, and then a station that
 * requires protection refuses the link.
 */
static void test_ft_mfp(void)
{
	static const struct {
		int sta, req, parsed, ap;
		enum rtw_ft_mfp_verdict want;
	} rows[] = {
		/* this station takes part */
		{ 1, 0, 0, 0, RTW_FT_MFP_ON },		/* no element: closed */
		{ 1, 0, 0, 1, RTW_FT_MFP_ON },
		{ 1, 0, 1, 0, RTW_FT_MFP_OFF },		/* the AP does not: optional stays off */
		{ 1, 0, 1, 1, RTW_FT_MFP_ON },
		{ 1, 1, 0, 0, RTW_FT_MFP_ON },		/* no element: closed, not refused */
		{ 1, 1, 0, 1, RTW_FT_MFP_ON },
		{ 1, 1, 1, 0, RTW_FT_MFP_REFUSE },	/* required, the AP does not: no link */
		{ 1, 1, 1, 1, RTW_FT_MFP_ON },
	};
	unsigned int i;
	int req, parsed, ap;

	for (i = 0; i < sizeof(rows) / sizeof(rows[0]); i++)
		CHECK(rtw_ft_mfp_rsp(rows[i].sta, rows[i].req, rows[i].parsed, rows[i].ap) == rows[i].want,
		      "station %d, required %d, element parsed %d, AP %d: verdict %d, want %d",
		      rows[i].sta, rows[i].req, rows[i].parsed, rows[i].ap,
		      rtw_ft_mfp_rsp(rows[i].sta, rows[i].req, rows[i].parsed, rows[i].ap), rows[i].want);
	/* this station does not take part: off, whatever the AP says */
	for (req = 0; req < 2; req++)
		for (parsed = 0; parsed < 2; parsed++)
			for (ap = 0; ap < 2; ap++)
				CHECK(rtw_ft_mfp_rsp(0, req, parsed, ap) == RTW_FT_MFP_OFF,
				      "station out, required %d, element parsed %d, AP %d: verdict %d",
				      req, parsed, ap, rtw_ft_mfp_rsp(0, req, parsed, ap));
	/* the forged beacon of the review: the real AP's response says it takes part */
	CHECK(rtw_ft_mfp_rsp(1, 1, 1, 1) == RTW_FT_MFP_ON, "a transition to a protecting AP leaves the link unprotected");
}

/*
 * rtw_ft_rsp_check(): a response is taken only when every rule holds; a
 * refusal names a rule that fails, and every rule before it holds.
 */
static void test_ft_rsp_check(void)
{
	static const unsigned int rooms[] = { 0, 1, 256 };
	int req, ap, mfp, prot, tgt;
	unsigned int r, d, len, room;
	enum rtw_ft_rsp v;

	for (r = 0; r < sizeof(rooms) / sizeof(rooms[0]); r++)
	for (d = 0; d < 5; d++)
	for (req = 0; req < 2; req++)
	for (ap = 0; ap < 2; ap++)
	for (mfp = 0; mfp < 2; mfp++)
	for (prot = 0; prot < 2; prot++)
	for (tgt = 0; tgt < 2; tgt++) {
		int asked_ok, ap_ok, prot_ok, tgt_ok, len_ok;

		room = rooms[r];
		len = d == 0 ? 0 : d == 1 ? (room ? room - 1 : 0) : d == 2 ? room : d == 3 ? room + 1 : 0xffffffffu;
		v = rtw_ft_rsp_check(req, ap, mfp, prot, tgt, len, room);
		asked_ok = req;
		ap_ok = ap;
		prot_ok = !mfp || prot;
		tgt_ok = tgt;
		len_ok = len <= room;
		CHECK((v == RTW_FT_RSP_TAKE) == (asked_ok && ap_ok && prot_ok && tgt_ok && len_ok),
		      "req %d ap %d mfp %d prot %d tgt %d len %u room %u: verdict %d", req, ap, mfp, prot, tgt, len,
		      room, v);
		switch (v) {
		case RTW_FT_RSP_TAKE:
			break;
		case RTW_FT_RSP_NOT_ASKED:
			CHECK(!asked_ok, "refused as not asked for while a request is out");
			break;
		case RTW_FT_RSP_NOT_AP:
			CHECK(asked_ok && !ap_ok, "req %d ap %d: refused as not the AP's", req, ap);
			break;
		case RTW_FT_RSP_CLEAR:
			CHECK(asked_ok && ap_ok && !prot_ok, "req %d ap %d mfp %d prot %d: refused as unprotected", req,
			      ap, mfp, prot);
			break;
		case RTW_FT_RSP_OTHER_TARGET:
			CHECK(asked_ok && ap_ok && prot_ok && !tgt_ok, "refused for its target with an earlier rule failing, or the target asked");
			break;
		case RTW_FT_RSP_TOO_LONG:
			CHECK(asked_ok && ap_ok && prot_ok && tgt_ok && !len_ok, "refused for its length with an earlier rule failing, or a length that fits");
			break;
		default:
			CHECK(0, "verdict %d is none of enum rtw_ft_rsp", v);
		}
	}

	/* the frames of the review: a forged response, the station asked nothing / it is not from the AP */
	CHECK(rtw_ft_rsp_check(0, 0, 1, 0, 0, 40, 256) == RTW_FT_RSP_NOT_ASKED, "a response nobody asked for is acted on");
	CHECK(rtw_ft_rsp_check(1, 0, 0, 0, 1, 40, 256) == RTW_FT_RSP_NOT_AP, "a response from a stranger is acted on");
	CHECK(rtw_ft_rsp_check(1, 1, 1, 0, 1, 40, 256) == RTW_FT_RSP_CLEAR, "an unprotected response on a protected link is acted on");
	CHECK(rtw_ft_rsp_check(1, 1, 0, 0, 1, 40, 256) == RTW_FT_RSP_TAKE, "an unprotected response on a link without protection is refused");
	CHECK(rtw_ft_rsp_check(1, 1, 1, 1, 0, 40, 256) == RTW_FT_RSP_OTHER_TARGET, "a response for another target is acted on");
	CHECK(rtw_ft_rsp_check(1, 1, 1, 1, 1, 257, 256) == RTW_FT_RSP_TOO_LONG, "a response longer than its copy is cut");
	CHECK(rtw_ft_rsp_check(1, 1, 1, 1, 1, 256, 256) == RTW_FT_RSP_TAKE, "a response that fits its copy is refused");
}

/*
 * An AP's request to a dozing station (rtw_sa_query_park()): on record as
 * one that went out, and owed until the station polls, triggers or wakes
 * (rtw_sa_query_take()), which hands over the identifier of the newest
 * request; every end of the procedure clears the mark.
 */
static void test_sa_query_owed(void)
{
	struct rtw_sa_query q;
	u16 tid;

	/* nothing asked: nothing owed */
	memset(&q, 0, sizeof(q));
	tid = 0xaaaa;
	CHECK(!rtw_sa_query_take(&q, 1, &tid) && tid == 0xaaaa, "a request owed with no procedure");

	/* one parked request: on record, owed once, its identifier handed over */
	rtw_sa_query_park(&q, 1, 0x900);
	CHECK(q.sent == 1 && q.owed, "a parked request is not on record and owed");
	CHECK(rtw_sa_query_take(&q, 1, &tid) && tid == 0x900, "the parked request is not handed over");
	CHECK(!q.owed && q.sent == 1, "the request handed over is still owed, or taken off the record");
	CHECK(!rtw_sa_query_take(&q, 1, &tid), "a request handed over twice");
	CHECK(rtw_sa_query_answer(&q, 1, 0x900), "the answer to a released request");

	/* parked at every try: the newest identifier goes out, and any of them answers */
	memset(&q, 0, sizeof(q));
	rtw_sa_query_park(&q, 1, 0x910);
	rtw_sa_query_park(&q, 1, 0x911);
	rtw_sa_query_park(&q, 1, 0x912);
	CHECK(q.sent == 3, "three parked requests are %u", q.sent);
	CHECK(rtw_sa_query_take(&q, 1, &tid) && tid == 0x912, "the newest identifier not handed over (%04x)", tid);
	CHECK(rtw_sa_query_answer(&q, 1, 0x910), "an older parked request is no answer");

	/* a request sent at once to an awake station is not owed */
	memset(&q, 0, sizeof(q));
	rtw_sa_query_sent(&q, 1, 0x920);
	CHECK(!q.owed && !rtw_sa_query_take(&q, 1, &tid), "a request sent at once is owed");

	/* the request taken could not be sent: owed again while the procedure runs, not after it */
	memset(&q, 0, sizeof(q));
	rtw_sa_query_park(&q, 1, 0x930);
	rtw_sa_query_take(&q, 1, &tid);
	rtw_sa_query_owe_again(&q);
	CHECK(q.owed && rtw_sa_query_take(&q, 1, &tid) && tid == 0x930, "a request that could not be sent is not owed again");
	rtw_sa_query_settled(&q);
	rtw_sa_query_owe_again(&q);
	CHECK(!q.owed, "a request owed again after its procedure ended");

	/* every end clears the mark: the answer, the timeout, the settling, a new association */
	memset(&q, 0, sizeof(q));
	rtw_sa_query_park(&q, 1, 0x940);
	CHECK(rtw_sa_query_answer(&q, 1, 0x940) && !q.owed, "an answered procedure still owes its request");
	memset(&q, 0, sizeof(q));
	rtw_sa_query_park(&q, 1, 0x941);
	rtw_sa_query_settled(&q);
	CHECK(!q.owed && !rtw_sa_query_take(&q, 1, &tid), "a settled procedure still owes its request");
	memset(&q, 0, sizeof(q));
	rtw_sa_query_park(&q, 1, 0x942);
	while (q.sent < RTW_SA_QUERY_TRIES)
		rtw_sa_query_park(&q, 1, (u16)(0x943 + q.sent));
	CHECK(rtw_sa_query_expired(&q, 1) == RTW_SA_QUERY_TIMEOUT && !q.owed, "a timed-out procedure still owes its request");
	memset(&q, 0, sizeof(q));
	rtw_sa_query_park(&q, 1, 0x950);
	tid = 0xaaaa;
	CHECK(!rtw_sa_query_take(&q, 0, &tid) && tid == 0xaaaa && q.sent == 0 && !q.owed,
	      "a request owed to an earlier association goes to the present one");
	memset(&q, 0, sizeof(q));
	rtw_sa_query_park(&q, 1, 0x951);
	CHECK(rtw_sa_query_begin(&q, 0) && q.sent == 0 && !q.owed, "a new association's procedure inherits an earlier one's mark");
	memset(&q, 0, sizeof(q));
	rtw_sa_query_park(&q, 1, 0x952);
	CHECK(rtw_sa_query_expired(&q, 0) == RTW_SA_QUERY_IDLE && !q.owed, "the timer of an earlier association leaves its mark");
}

/*
 * The look the sleep-queue code takes before it clears a station's TIM bit
 * (rtw_sa_query_owes()): 1 while a request is owed to the station, and it
 * changes nothing, unlike rtw_sa_query_take().
 */
static void test_sa_query_is_owed(void)
{
	struct rtw_sa_query q;
	u16 tid;

	memset(&q, 0, sizeof(q));
	CHECK(!rtw_sa_query_is_owed(&q, 1), "owed with no procedure");

	rtw_sa_query_park(&q, 1, 0x960);
	CHECK(rtw_sa_query_is_owed(&q, 1), "a parked request is not owed");
	CHECK(rtw_sa_query_is_owed(&q, 1) && q.owed && q.sent == 1, "the look takes the request or its record");
	CHECK(!rtw_sa_query_is_owed(&q, 0) && q.owed && q.sent == 1,
	      "a request of an earlier association is owed, or the look ends the procedure");

	rtw_sa_query_take(&q, 1, &tid);
	CHECK(!rtw_sa_query_is_owed(&q, 1), "a request handed over is still owed");
	rtw_sa_query_owe_again(&q);
	CHECK(rtw_sa_query_is_owed(&q, 1), "a request that could not be sent is not owed again");

	rtw_sa_query_settled(&q);
	CHECK(!rtw_sa_query_is_owed(&q, 1), "a settled procedure still owes its request");

	memset(&q, 0, sizeof(q));
	rtw_sa_query_sent(&q, 1, 0x961);
	CHECK(!rtw_sa_query_is_owed(&q, 1), "a request sent at once is owed");

	memset(&q, 0, sizeof(q));
	q.owed = 1;
	CHECK(!rtw_sa_query_is_owed(&q, 1), "a mark with nothing on record is owed");
}

/* what the clock gives, the long way (the test runs on a 64-bit host; the module must not) */
static u32 wait_ref(int owed, u32 li, u32 bi)
{
	unsigned long long tu, ms;

	if (!owed)
		return RTW_SA_QUERY_RETRY_MS;
	tu = (unsigned long long)(li ? li : 1) * (bi ? bi : 1);
	if (tu > 2000)
		tu = 2000;
	ms = (tu * 1024 + 4999) / 5000;
	return ms > RTW_SA_QUERY_RETRY_MS ? (u32)ms : RTW_SA_QUERY_RETRY_MS;
}

/*
 * rtw_sa_query_wait(): the retry interval, and for a request owed to a
 * dozing station a fifth of its listen interval in beacon intervals, rounded
 * up, at least the retry interval and at most a fifth of 2000 TU.
 */
static void test_sa_query_wait(void)
{
	static const u16 bis[] = { 0, 1, 2, 50, 100, 102, 1000, 2000, 2001, 65535 };
	unsigned int li, i;
	u32 w, prev;

	/* an awake station's request: the retry interval, whatever the station's intervals */
	CHECK(rtw_sa_query_wait(0, 0, 0) == RTW_SA_QUERY_RETRY_MS, "an awake station's wait");
	CHECK(rtw_sa_query_wait(0, 20, 100) == RTW_SA_QUERY_RETRY_MS, "an awake station waits on its listen interval");
	CHECK(rtw_sa_query_wait(0, 65535, 65535) == RTW_SA_QUERY_RETRY_MS, "an awake station waits on its listen interval");

	/* the common intervals: 10 and 20 beacons of 100 TU */
	CHECK(rtw_sa_query_wait(1, 10, 100) == 205, "listen interval 10 at 100 TU: %u", rtw_sa_query_wait(1, 10, 100));
	CHECK(rtw_sa_query_wait(1, 20, 100) == 410, "listen interval 20 at 100 TU: %u", rtw_sa_query_wait(1, 20, 100));
	CHECK(rtw_sa_query_wait(1, 1, 100) == RTW_SA_QUERY_RETRY_MS, "a short doze waits less than the retry interval");

	/* the low end: an interval of 0 is read as 1 */
	CHECK(rtw_sa_query_wait(1, 0, 1000) == 205, "a listen interval of 0 read as 0: %u", rtw_sa_query_wait(1, 0, 1000));
	CHECK(rtw_sa_query_wait(1, 1000, 0) == 205, "a beacon interval of 0 read as 0: %u", rtw_sa_query_wait(1, 1000, 0));
	CHECK(rtw_sa_query_wait(1, 0, 0) == RTW_SA_QUERY_RETRY_MS, "both intervals 0");

	/* the high end: a fifth of 2000 TU, however long the station says it dozes */
	CHECK(rtw_sa_query_wait(1, 65535, 65535) == 410, "the longest intervals: %u", rtw_sa_query_wait(1, 65535, 65535));
	CHECK(rtw_sa_query_wait(1, 20, 1000) == 410, "20 beacons of 1000 TU: %u", rtw_sa_query_wait(1, 20, 1000));
	CHECK(rtw_sa_query_wait(1, 2000, 1) == 410 && rtw_sa_query_wait(1, 2001, 1) == 410, "2000 TU is the cap");

	/* rounded up: 981 TU is a fifth just under 201 ms, 982 TU just over */
	CHECK(rtw_sa_query_wait(1, 981, 1) == RTW_SA_QUERY_RETRY_MS, "981 TU: %u", rtw_sa_query_wait(1, 981, 1));
	CHECK(rtw_sa_query_wait(1, 982, 1) == 202, "982 TU rounded down: %u", rtw_sa_query_wait(1, 982, 1));

	/* every interval: as the long way, between the retry interval and the cap, never shorter for a longer doze */
	for (i = 0; i < sizeof(bis) / sizeof(bis[0]); i++) {
		prev = 0;
		for (li = 0; li <= 2100; li++) {
			w = rtw_sa_query_wait(1, (u16)li, bis[i]);
			CHECK(w == wait_ref(1, li, bis[i]), "listen interval %u at %u TU: %u, not %u", li, bis[i], w, wait_ref(1, li, bis[i]));
			CHECK(w >= RTW_SA_QUERY_RETRY_MS && w <= 410 && w >= prev, "listen interval %u at %u TU: %u", li, bis[i], w);
			prev = w;
		}
	}
	/*
	 * the deadline: four tries of the longest wait, each released at its
	 * end and given the retry interval after it, end before it, so only the
	 * fifth try is ever cut short; five of them would not (3055 ms); five
	 * tries of a station that never dozes end well before it
	 */
	CHECK((RTW_SA_QUERY_TRIES - 1) * (rtw_sa_query_wait(1, 65535, 65535) + RTW_SA_QUERY_RETRY_MS) < RTW_SA_QUERY_DEADLINE_MS,
	      "a try before the fifth can be cut short by the deadline");
	CHECK(RTW_SA_QUERY_TRIES * (rtw_sa_query_wait(1, 65535, 65535) + RTW_SA_QUERY_RETRY_MS) > RTW_SA_QUERY_DEADLINE_MS,
	      "the deadline never cuts a try");
	CHECK(RTW_SA_QUERY_TRIES * rtw_sa_query_wait(0, 65535, 65535) == 1005 && 1005 < RTW_SA_QUERY_DEADLINE_MS,
	      "a station that never dozes is cut short");
	CHECK(RTW_SA_QUERY_TRIES * rtw_sa_query_wait(1, 65535, 65535) <= 2100, "five of the longest waits are more than about two seconds");
}

/* the time left of min(ms, deadline - elapsed), the long way; an elapsed time that could not be read cuts nothing */
static u32 cap_ref(u32 ms, long elapsed)
{
	long left = RTW_SA_QUERY_DEADLINE_MS - elapsed;

	if (elapsed < 0)
		return ms;
	if (left <= 0)
		return 0;
	return (long)ms < left ? ms : (u32)left;
}

/*
 * The deadline of one procedure (rtw_sa_query_elapsed(), rtw_sa_query_cap()):
 * counted from the later of its first request and the radio's last return
 * to the operating channel, and an arm of the retry timer cut to it.
 */
static void test_sa_query_deadline(void)
{
	static const u32 mss[] = { 0, 1, 59, 60, 61, 201, 410, 2499, 2500, 2501, 5000, 0xffffffff };
	unsigned int i;
	long e;

	CHECK(RTW_SA_QUERY_DEADLINE_MS == 2500, "the deadline: %u ms", RTW_SA_QUERY_DEADLINE_MS);
	CHECK(RTW_SA_QUERY_DEADLINE_MS + 500 <= 3000, "the deadline leaves less than 500 ms of the comeback");

	/* the later start counts: the shorter time since it; a time that could not be read is not taken */
	CHECK(rtw_sa_query_elapsed(100, 50) == 50, "a return after the first request: %d", rtw_sa_query_elapsed(100, 50));
	CHECK(rtw_sa_query_elapsed(100, 200) == 100, "a return before the first request: %d", rtw_sa_query_elapsed(100, 200));
	CHECK(rtw_sa_query_elapsed(100, 100) == 100, "a return with the first request: %d", rtw_sa_query_elapsed(100, 100));
	CHECK(rtw_sa_query_elapsed(100, -1) == 100, "no return read: %d", rtw_sa_query_elapsed(100, -1));
	CHECK(rtw_sa_query_elapsed(-1, 50) == 50, "no first request read: %d", rtw_sa_query_elapsed(-1, 50));
	CHECK(rtw_sa_query_elapsed(-1, -5) < 0, "neither read: %d", rtw_sa_query_elapsed(-1, -5));
	CHECK(rtw_sa_query_elapsed(0, 2000) == 0 && rtw_sa_query_elapsed(2000, 0) == 0, "a start this very moment");

	/* the fifth try of the longest procedure: parked at 2440 ms, released at 2499 */
	CHECK(rtw_sa_query_cap(410, 2440) == 60, "the fifth try's wait: %u", rtw_sa_query_cap(410, 2440));
	CHECK(rtw_sa_query_cap(201, 2499) == 1, "the fifth try's retry interval: %u", rtw_sa_query_cap(201, 2499));
	CHECK(rtw_sa_query_cap(201, 2500) == 0 && rtw_sa_query_cap(201, 3000) == 0, "an arm at or past the deadline");
	CHECK(rtw_sa_query_cap(201, 0x7fffffff) == 0, "an arm long past the deadline: %u", rtw_sa_query_cap(201, 0x7fffffff));
	CHECK(rtw_sa_query_cap(410, 0) == 410 && rtw_sa_query_cap(201, 804) == 201, "an arm well within the deadline cut");
	CHECK(rtw_sa_query_cap(201, -1) == 201 && rtw_sa_query_cap(410, -2147483647 - 1) == 410, "an elapsed time not read cuts");
	CHECK(rtw_sa_query_cap(0xffffffff, 0) == 2500, "the longest arm: %u", rtw_sa_query_cap(0xffffffff, 0));

	/* every elapsed time up to past the deadline, as the long way: never past the deadline, never longer than asked */
	for (i = 0; i < sizeof(mss) / sizeof(mss[0]); i++)
		for (e = -3; e <= 3000; e++) {
			u32 got = rtw_sa_query_cap(mss[i], (s32)e);

			CHECK(got == cap_ref(mss[i], e), "%u ms at %ld: %u, not %u", mss[i], e, got, cap_ref(mss[i], e));
			CHECK(got <= mss[i] && (e < 0 || (long)got + e <= RTW_SA_QUERY_DEADLINE_MS || got == 0),
			      "%u ms at %ld: %u past the deadline", mss[i], e, got);
		}
}

int main(void)
{
	test_rx_checked();
	test_tx_group();
	test_sta_mark();
	test_sta_links();
	test_sa_query_answer();
	test_sa_query_retry();
	test_sa_query_answer_meets_retry();
	test_sa_query_on_unprot_leave();
	test_sa_query_owed();
	test_sa_query_is_owed();
	test_sa_query_wait();
	test_sa_query_deadline();
	test_rx_stranger_refused();
	test_ft_mfp();
	test_ft_rsp_check();

	printf("pmf-test: %lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}

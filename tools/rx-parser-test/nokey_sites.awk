# SPDX-License-Identifier: GPL-2.0
#
# Software decryption of a unicast frame, the pairwise key it reads: the one
# RX took over, rx_key.sw_key (core/rtw_security.c), and the joins that zero
# that key (core/rtw_mlme.c).
# No host test compiles them. Run over both files by "make wiring".
#
# rtw_tkip_decrypt() and rtw_aes_decrypt(): the unicast branch takes the key
# of the transmitter's entry only behind rtw_rx_pairwise_key_ready(), which
# leaves the function failed while no key is in place; after decryption the
# frame fails when rtw_rx_pairwise_key_kept() says the key went while it was
# read. rtw_rx_pairwise_key_ready() reads installed, then smp_rmb();
# rtw_rx_pairwise_key_kept() runs smp_rmb(), then reads installed.
#
# rtw_joinbss_update_stainfo() and rtw_ft_update_stainfo(): installed is
# stored 0, then smp_wmb(), then rx_key is zeroed, and the key with it. One
# memset of rx_key does not order the two.
# rtw_joinbss_update_stainfo() shuts the 802.1X port of the new association
# before update_sta_info() marks the entry as linked, the mark a frame's
# binding asks for first: an entry that was just allocated has its port open.
#
# rtw_rx_key_install_sta() (core/rtw_recv.c): the cipher it read in the
# entry counts for none when the caller brings no key, before the replay
# state, and installed with it, is set from it.

function bad(msg)
{
	printf "FAIL nokey-sites: %s:%d: %s\n", FILENAME, FNR, msg > "/dev/stderr"
	failed = 1
}

function trim(s)
{
	sub(/^[ \t]+/, "", s)
	sub(/[ \t]+$/, "", s)
	return s
}

BEGIN {
	want["ready"] = "{|if (!READ_ONCE(sta->rx_key.installed))|return 0;|smp_rmb();|return 1;|}"
	want["kept"] = "{|smp_rmb();|return READ_ONCE(sta->rx_key.installed);|}"
}

FNR == 1 {
	fn = ""
}

/^static int rtw_rx_pairwise_key_ready\(struct sta_info \*sta\)$/ {
	fn = "ready"; body = ""; next
}
/^static int rtw_rx_pairwise_key_kept\(struct sta_info \*sta\)$/ {
	fn = "kept"; body = ""; next
}
/^u32[ \t]+rtw_(tkip|aes)_decrypt\(/ {
	fn = "dec"; r = 0; taken = 0; dec = 0; k = 0; next
}
/^bool rtw_rx_key_install_sta\(_adapter \*adapter, struct sta_info \*sta, u32 session, bool keyed, u64 rsc\)$/ {
	fn = "inst"; c = 0; next
}
/^static struct sta_info \*rtw_joinbss_update_stainfo\(/ || /^void rtw_ft_update_stainfo\(/ {
	fn = "join"; z = 0; w = 0; zeroed = 0; lk = 0; pk = 0; shut = 0; prev = ""; next
}

fn == "ready" || fn == "kept" {
	body = body (body == "" ? "" : "|") trim($0)
	if ($0 == "}") {
		if (body != want[fn])
			bad("rtw_rx_pairwise_key_" fn "() is not: " want[fn])
		else
			helpers[fn] = 1
		fn = ""
	}
	next
}

fn == "dec" {
	t = trim($0)
	if (t == "if (!rtw_rx_pairwise_key_ready(stainfo)) {")
		r = 1
	else if (r == 1 && t == "res = _FAIL;")
		r = 2
	else if (r == 2 && t == "goto exit;")
		r = 3
	else if (r == 3 && t == "}")
		r = 4
	else if (r == 4 && t == "/* the pairwise key as RX took it over (rtw_rx_key_install()) */")
		;
	else if (t == "prwskey = &stainfo->rx_key.sw_key[0];") {
		if (r != 4)
			bad("the pairwise key taken without rtw_rx_pairwise_key_ready() leaving first")
		taken = 1
		r = 0
	} else if (index(t, "arcfour_encrypt(&mycontext, payload, payload, length);") || index(t, "res = aes_decipher(prwskey,")) {
		if (taken)
			dec = 1
	} else if (t == "if (!IS_MCAST(prxattrib->ra) && !rtw_rx_pairwise_key_kept(stainfo))") {
		if (!dec)
			bad("rtw_rx_pairwise_key_kept() asked before the frame is decrypted")
		k = 1
	} else if (k == 1) {
		if (t == "res = _FAIL;")
			k = 2
		else
			bad("rtw_rx_pairwise_key_kept() asked and not heeded")
	} else if (r)
		r = 0
	if ($0 == "}") {
		if (!taken || k != 2)
			bad("a software decryption that does not take the pairwise key between rtw_rx_pairwise_key_ready() and rtw_rx_pairwise_key_kept()")
		else
			decs++
		fn = ""
	}
	next
}

fn == "inst" {
	t = trim($0)
	if (t ~ /(^|[^A-Za-z0-9_])keyed[ \t]*=[^=]/)
		bad("rtw_rx_key_install_sta() decides by itself whether the call brings a key")
	if (t == "cipher = sta->dot118021XPrivacy;")
		c = 1
	else if (c == 1 && t == "if (!keyed)")
		c = 2
	else if (c == 2 && t == "cipher = _NO_PRIVACY_;")
		c = 3
	else if (index(t, "rtw_rx_key_set(key, cipher == _AES_ || cipher == _TKIP_,")) {
		if (c != 3)
			bad("rtw_rx_key_install_sta() sets the replay state from the entry's cipher for a call that brings no key")
		else
			insts++
	} else if (c)
		c = 0
	if ($0 == "}")
		fn = ""
	next
}

fn == "join" {
	t = trim($0)
	if (t == "WRITE_ONCE(psta->rx_key.installed, 0);")
		z = FNR
	else if (t == "smp_wmb();")
		w = FNR
	else if (t == "_rtw_memset(&psta->rx_key, 0, sizeof(psta->rx_key));") {
		if (z != FNR - 2 || w != FNR - 1)
			bad("a join zeroes rx_key, and the pairwise key in it, without storing installed = 0, then smp_wmb(), first")
		else
			zeroed = 1
	}
	# the port of the new association is shut before the entry is marked as linked
	if (t == "psta->ieee8021x_blocked = _TRUE;") {
		if (prev != "if (padapter->securitypriv.wps_ie_len != 0) {")
			shut = 1
	} else if (t == "update_sta_info(padapter, psta);") {
		if (!shut)
			bad("a join marks the entry as linked before the port of a new 802.1X association is shut")
		else
			ordered++
	}
	prev = t
	if ($0 == "}") {
		if (zeroed)
			joins++
		fn = ""
	}
	next
}

END {
	if (ordered != 1) {
		printf "FAIL nokey-sites: %d of 1 join shuts the port of the new association before the entry is marked as linked\n", \
			ordered > "/dev/stderr"
		failed = 1
	}
	if (!helpers["ready"] || !helpers["kept"] || decs != 2 || joins != 2 || insts != 1) {
		printf "FAIL nokey-sites: %d of 2 helpers, %d of 2 software decryptions of a unicast frame, %d of 2 joins that zero the key, %d of 1 install that takes a station's session found as they should be\n", \
			helpers["ready"] + helpers["kept"], decs, joins, insts > "/dev/stderr"
		failed = 1
	}
	exit failed
}

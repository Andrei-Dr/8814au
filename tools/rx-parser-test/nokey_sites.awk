# SPDX-License-Identifier: GPL-2.0
#
# The joins of a station (core/rtw_mlme.c), the helper through which they
# forget the pairwise key (core/rtw_sta_mgt.c), and the install of a
# station's pairwise key for a call that brings none (core/rtw_recv.c).
# No host test compiles them. Run over the three files by "make wiring".
#
# rtw_sta_pairwise_key_forget(), through which rtw_joinbss_update_stainfo()
# and rtw_ft_update_stainfo() forget the pairwise key:
# it shuts the 802.1X port of the new association and zeroes
# the key TX reads (the entry's own bytes and the TKIP TX MIC key) in one
# hold of tx_key_lock, the lock a frame's port and key are read under
# (update_attrib_sec_info()): no frame is bound to the open port with the
# zeroes. The two joins store the BSS's cipher under that lock, and zero or
# shut nothing themselves. And rtw_joinbss_update_stainfo() calls the helper
# before update_sta_info() marks the entry as linked, the mark a frame's
# binding asks for first: an entry that was just allocated has its port open.
# The port of a WPS association, which carries no data, is shut ahead of
# that mark as well (one store). A join that is neither WPS nor 802.1X has
# no handshake to open the port: rtw_joinbss_update_stainfo() opens it under
# tx_key_lock, ahead of the mark, in the branch right behind the WPS shut.
# The entry can be one an 802.1X association shut (a reassociation to the
# same BSSID keeps it), and a port left shut refuses every frame of the open
# association but EAPOL. No other store to the port is made in a join.
#
# rtw_rx_key_install_sta() (core/rtw_recv.c): the cipher it read in the
# entry counts for none when the caller brings no key, before the replay
# state, and installed with it, is set from it. With installed 0 no unicast
# frame of the station is decrypted or taken (decryptor(),
# validate_mgmt_protect(): tools/rx-body-test holds them to that).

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

FNR == 1 {
	fn = ""
}

/^bool rtw_rx_key_install_sta\(_adapter \*adapter, struct sta_info \*sta, u32 session, bool keyed, u64 rsc\)$/ {
	fn = "inst"; c = 0; next
}
/^static struct sta_info \*rtw_joinbss_update_stainfo\(/ || /^bool rtw_ft_update_stainfo\(/ {
	fn = "join"; lk = 0; pk = 0; shut = 0; prev = ""; ob = 0; wpsfn = 0
	jn = $0 ~ /rtw_joinbss_update_stainfo/ ? "joinbss" : "ft"
	next
}
/^void rtw_sta_pairwise_key_forget\(_adapter \*padapter, struct sta_info \*psta\)$/ {
	fn = "forget"; lk = 0; hp = 0; hk = 0; hm = 0; next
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

fn == "forget" {
	t = trim($0)
	# the port and the key TX reads: in one hold of tx_key_lock
	if (t == "spin_lock(&psta->sta_xmitpriv.tx_key_lock);")
		lk = 1
	else if (t == "spin_unlock(&psta->sta_xmitpriv.tx_key_lock);") {
		if (lk && hp && hk && hm)
			hshut = 1
		lk = 0
	} else if (t == "psta->ieee8021x_blocked = _TRUE;") {
		if (lk)
			hp = 1
		else
			bad("a join shuts the port of a new 802.1X association outside tx_key_lock")
	} else if (t == "_rtw_memset(&psta->dot118021x_UncstKey, 0, sizeof(psta->dot118021x_UncstKey));") {
		if (lk && hp)
			hk = 1
		else
			bad("a join gives the entry its cipher or zeroes its key outside tx_key_lock, the lock a frame's port and key are read under")
	} else if (t == "_rtw_memset(&psta->dot11tkiptxmickey, 0, sizeof(psta->dot11tkiptxmickey));") {
		if (lk && hp)
			hm = 1
		else
			bad("a join gives the entry its cipher or zeroes its key outside tx_key_lock, the lock a frame's port and key are read under")
	}
	if ($0 == "}")
		fn = ""
	next
}

fn == "join" {
	t = trim($0)
	# the cipher in a hold of tx_key_lock; the port and the key bytes are the helper's
	if (t == "spin_lock_irqsave(&psta->sta_xmitpriv.tx_key_lock, flags);")
		lk = 1
	else if (t == "spin_unlock_irqrestore(&psta->sta_xmitpriv.tx_key_lock, flags);") {
		if (lk && pk == 1)
			ciphered = 1
		lk = 0
	} else if (t == "psta->ieee8021x_blocked = _TRUE;") {
		if (prev != "if (padapter->securitypriv.wps_ie_len != 0) {")
			bad("a join shuts the port of a new 802.1X association outside tx_key_lock")
		else if (ordered)
			bad("a WPS join marks the entry as linked before its port is shut")
		else {
			wps++
			wpsfn = 1
		}
	} else if (t == "} else if (padapter->securitypriv.dot11AuthAlgrthm != dot11AuthAlgrthm_8021X) {") {
		# the branch of a join that is neither WPS nor 802.1X: right behind the WPS shut
		if (wpsfn && prev == "padapter->securitypriv.wps_ie_len = 0;")
			ob = 1
		else
			bad("the port of a join that is neither WPS nor 802.1X is opened outside the branch behind the WPS shut")
	} else if (t ~ /(^|[^A-Za-z0-9_])psta->ieee8021x_blocked[ \t]*=[^=]/) {
		# the only other store to the port in a join: an open join opens it, as a just allocated entry has it
		if (t != "psta->ieee8021x_blocked = _FALSE;" || !ob || jn != "joinbss")
			bad("a join opens the port of an 802.1X or fast-transition association, or outside the branch of a join that is neither WPS nor 802.1X")
		else if (!lk)
			bad("an open join opens the port outside tx_key_lock, the lock a frame's port is read under")
		else if (ordered)
			bad("an open join marks the entry as linked before its port is opened")
		else
			opens++
	} else if (t == "psta->dot118021XPrivacy = padapter->securitypriv.dot11PrivacyAlgrthm;") {
		if (lk)
			pk++
		else
			bad("a join gives the entry its cipher or zeroes its key outside tx_key_lock, the lock a frame's port and key are read under")
	} else if (t ~ /^_rtw_memset\(.*&psta->(rx_key|dot118021x_UncstKey|dot11tkiprxmickey|dot11tkiptxmickey)/) {
		bad("a join gives the entry its cipher or zeroes its key outside tx_key_lock, the lock a frame's port and key are read under")
	} else if (t == "rtw_sta_pairwise_key_forget(padapter, psta);") {
		shut = 1
	} else if (t == "update_sta_info(padapter, psta);") {
		if (!shut)
			bad("a join marks the entry as linked before the port of a new 802.1X association is shut")
		else
			ordered++
	}
	if (ob && $0 == "\t\t}")
		ob = 0
	prev = t
	if ($0 == "}") {
		if (shut && ciphered)
			locked++
		ciphered = 0
		fn = ""
	}
	next
}

END {
	if (wps != 1) {
		printf "FAIL nokey-sites: %d of 1 WPS shut of the port found ahead of the mark that the entry is linked\n", wps > "/dev/stderr"
		failed = 1
	}
	if (opens != 1) {
		printf "FAIL nokey-sites: %d of 1 open join opens the port under tx_key_lock ahead of the mark that the entry is linked\n", opens > "/dev/stderr"
		failed = 1
	}
	if (locked != 2 || ordered != 1 || !hshut) {
		printf "FAIL nokey-sites: %d of 2 joins shut the port and zero the key TX reads in one hold of tx_key_lock (%d of 1 helper does), %d of 1 does it before the entry is marked as linked\n", \
			locked, hshut, ordered > "/dev/stderr"
		failed = 1
	}
	if (insts != 1) {
		printf "FAIL nokey-sites: %d of 1 install that takes a station's session found as it should be\n", insts > "/dev/stderr"
		failed = 1
	}
	exit failed
}

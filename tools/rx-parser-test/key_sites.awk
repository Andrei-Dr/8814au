# SPDX-License-Identifier: GPL-2.0
#
# The set-key handlers of os_dep/linux, which no host test compiles: what
# each key install does, in which order. Run over ioctl_cfg80211.c and
# ioctl_linux.c by "make key-sites".
#
# A pairwise key (four places: cfg80211 and WEXT, AP and station side):
#   1. the same-key guard, which leaves when the key is the one in place:
#      nothing below runs, no number moves;
#   2. the transmit hand-over begins (frames of the old key leave);
#   3. the transmit number continues: rtw_tx_key_first_pn();
#   4. the receive number starts where the call says;
#   5. the hand-over ends;
#   6. the receive replay state is installed, for the association the
#      station was looked up in and for no other
#      (rtw_rx_key_install_sta() with the lookup's session);
#   7. on the line after it, and only if step 6 found that association:
#      the set-key command, which carries the same session
#      (rtw_setstakey_cmd_session(), rtw_ap_set_pairwise_key_session()); the
#      station's is told, as step 6 is, whether the call brings a key.
# Each step once, in this order, and none of them anywhere else: the guard
# covers both numbers, and the two numbers are written apart.
#
# Steps 2 to 5 are one hold of the lock a session ends under: what is
# stored into the station's pool entry there is stored for the association
# that was looked up. After step 5 the entry may change hands, so nothing
# is stored into it any more: the 802.1X port of the station and the mark
# that it has its pairwise key are set in the same four places, and only
# between steps 2 and 5; and the two steps after it take the session.
# Before step 2 the entry may have changed hands as well, and the port of a
# new association would open ahead of its handshake. (The group station's
# port, pbcmc_sta, is the interface's own.)
#
# The port is written once in a pairwise install, after the key is copied
# in: a frame bound to the open port under tx_key_lock never takes the
# zeroes that stand where no key is in place yet. No other key opens it:
# the station side calls rtw_sta_cipher_set() for a key that is not a
# pairwise key, which stores the cipher and has no way to the port
# (make wiring holds the function to that). A station's store to the port stands under `if (sta_open)`,
# whatever value it writes and however that is spelled; the only store that
# stands alone is the AP side's, which rtw_tx_key_ap_blocked() decides.
#
# The station side stores the BSS's cipher, not the call's: its two
# receive replay states are installed with the answer to whether the call
# brings a key (sta_open: the call does not say "none"), since "none"
# copies no key in, so that software decryption never takes the bytes in
# place for a key (rx_key.installed). The AP side stores the call's cipher
# and says _TRUE.
#
# "none" on the station side takes the key away, and nothing of it stays in
# use: under `if (!sta_open)`, inside the hand-over and behind the store of
# the mark (which it takes back), rtw_pairwise_key_remove() shuts the port,
# clears the mark and zeroes the key in the entry; and the set-key command is
# told that no key came, so that it removes the CAM entry instead of writing
# the entry's key back.
#
# Both sides keep the command's answer (sta_cmd), and a removal (the
# station's "none", !sta_open; the AP side's, !keyed) is answered by
# rtw_sta_key_removed(): done once the command was made or the association
# of the lookup is over (its key went with it); -EAGAIN when the command was
# not made for an association that stands, whose key is still in the CAM.
#
# A management group key (four places): its packet number is written only
# behind its same-key guard. A group key (four places): the guard leaves.
#
# The two TKIP MIC keys (eight places) are bytes 16 to 31 of the key handed
# over. They are read only where the condition right above says the cipher is
# TKIP: the length of a TKIP key is checked to cover them, the length of any
# other key is not.

function bad(msg)
{
	printf "FAIL key-sites: %s:%d: %s\n", FILENAME, FNR, msg > "/dev/stderr"
	failed = 1
}

BEGIN {
	name[0] = "the same-key guard"
	name[1] = "the guard's exit"
	name[2] = "the start of the transmit hand-over"
	name[3] = "the transmit number"
	name[4] = "the receive number"
	name[5] = "the end of the transmit hand-over"
	name[6] = "the receive replay state"
}

FNR == 1 {
	if (st)
		bad("the file before ends inside a pairwise install, before " name[st])
	st = 0
	bip_open = 0
	grp_open = 0
	last_if = ""
}

{
	leaves = ($0 ~ /goto exit;/)

	# pairwise
	tok = -1
	if (index($0, "rtw_pairwise_key_reinstall("))
		tok = 0
	else if (index($0, "rtw_tx_key_handover_begin("))
		tok = 2
	else if ($0 ~ /dot11txpn\.val[ \t]*=[^=]/ && $0 !~ /pbcmc_sta->dot11txpn/)
		tok = 3
	else if ($0 ~ /dot11rxpn\.val[ \t]*=[^=]/)
		tok = 4
	else if (index($0, "rtw_tx_key_handover_end("))
		tok = 5
	else if (index($0, "rtw_rx_key_install_sta("))
		tok = 6

	# the key and the port, inside the hand-over (st 3: begun, 4 and 5: a number written)
	if (index($0, "_rtw_memcpy(psta->dot118021x_UncstKey.skey,")) {
		if (st != 3)
			bad("a pairwise key copied in outside its hand-over")
		else
			key_in = 1
		# what test_keys.c's model of the two handlers (site_install_sta()) copies: at most 16 bytes
		if ($0 !~ /^\t+_rtw_memcpy\(psta->dot118021x_UncstKey\.skey,  param->u\.crypt\.key, \(param->u\.crypt\.key_len > 16 \? 16 : param->u\.crypt\.key_len\)\);$/)
			bad("a pairwise key copied in other than the first 16 bytes of the key handed over (the model of test_keys.c copies those)")
	}
	# the cipher a station-side install stores is the BSS's, which the model of test_keys.c stores; the AP side stores a constant
	if ($0 ~ /(^|[^A-Za-z0-9_])psta->dot118021XPrivacy[ \t]*=[^=]/ && $0 !~ /psta->dot118021XPrivacy = _[A-Z0-9_]+_;/ &&
	    $0 !~ /^\t+psta->dot118021XPrivacy = padapter->securitypriv\.dot11PrivacyAlgrthm;$/)
		bad("a station's cipher stored from other than the BSS's (padapter->securitypriv.dot11PrivacyAlgrthm), which the model of test_keys.c stores")
	if ($0 ~ /(^|[^A-Za-z0-9_])psta->ieee8021x_blocked[ \t]*=[^=]/) {
		if (st < 3 || st > 5)
			bad("a station's 802.1X port set outside the transmit hand-over of its pairwise key")
		else if (!key_in)
			bad("a peer's 802.1X port written before its pairwise key is copied in")
		else if (port_set)
			bad("a peer's 802.1X port written twice in one pairwise install")
		else if (!index($0, "psta->ieee8021x_blocked = rtw_tx_key_ap_blocked(") && prev_line !~ /^\t+if \(sta_open\)$/)
			bad("a station's 802.1X port written whatever the call brings: \"none\" does not open the port")
		else
			port_set = 1
	}
	if ($0 ~ /^\t+rtw_sta_cipher_set\(/) {
		if ($0 ~ /^\t+rtw_sta_cipher_set\(pstapriv, psta, sta_session$/)
			shut++
		else
			bad("the cipher of a key that is not a pairwise key is not stored for the session of the lookup")
	}
	if ($0 ~ /sta_open[ \t]*=[^=]/) {
		if ($0 ~ /^\t+sta_open = strcmp\(param->u\.crypt\.alg, "none"\) != 0;$/)
			opens++
		else
			bad("sta_open is not whether the call brings a key")
	}

	# "none" on the station side: the key is taken away, inside the hand-over and behind the mark
	if (index($0, "rtw_pairwise_key_remove(")) {
		if ($0 !~ /^\t+rtw_pairwise_key_remove\(psta\);$/ || prev_line !~ /^\t+if \(!sta_open\)$/)
			bad("a station's pairwise key taken away whatever the call brings")
		else if (st != 5 || !marked)
			bad("a station's pairwise key taken away outside the transmit hand-over of the call, or before the mark that it has a key is stored")
		else
			removes++
	}

	# what a pairwise install must not do any more: these act on the entry without the session
	if ($0 ~ /rtw_rx_key_install\(.*&psta->rx_key/)
		bad("a station's receive replay state installed without the session of its lookup")
	if ($0 ~ /rtw_setstakey_cmd\(padapter, psta, UNICAST_KEY/ || $0 ~ /rtw_ap_set_pairwise_key\(padapter, psta\)/)
		bad("a pairwise set-key command made without the session of the station's lookup")

	# step 7: the line after step 6, and nowhere else
	if (cmd_line && FNR == cmd_line) {
		if ($0 ~ /^\t+sta_cmd = (rtw_setstakey_cmd_session\(padapter, psta, sta_session, sta_open\)|rtw_ap_set_pairwise_key_session\(padapter, psta, sta_session\));$/)
			pairs++
		else
			bad("the set-key command does not follow the receive replay state, with the same session and, on the station side, the answer to whether the call brings a key")
		cmd_line = 0
		ans_line = FNR + 2
	} else if ($0 ~ /rtw_(setstakey_cmd|ap_set_pairwise_key)_session\(/)
		bad("a pairwise set-key command that does not hang on the receive replay state's answer")

	# the command answers: a removal is an error for the caller only while its key may still be in the CAM
	if (ans_line && FNR == ans_line) {
		if ($0 ~ /^\t+if \((!sta_open|!keyed) && !rtw_sta_key_removed\(pstapriv, psta, sta_session, sta_cmd == _SUCCESS\)\)$/)
			ans_line = -(FNR + 1)
		else {
			bad("the answer of a pairwise set-key command is dropped, or a removal is answered without asking whether its key went (rtw_sta_key_removed())")
			ans_line = 0
		}
	} else if (ans_line && FNR == -ans_line) {
		if ($0 ~ /^\t+ret = -EAGAIN;$/)
			answers++
		else
			bad("a removal whose key may still be in the CAM is not answered with an error")
		ans_line = 0
	}

	if (st == 1) {
		if (leaves && tok < 0)
			st = 2
		else if (tok >= 0 || FNR - guard_line > 3)
			bad("a pairwise same-key guard that does not leave")
	} else if (tok >= 0) {
		if (tok != st)
			bad(name[tok] " where a pairwise install has " name[st] " next")
		else if (tok == 0 && $0 !~ /if \(rtw_pairwise_key_reinstall\(/)
			bad("the answer of the pairwise same-key guard is not what decides")
		else if (tok == 3 && $0 !~ /dot11txpn\.val = rtw_tx_key_first_pn\(RTW_GET_LE64\(param->u\.crypt\.seq\), psta->dot11txpn\.val\);/)
			bad("the transmit number does not continue the station's")
		else if (tok == 4 && $0 !~ /dot11rxpn\.val = RTW_GET_LE64\(param->u\.crypt\.seq\);/)
			bad("the receive number is not the one the call hands over")
		else if (tok == 6 && $0 !~ /if \(rtw_rx_key_install_sta\(padapter, psta, sta_session, (sta_open|_TRUE), RTW_GET_LE64\(param->u\.crypt\.seq\)\)\)$/)
			bad("the receive replay state is not installed by the session of the lookup, or its answer is not what decides")
		else if (tok == 0) {
			guard_line = FNR
			st = 1
		} else if (tok == 6) {
			cmd_line = FNR + 1
			if (index($0, "rtw_rx_key_install_sta(padapter, psta, sta_session, sta_open, "))
				nones++
			st = 0
		} else {
			if (tok == 2)
				key_in = port_set = marked = 0
			else if (tok == 5 && !port_set)
				bad("a pairwise install whose hand-over ends without the peer's 802.1X port")
			else if (tok == 5)
				ports++
			st++
		}
	}

	# the mark that the station has its pairwise key
	if ($0 ~ /psta->bpairwise_key_installed[ \t]*=[^=]/) {
		if (st < 3 || st > 5)
			bad("a station marked as having its pairwise key outside the transmit hand-over of that key")
		else {
			marks++
			marked = 1
		}
	}

	# management group key
	if (index($0, "rtw_bip_key_reinstall(")) {
		if ($0 ~ /if \(!rtw_bip_key_reinstall\(/) {
			bip_left = 1
			# the block the guard opens ends at a brace of its own depth
			bip_close = $0
			sub(/if.*$/, "}", bip_close)
		}
		else if ($0 ~ /if \(rtw_bip_key_reinstall\(/) {
			bip_left = 0
			bip_close = ""
		}
		else
			bad("the answer of the management group key's same-key guard is not what decides")
		bip_open = 1
		bip_line = FNR
	} else if (bip_open && !bip_left && leaves && FNR - bip_line <= 3) {
		bip_left = 1
		bip_close = ""
	} else if (bip_open && bip_close != "" && $0 == bip_close)
		bip_open = 0
	if ($0 ~ /dot11wBIP[rt]xpn\.val[ \t]*=[^=]/) {
		if (!(bip_open && bip_left && FNR - bip_line <= 8))
			bad("a management group key's packet number written without its same-key guard")
		else
			bips++
		bip_open = 0
	}

	# TKIP MIC keys
	if ($0 ~ /if \(/)
		last_if = $0
	if (index($0, "crypt.key[16]") || index($0, "crypt.key[24]")) {
		if (last_if !~ /if \(strcmp\(param->u\.crypt\.alg, "TKIP"\) == 0\) \{/)
			bad("bytes behind the 16 key bytes are read where the cipher is not known to be TKIP")
		else
			mics++
	}

	# the model of test_keys.c takes the transmit MIC key from bytes 16..23 and the receive one from 24..31
	if (index($0, "psta->dot11tkiptxmickey") && $0 !~ /^\t+_rtw_memcpy\(psta->dot11tkiptxmickey\.skey, &\(param->u\.crypt\.key\[16\]\), 8\);$/)
		bad("a station's transmit MIC key is not bytes 16 to 23 of the key handed over")
	if (index($0, "psta->dot11tkiprxmickey") && $0 !~ /^\t+_rtw_memcpy\(psta->dot11tkiprxmickey\.skey, &\(param->u\.crypt\.key\[24\]\), 8\);$/)
		bad("a station's receive MIC key is not bytes 24 to 31 of the key handed over")

	# group key
	if (index($0, "rtw_group_key_reinstall(")) {
		if ($0 !~ /if \(rtw_group_key_reinstall\(/)
			bad("the answer of the group key's same-key guard is not what decides")
		grp_open = 1
		grp_line = FNR
	} else if (grp_open && leaves && FNR - grp_line <= 3) {
		grps++
		grp_open = 0
	} else if (grp_open && FNR - grp_line > 3) {
		bad("a group same-key guard that does not leave")
		grp_open = 0
	}
}

# the line before, for the condition a station's port store stands under
{
	prev_line = $0
}

END {
	if (st)
		bad("the file ends inside a pairwise install, before " name[st])
	if (pairs != 4 || ports != 4 || nones != 2 || bips != 4 || grps != 4) {
		printf "FAIL key-sites: %d of 4 pairwise installs, %d of 4 opening the port with the key, %d of 2 station installs whose \"none\" leaves RX without a key, %d of 4 management group, %d of 4 group key installs found\n", \
			pairs, ports, nones, bips, grps > "/dev/stderr"
		failed = 1
	}
	if (mics != 16) {
		printf "FAIL key-sites: %d of 16 MIC key copies found\n", mics > "/dev/stderr"
		failed = 1
	}
	if (shut != 2 || opens != 2) {
		printf "FAIL key-sites: %d of 2 station handlers leave the port shut for a key that is not a pairwise key, %d of 2 take a call that does not say \"none\" for one that brings a key\n", \
			shut, opens > "/dev/stderr"
		failed = 1
	}
	if (answers != 4) {
		printf "FAIL key-sites: %d of 4 pairwise handlers answer a removal by whether its key went\n", \
			answers > "/dev/stderr"
		failed = 1
	}
	if (removes != 2) {
		printf "FAIL key-sites: %d of 2 station handlers take the pairwise key out of the entry for \"none\"\n", \
			removes > "/dev/stderr"
		failed = 1
	}
	if (marks != 4) {
		printf "FAIL key-sites: %d of 4 pairwise installs mark the station as having its key inside the hand-over\n", \
			marks > "/dev/stderr"
		failed = 1
	}
	exit failed
}

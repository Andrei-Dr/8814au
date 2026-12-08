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
#   4. the hand-over ends;
#   5. the receive number starts where the call says;
#   6. the receive replay state is installed.
# Each step once, in this order, and none of them anywhere else: the guard
# covers both numbers, and the two numbers are written apart.
#
# The 802.1X port of the station the key is for is set in the same four
# places, and only between steps 2 and 4: the hand-over's last look and its
# end are one hold of the lock a session ends under, so the store is made
# for the association that was looked up. Before step 2 the entry may have
# changed hands, and the port of a new association would open ahead of its
# handshake. (The group station's port, pbcmc_sta, is the interface's own.)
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
	name[4] = "the end of the transmit hand-over"
	name[5] = "the receive number"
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
	else if (index($0, "rtw_tx_key_handover_end("))
		tok = 4
	else if ($0 ~ /dot11rxpn\.val[ \t]*=[^=]/)
		tok = 5
	else if ($0 ~ /rtw_rx_key_install\(.*&psta->rx_key/)
		tok = 6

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
		else if (tok == 5 && $0 !~ /dot11rxpn\.val = RTW_GET_LE64\(param->u\.crypt\.seq\);/)
			bad("the receive number is not the one the call hands over")
		else if (tok == 0) {
			guard_line = FNR
			st = 1
		} else if (tok == 6) {
			pairs++
			st = 0
		} else
			st++
	}

	# the station's 802.1X port: st is the step that comes next
	if ($0 ~ /psta->ieee8021x_blocked[ \t]*=[^=]/ && $0 !~ /pbcmc_sta->/) {
		if (st != 3 && st != 4)
			bad("a station's 802.1X port set outside the transmit hand-over of its pairwise key")
		else
			ports++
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

END {
	if (st)
		bad("the file ends inside a pairwise install, before " name[st])
	if (pairs != 4 || bips != 4 || grps != 4) {
		printf "FAIL key-sites: %d of 4 pairwise, %d of 4 management group, %d of 4 group key installs found\n", \
			pairs, bips, grps > "/dev/stderr"
		failed = 1
	}
	if (mics != 16) {
		printf "FAIL key-sites: %d of 16 MIC key copies found\n", mics > "/dev/stderr"
		failed = 1
	}
	if (ports != 4) {
		printf "FAIL key-sites: %d of 4 pairwise installs set the station's 802.1X port inside the hand-over\n", \
			ports > "/dev/stderr"
		failed = 1
	}
	exit failed
}

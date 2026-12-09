# SPDX-License-Identifier: GPL-2.0
#
# The group RX MIC key of a TKIP group key (dot118021XGrprxmickey[]), which
# RX reads for a group-addressed frame's MIC check while it walks a transfer
# (recvframe_chkmic()). No host test compiles these places. Run by
# "make wiring" over os_dep/linux/ioctl_cfg80211.c, os_dep/linux/ioctl_linux.c
# and core/rtw_recv.c.
#
# The key is written in one place, rtw_rx_group_key_install(), with the RX
# walk held: a frame is checked against the old MIC key or the new one, never
# against eight bytes half written. An AP that rekeys its TKIP group key into
# the key ID in use would otherwise get a false MIC failure reported (and two
# of them start the countermeasures). The pairwise MIC key changes the same
# way (rtw_rx_key_sw_take()).
# - the four set-key handlers (cfg80211 and WEXT, AP and station side) hand
#   the group key's RX MIC key (bytes 24-31 of a TKIP key) to
#   rtw_rx_group_key_install() and copy none themselves; the station side
#   puts the key ID's RX state in place in the same call;
# - rtw_rx_group_key_install() copies it between rtw_rx_walker_hold() and
#   rtw_rx_walker_release(), and sets the RX key state of the key ID in the
#   same held step;
# - nothing else in these files writes it.

function bad(msg)
{
	printf "FAIL grpmic-sites: %s:%d: %s\n", FILENAME, FNR, msg > "/dev/stderr"
	failed = 1
}

FNR == 1 {
	infn = 0
}

# a write: the MIC key as the destination of a copy or an assignment
/_rtw_memcpy\([^,]*dot118021XGrprxmickey/ || /dot118021XGrprxmickey\[[^]]*\][^=]*=[^=]/ {
	if (!infn)
		bad("the group RX MIC key is written outside rtw_rx_group_key_install(), without the RX walk held")
	else if (step != 1)
		bad("the group RX MIC key is written in rtw_rx_group_key_install() outside the RX walk")
	else
		step = 2
	writes++
}

/^void rtw_rx_group_key_install\(/ {
	infn = 1
	step = 0
	fns++
	next
}

infn && /^\trtw_rx_walker_hold\(adapter\);$/ {
	if (step != 0)
		bad("rtw_rx_group_key_install() holds the RX walk twice")
	step = 1
}

infn && /^\t\trtw_rx_key_set\(&sec->grp_rx_key\[idx\], / {
	if (step != 1 && step != 2)
		bad("rtw_rx_group_key_install() sets the RX key state outside the RX walk")
	sets++
}

infn && /^\trtw_rx_walker_release\(adapter\);$/ {
	if (step != 2)
		bad("rtw_rx_group_key_install() lets the RX walk go before the MIC key is in place")
	step = 3
}

infn && /^}$/ {
	if (step != 3)
		bad("rtw_rx_group_key_install() ends with the RX walk held, or never held it")
	infn = 0
}

# the handlers' calls: the key ID and the MIC key of the call
/rtw_rx_group_key_install\(padapter, param->u\.crypt\.idx(,|$)/ {
	calls++
}

# the AP side: the RX half of the TKIP key's MIC keys (bytes 24-31), no RX state
/^\t+rtw_rx_group_key_install\(padapter, param->u\.crypt\.idx, _TKIP_, 0, &\(param->u\.crypt\.key\[24\]\), _FALSE\);$/ {
	apcalls++
}

# the station side: the RX half of a TKIP key's MIC keys, and the key ID's RX state in the same call
/^\t+grp_rxmic = &\(param->u\.crypt\.key\[24\]\);$/ {
	stamics++
}
/^\t+, RTW_GET_LE64\(param->u\.crypt\.seq\), grp_rxmic, _TRUE\);$/ {
	stacalls++
}

END {
	if (fns != 1 || sets != 1 || writes != 1 || calls != 4 || apcalls != 2 || stamics != 2 || stacalls != 2) {
		printf "FAIL grpmic-sites: %d of 1 rtw_rx_group_key_install(), %d of 1 RX key state set in it, %d of 1 writes of the group RX MIC key, %d of 4 set-key handlers calling it, %d of 2 AP calls with the RX MIC key, %d of 2 station RX MIC keys taken, %d of 2 station calls with them and the RX state\n", \
			fns, sets, writes, calls, apcalls, stamics, stacalls > "/dev/stderr"
		failed = 1
	}
	exit failed
}

# SPDX-License-Identifier: GPL-2.0
#
# A group key's bytes (dot118021XGrpKey[]), its TKIP RX MIC key
# (dot118021XGrprxmickey[]) and the mark that its key ID holds a key
# (grp_key_in_place), which RX reads for a group-addressed frame while it
# walks a transfer: a key ID it finds marked is one it decrypts, and checks
# the MIC of, a frame with (rtw_group_key_slot_ready(), recvframe_chkmic()).
# No host test compiles these places. Run by "make wiring" over
# os_dep/linux/ioctl_cfg80211.c, os_dep/linux/ioctl_linux.c and
# core/rtw_recv.c.
#
# All three are written in one place, rtw_rx_group_key_install(), with the RX
# walk held, the mark after the bytes: a key ID marked before its bytes are in
# place holds zeroes, and a frame anyone made under them would decrypt and
# pass; a frame is checked against the old MIC key or the new one, never
# against eight bytes half written (an AP that rekeys its TKIP group key into
# the key ID in use would otherwise get a false MIC failure reported, and two
# of them start the countermeasures). The pairwise MIC key changes the same
# way (rtw_rx_key_sw_take()).
# - the four set-key handlers (cfg80211 and WEXT, AP and station side) hand
#   the group key (and the RX MIC key, bytes 24-31 of a TKIP key) to
#   rtw_rx_group_key_install() and copy neither themselves; the station side
#   puts the key ID's RX state in place in the same call;
# - rtw_rx_group_key_install() refuses a key ID above 3, then, between
#   rtw_rx_walker_hold() and rtw_rx_walker_release(), copies the key, then
#   the RX MIC key, then sets the mark, then the key ID's RX key state;
# - nothing else in these files writes the key, the RX MIC key or the mark.
# A copy is read as one statement, up to its ";" (a destination on a line of
# its own is still the destination), and every _rtw_mem*() call (a copy, a
# fill) whose destination is the key or the MIC key is a write.

function bad(msg)
{
	printf "FAIL grpmic-sites: %s:%d: %s\n", FILENAME, FNR, msg > "/dev/stderr"
	failed = 1
}

# a statement of interest, whitespace taken out, once its ";" is read
function stmt_done(s)
{
	# a write of the RX MIC key or of the key: the destination of a copy or a fill
	if (s ~ /^_rtw_mem[a-z]+\(&?\(?[^,]*dot118021XGrprxmickey\[/)
		write_mic()
	if (s ~ /^_rtw_mem[a-z]+\(&?\(?[^,]*dot118021XGrpKey\[/)
		write_key()
	if (s ~ /^rtw_rx_group_key_install\(/)
		call(s)
}

function write_mic()
{
	if (!infn)
		bad("the group RX MIC key is written outside rtw_rx_group_key_install(), without the RX walk held")
	else if (step != 2)
		bad("the group RX MIC key is written in rtw_rx_group_key_install() outside the RX walk, or before the key")
	else
		step = 3
	micwrites++
}

function write_key()
{
	if (!infn)
		bad("a group key is written outside rtw_rx_group_key_install(), without the RX walk held")
	else if (step != 1)
		bad("a group key is written in rtw_rx_group_key_install() outside the RX walk, or after its mark")
	else
		step = 2
	keywrites++
}

function call(s)
{
	calls++
	if (s == "rtw_rx_group_key_install(padapter,param->u.crypt.idx,strcmp(param->u.crypt.alg,\"TKIP\")==0?_TKIP_:_AES_,RTW_GET_LE64(param->u.crypt.seq),param->u.crypt.key,param->u.crypt.key_len,grp_rxmic,_TRUE);")
		stacalls++
	else if (s == "rtw_rx_group_key_install(padapter,param->u.crypt.idx,_TKIP_,0,param->u.crypt.key,param->u.crypt.key_len,&(param->u.crypt.key[24]),_FALSE);")
		aptkip++
	else if (s == "rtw_rx_group_key_install(padapter,param->u.crypt.idx,_AES_,0,param->u.crypt.key,param->u.crypt.key_len,NULL,_FALSE);")
		apccmp++
	else if (s == "rtw_rx_group_key_install(padapter,param->u.crypt.idx,param->u.crypt.key_len==13?_WEP104_:_WEP40_,0,param->u.crypt.key,param->u.crypt.key_len,NULL,_FALSE);")
		apwep++
	else
		bad("a call of rtw_rx_group_key_install() that is none of the handlers' forms: " s)
}

FNR == 1 {
	infn = 0
	instmt = 0
}

# comment lines are no code
/^[ \t]*(\*|\/\*|\/\/)/ {
	next
}

# a write by assignment: the MIC key, the key, the mark
/dot118021XGrprxmickey\[[^]]*\][^=]*=[^=]/ {
	write_mic()
}
/dot118021XGrpKey\[[^]]*\][^=]*=[^=]/ {
	write_key()
}
/grp_key_in_place[ \t]*(\|=|=[^=])/ {
	if (!infn)
		bad("a key ID is marked as holding a group key outside rtw_rx_group_key_install(), without the RX walk held")
	else if (step != 2 && step != 3)
		bad("rtw_rx_group_key_install() marks the key ID before the key is in place, or outside the RX walk")
	else if ($0 !~ /^\tsec->grp_key_in_place \|= BIT\(idx\);$/)
		bad("rtw_rx_group_key_install() marks another key ID than its own, or clears marks")
	else
		step = 4
	marks++
}

/^void rtw_rx_group_key_install\(/ {
	infn = 1
	step = -1
	fns++
	next
}

infn && step == -1 && /^\tif \(idx >= 4\)$/ {
	guard = NR
}
infn && step == -1 && guard && NR == guard + 1 && /^\t\treturn;$/ {
	step = 0
}

infn && /^\trtw_rx_walker_hold\(adapter\);$/ {
	if (step != 0)
		bad("rtw_rx_group_key_install() holds the RX walk twice, or takes a key ID above 3")
	step = 1
}

infn && /^\t\trtw_rx_key_set\(&sec->grp_rx_key\[idx\], / {
	if (step != 4)
		bad("rtw_rx_group_key_install() sets the RX key state outside the RX walk, or before the key ID's mark")
	sets++
}

infn && /^\trtw_rx_walker_release\(adapter\);$/ {
	if (step != 4)
		bad("rtw_rx_group_key_install() lets the RX walk go before the key, its MIC key and its mark are in place")
	step = 5
}

infn && /^}$/ {
	if (step != 5)
		bad("rtw_rx_group_key_install() ends with the RX walk held, or never held it")
	infn = 0
}

# the statements read whole: copies and fills, and the installer's calls
!instmt && /(_rtw_mem[a-z]+|rtw_rx_group_key_install)\(/ && !/^void rtw_rx_group_key_install\(/ {
	instmt = 1
	stmt = ""
}
instmt {
	t = $0
	sub(/\/\*.*\*\/[ \t]*$/, "", t)
	gsub(/[ \t]/, "", t)
	stmt = stmt t
	if (t ~ /;$/) {
		instmt = 0
		s = stmt
		sub(/^.*[^A-Za-z0-9_]_rtw_mem/, "_rtw_mem", s)
		sub(/^.*[^A-Za-z0-9_]rtw_rx_group_key_install\(/, "rtw_rx_group_key_install(", s)
		stmt_done(s)
	}
}

# the station side: the RX half of a TKIP key's MIC keys, taken for the call
/^\t+grp_rxmic = &\(param->u\.crypt\.key\[24\]\);$/ {
	stamics++
}

END {
	if (fns != 1 || keywrites != 1 || micwrites != 1 || marks != 1 || sets != 1 || calls != 8 \
	    || stacalls != 2 || aptkip != 2 || apccmp != 2 || apwep != 2 || stamics != 2) {
		printf "FAIL grpmic-sites: %d of 1 rtw_rx_group_key_install(), %d of 1 writes of a group key, %d of 1 writes of the group RX MIC key, %d of 1 marks, %d of 1 RX key state set in it, %d of 8 set-key calls of it, of which %d of 2 station calls with the key, the RX MIC key and the RX state, %d of 2 AP TKIP, %d of 2 AP CCMP and %d of 2 AP WEP calls with the key; %d of 2 station RX MIC keys taken\n", \
			fns, keywrites, micwrites, marks, sets, calls, stacalls, aptkip, apccmp, apwep, stamics > "/dev/stderr"
		failed = 1
	}
	exit failed
}

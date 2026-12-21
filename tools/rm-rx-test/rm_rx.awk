# SPDX-License-Identifier: GPL-2.0
#
# awk -f rm_rx.awk rtw_rm_fsm.h rtw_rm.h rtw_rm.c rtw_mlme_ext.c
#     cut out of the 802.11k code (CONFIG_RTW_80211K) what takes fields of
#     received frames: from include/rtw_rm_fsm.h its constants, enums and
#     structures; from include/rtw_rm.h the events and rtw_rm_copy_field();
#     from core/rtw_rm.c the readers of the RM Enabled Capabilities element
#     (rtw_ap_parse_sta_rm_en_cap(), RM_IE_handler()), of a radio measurement
#     request (rm_recv_radio_mens_req(), rm_parse_meas_req() and the three
#     subelement walkers) and of a neighbor report response
#     (rm_radio_mens_nb_rep()), and the builder of a beacon report's
#     Reported Frame Body (rm_gen_bcn_detail_elem()), each whole, with the
#     macros they use; from core/rtw_mlme_ext.c the copy of the element out
#     of a scanned BSS (collect_bss_info()), as a function bss_rm_en_cap()
# awk -v check=1 -f rm_rx.awk rtw_rm_fsm.h rtw_rm.h rtw_rm.c rtw_mlme_ext.c
#     the rules no run here can hold: no RM Enabled Capabilities element is
#     copied but by rtw_rm_copy_field() bounded by sizeof its destination;
#     a beacon report frame takes reports only while its extension xmit
#     buffer holds them behind the TX descriptor, header and action fields,
#     and only as many frames as the measurement has buffers for; the site
#     survey of a beacon request takes the requested SSID whole;
#     core/rtw_rm.c casts no pointer to a pointer to a 16-, 32- or 64-bit
#     type by any of its fixed-width names, or to a short (a field of a
#     frame read through one needs an alignment the frame does not give
#     it; pointers to int and long are left alone: locals are cast to them)

function fname(line) {
	if (line ~ /^static int rm_s_elem_ok\(/ || line ~ /^static int rm_parse_(ch_load|noise_histo|bcn_req)_s_elem\(/ ||
	    line ~ /^static int rm_parse_meas_req\(/ || line ~ /^int rm_recv_radio_mens_req\(/ ||
	    line ~ /^int rm_radio_mens_nb_rep\(/ || line ~ /^void rtw_ap_parse_sta_rm_en_cap\(/ ||
	    line ~ /^void RM_IE_handler\(/ || line ~ /^static u8 \*rm_gen_bcn_detail_elem\(/)
		return 1
	return 0
}

FNR == 1 { file = FILENAME; sub(/.*\//, "", file); seen[file] = 1 }

!check && file == "rtw_rm_fsm.h" && /^#ifdef CONFIG_RTW_80211K$/ { h = 1; next }
!check && file == "rtw_rm_fsm.h" && h && /^char \*rm_state_name\(/ { h = 0; heads++ }
!check && file == "rtw_rm_fsm.h" && h { print; next }

!check && file == "rtw_rm.h" && /^enum RM_EV_ID \{$/ { e = 1 }
!check && file == "rtw_rm.h" && e { print; if ($0 ~ /^};$/) e = 0; next }
!check && file == "rtw_rm.h" && /^static inline void rtw_rm_copy_field\(/ { g = 1 }
!check && file == "rtw_rm.h" && g { print; if ($0 ~ /^}$/) g = 0; next }

!check && file == "rtw_rm.c" && /^#define (RM_MEAS_REQ_FIXED_LEN|RM_BCN_REQ_FIXED_LEN|RM_BCN_REP_FRAME_BODY_MAX)[ \t]/ { print; next }
!check && file == "rtw_rm.c" && !f && fname($0) { f = 1; if ($0 !~ /rm_s_elem_ok/) fns++ }
!check && file == "rtw_rm.c" && f { print; if ($0 ~ /^}/) { f = 0; print "" } next }

!check && file == "rtw_mlme_ext.c" && /^\tp = rtw_get_ie\(bssid->IEs \+ ie_offset, _EID_RRM_EN_CAP_IE_, &len, bssid->IELength - ie_offset\);$/ {
	print "static void bss_rm_en_cap(WLAN_BSSID_EX *bssid, u8 ie_offset)"
	print "{"
	print "\tu8 *p;"
	print "\tsint len;"
	print ""
	print
	b = 2; bss++
	next
}
!check && file == "rtw_mlme_ext.c" && b { print; if (--b == 0) print "}" ; next }

# the rules
file == "rtw_rm.c" || file == "rtw_mlme_ext.c" {
	if ($0 ~ /rm_en_cap/ && $0 ~ /_rtw_memcpy\(|memcpy\(/)
		raw = raw "\n" file ":" FNR ": " $0
}
file == "rtw_rm.c" && /rtw_rm_copy_field\(psta->rm_en_cap, sizeof\(psta->rm_en_cap\),$/ { sized++ }
file == "rtw_rm.c" && /rtw_rm_copy_field\(padapter->rmpriv\.rm_en_cap_assoc,$/ { assoc = 1; next }
file == "rtw_rm.c" && assoc { if ($0 ~ /^\t\tsizeof\(padapter->rmpriv\.rm_en_cap_assoc\), pIE->data, pIE->Length\);$/) sized++; assoc = 0 }
file == "rtw_mlme_ext.c" && /^\t\trtw_rm_copy_field\(bssid->PhyInfo\.rm_en_cap, sizeof\(bssid->PhyInfo\.rm_en_cap\), p \+ 2, len\);$/ { sized++ }
file == "rtw_rm.c" && /^#define RM_BCN_REP_PKT_MAX\t\(\(int\)\(MAX_XMIT_EXTBUF_SZ - TXDESC_OFFSET \\$/ { pkt = 1; next }
file == "rtw_rm.c" && pkt == 1 { pkt = $0 ~ /^\t- sizeof\(struct rtw_ieee80211_hdr_3addr\) - 3\)\)$/ ? 2 : 0; next }
file == "rtw_rm.c" && /^\t\t\tif \(my_len \+ len <= RM_BCN_REP_PKT_MAX\) \{$/ { fits++ }
file == "rtw_rm.c" && /^\t\t\t\tif \(buf_idx \+ 1 >= MAX_BUF_NUM\)/ { frames++ }
file == "rtw_rm.c" && /MAX_XMIT_EXTBUF_SZ - \(my_len/ { raw = raw "\n" file ":" FNR ": " $0 }
file == "rtw_rm.c" && /^\t_rtw_memcpy\(&parm\.ssid\[0\], &prm->q\.opt\.bcn\.ssid, sizeof\(parm\.ssid\[0\]\)\);$/ { ssid++ }
file == "rtw_rm.c" && /\(((const|volatile)[ \t]+)*((__)?[us](16|32|64)|__(le|be)(16|32|64)|u?int(16|32|64)_t|unsigned[ \t]+short|short)([ \t]+(const|volatile))*[ \t]*\*[ \t]*\)/ { cast = cast "\n" file ":" FNR ": " $0 }

END {
	if (check) {
		if (raw != "" || cast != "" || sized != 3 || pkt != 2 || fits != 1 || frames != 1 || ssid != 1) {
			print "rm_rx: an RM Enabled Capabilities element is copied without rtw_rm_copy_field() and sizeof its" \
			      " destination, a beacon report frame is filled past its xmit buffer or its measurement's" \
			      " buffers, a site survey takes part of the requested SSID, or a pointer is cast to a pointer" \
			      " to a wider type: sized " sized + 0 \
			      ", frame size " pkt + 0 ", fit " fits + 0 ", frames " frames + 0 ", SSID " ssid + 0 raw cast
			exit 1
		}
		print "rm_rx: every RM Enabled Capabilities copy is bounded by its destination; a beacon report frame" \
		      " fits its xmit buffer; a site survey takes the requested SSID whole; no pointer is cast to a" \
		      " pointer to a wider type"
		exit 0
	}
	if ((seen["rtw_rm_fsm.h"] && heads != 1) || (seen["rtw_rm.c"] && fns != 9) || (seen["rtw_mlme_ext.c"] && bss != 1)) {
		print "#error the 802.11k readers not found (header " heads + 0 ", functions " fns + 0 ", scan copy " bss + 0 ")"
		exit 1
	}
}

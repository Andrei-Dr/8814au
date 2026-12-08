# SPDX-License-Identifier: GPL-2.0
#
# Places that must go by a rule the tests check alone, where no host test
# compiles the place itself:
#
# - rtw_wep_decrypt() (core/rtw_security.c) refuses a frame whose key ID
#   names a slot without a WEP key, by rtw_wep_keylen_ok() on that slot's
#   length, before the key is copied or anything decrypted;
# - OnAuth() (core/rtw_mlme_ext.c) takes the answer to a shared key
#   challenge by rtw_auth_challenge_answered(), told whether the frame was
#   decrypted (it has an IV: offset is not 0);
# - os_dep/linux/recv_linux.c counts what it hands to the stack where it
#   hands it over: each frame netif_rx() took for the interface, each frame
#   an AP forwards to a station instead, and each batch of the NAPI paths,
#   by the frames and bytes the loop handed to napi_deliver().
#
# usage: awk -f call_sites.awk core/rtw_security.c core/rtw_mlme_ext.c os_dep/linux/recv_linux.c
function fail(msg) { print "wiring: " msg; bad = 1 }

FNR == 1 { file = FILENAME; sub(/.*\//, "", file); fn = "" }
file == "recv_linux.c" && /rtw_rx_stack_add\(/ { adds++ }
file == "recv_linux.c" && /rtw_netif_rx\(padapter->pnetdev, / { nrx++ }
/^}/ { fn = ""; next }

file == "rtw_security.c" && /^u32 rtw_wep_decrypt\(_adapter  \*padapter, u8 \*precvframe\)$/ { fn = "wep"; next }
fn == "wep" && /rtw_wep_keylen_ok\(/ { wk++ }
fn == "wep" && /^\t\tkeylength = psecuritypriv->dot11DefKeylen\[keyindex\];$/ { w = 1; next }
fn == "wep" && w == 1 && /^\t\t\/\*/ { next }
fn == "wep" && w == 1 { w = /^\t\tif \(!rtw_wep_keylen_ok\(keylength\)\)$/ ? 2 : -1; next }
fn == "wep" && w == 2 { w = /^\t\t\treturn _FAIL;$/ ? 3 : -1; next }
fn == "wep" && /_rtw_memcpy\(&wepkey\[3\]|arcfour_init\(/ && w != 3 { fail("rtw_wep_decrypt() uses the key of a slot before rtw_wep_keylen_ok() checked it") }

file == "rtw_mlme_ext.c" && /^unsigned int OnAuth\(_adapter \*padapter, union recv_frame \*precv_frame\)$/ { fn = "auth"; next }
fn == "auth" && /rtw_auth_challenge_answered\(/ {
	ac++
	if ($0 !~ /^\t\t\tif \(!rtw_auth_challenge_answered\(offset != 0, pframe \+ WLAN_HDR_A3_LEN, len - WLAN_HDR_A3_LEN$/)
		fail("OnAuth() does not tell rtw_auth_challenge_answered() whether the frame was decrypted (offset != 0) or hands it another body")
}

file == "recv_linux.c" && /^void rtw_recv_poll_deliver\(_adapter \*padapter\)$/ { fn = "batch"; nb++; bl = 0; next }
file == "recv_linux.c" && /^static int napi_recv\(_adapter \*padapter, int budget\)$/ { fn = "batch"; nb++; bl = 0; next }
fn == "batch" && /^\t\tpkts\+\+;$/ { bl++ }
fn == "batch" && /^\t\tbytes \+= napi_skb_frame_len\(pskb\);$/ { bl++ }
fn == "batch" && /napi_deliver\(padapter, pskb\)/ { bl++ }
fn == "batch" && /^\tif \(pkts\)$/ { bc = 1; next }
fn == "batch" && bc == 1 { bc = 0; if ($0 ~ /^\t\trtw_rx_stack_add\((&padapter->recvpriv|precvpriv), pkts, bytes\);$/ && bl == 3) bok++ }

file == "recv_linux.c" && /^\t\tret = rtw_netif_rx\(padapter->pnetdev, pkt\);$/ { nr = 1; next }
nr == 1 { nr = /^\t\tif \(ret == NET_RX_SUCCESS\) \{$/ ? 2 : 0; next }
nr == 2 { nr = 0; if (/^\t\t\trtw_rx_stack_add\(precvpriv, 1, len\);$/) ok_ind++ }

file == "recv_linux.c" && /^\t\} else if \(rtw_netif_rx\(padapter->pnetdev, skb\) == NET_RX_SUCCESS\) \{$/ { nm = 1; next }
nm == 1 { nm = 0; if (/^\t\trtw_rx_stack_add\(precvpriv, 1, len\);$/) ok_mon++ }

file == "recv_linux.c" && /^\t\t\t\t\t_rtw_xmit_entry\(pkt, pnetdev\);$/ { fw = 1; next }
fw >= 1 && /^\t\t\t\t\t\trtw_rx_stack_add\(precvpriv, 1, len\);$/ { fw = 2; next }
fw == 2 && /^\t\t\t\t\t\treturn;$/ { ok_fwd++; fw = 0 }
fw == 1 && /^\t\t\t\t\t\treturn;$/ { fw = 0 }

END {
	if (w != 3 || wk != 1) fail("rtw_wep_decrypt() does not refuse a key slot without a WEP key by rtw_wep_keylen_ok(keylength) before it decrypts")
	if (ac != 1) fail("OnAuth() takes the answer to a challenge " ac " times by rtw_auth_challenge_answered(), not once")
	if (nb != 2 || bok != 2) fail("the NAPI paths do not count each batch they hand to napi_deliver() (" bok " of 2)")
	if (ok_ind != 1) fail("rtw_os_recv_indicate_pkt() does not count a frame netif_rx() took")
	if (ok_mon != 1) fail("rtw_recv_monitor() does not count a frame netif_rx() took")
	if (ok_fwd != 1) fail("rtw_os_recv_indicate_pkt() does not count a frame an AP forwards without a copy for the stack")
	if (adds != 5 || nrx != 2) fail("recv_linux.c counts " adds " times (5 expected) for " nrx " netif_rx() calls on the interface (2 expected)")
	exit bad
}

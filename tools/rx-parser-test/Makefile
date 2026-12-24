# SPDX-License-Identifier: GPL-2.0
#
# User-space tests of the driver's RX parser. They compile the parser headers
# the module itself is built from (../../include), not copies.
#
#   make check          fixed cases + ITERS random rounds, under ASan and UBSan
#   make mutants        remove each guard from a scratch copy of the parser in
#                       turn; every such build must fail the tests
#   make fuzz           coverage-guided fuzzing (clang libFuzzer), FUZZ_SECS long
#   make pcap           write every radiotap header the builder can emit to
#                       radiotap.pcap and let tshark look for malformed ones
#   make rtap-vectors   print every radiotap header the builder can emit as one
#                       JSON line, with the values that went in: the oracle of
#                       a radiotap reader outside this directory. SAN= builds
#                       it without the sanitizers, RTAP_OUT=path elsewhere
#   make corpus         write transfers and their expected outcome to corpus/,
#                       for the rx_selftest proc node of a debug build
#   make vectors        regenerate ccmp_vectors.h (the known answers of the CCMP
#                       test) from OpenSSL; needs python3 with "cryptography"
#
CC ?= cc
ITERS ?= 200000
SEED ?= 0
FUZZ_SECS ?= 60
PARSER_INC ?= ../../include
CORE ?= ../../core
OSDEP ?= ../../os_dep/linux
HAL ?= ../../hal/rtl8814a/usb
HALCOM ?= ../../hal

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow -Wno-missing-field-initializers
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote . -iquote $(PARSER_INC) -idirafter $(PARSER_INC)

# the model of the key hand-over; mutants.sh builds a mutated copy
TXKEY_SRC ?= test_txkey.c
SRCS := test_agg.c test_desc.c test_hdr.c test_c2h.c test_rtap.c test_ccmp.c test_mic.c test_pn.c test_msdu.c test_ie.c test_getters.c test_wep.c test_keys.c $(TXKEY_SRC) test_rxagg.c test_recvbuf.c test_pppoe.c test_br.c
HDRS := t.h rxparse_host.h $(PARSER_INC)/rtl8814a_rxparse.h $(PARSER_INC)/rtw_rx_frame.h $(PARSER_INC)/rtw_rx_mon_walk.h $(PARSER_INC)/rtw_rx_radiotap.h $(PARSER_INC)/rtw_rx_quality.h $(PARSER_INC)/rtw_rx_pn.h $(PARSER_INC)/rtw_tx_key.h $(PARSER_INC)/rtw_rx_msdu.h $(PARSER_INC)/rtw_rx_ie.h $(PARSER_INC)/rtl8814a_recv.h $(PARSER_INC)/rtw_rx_agg.h $(PARSER_INC)/rtw_pppoe_tag.h $(PARSER_INC)/rtw_br_frame.h $(PARSER_INC)/rtw_pmf.h $(PARSER_INC)/rtw_memneq.h
OUT ?= rxparse_test
RTAP_OUT ?= rtap_vectors
# rates 0..0x56 x 5 bandwidth states x A-MPDU x 16 chain masks x signal
RTAP_LINES := 27840
# the start of every inline source rule below (normalize.awk says what it does)
NORM := $(shell grep -v '^\#' normalize.awk)

.PHONY: check pn-sites key-sites mode-sites wiring reformat mutants fuzz pcap rtap-vectors corpus vectors clean

check: pn-sites key-sites mode-sites wiring reformat $(OUT) $(RTAP_OUT)
	./$(OUT) $(ITERS) $(SEED)
	@n=$$($(abspath $(RTAP_OUT)) | wc -l); [ "$$n" -eq $(RTAP_LINES) ] || \
		{ echo "FAIL rtap-vectors: $$n lines for the builder's input domain, want $(RTAP_LINES)"; exit 1; }

# the source rules on the same sources with spaces for tabs and blanks at the ends of lines
reformat:
	@sh ./reformat-check.sh

# The four places that install a pairwise key from user space (cfg80211 and
# WEXT, AP and station side) continue the station's transmit number through
# rtw_tx_key_first_pn(); every other write of a dot11txpn there is the group
# station's. No host test reaches those places, so a merge that brings back
# a plain assignment fails here.
pn-sites:
	@n=$$(cat $(OSDEP)/*.c | grep -cE 'dot11txpn\.val = rtw_tx_key_first_pn\('); \
	o=$$(cat $(OSDEP)/*.c | grep -E 'dot11txpn\.val[[:space:]]*=[^=]' | \
		grep -vcE 'pbcmc_sta->dot11txpn\.val = |dot11txpn\.val = rtw_tx_key_first_pn\('); \
	[ "$$n" = 4 ] && [ "$$o" = 0 ] || { echo "FAIL pn-sites: $$n of 4 pairwise installs in $(OSDEP)" \
		"continue the station's number (rtw_tx_key_first_pn()), $$o other writes of a dot11txpn"; exit 1; }

# The same places and the group key installs beside them, step by step: the
# same-key guard leaves before any packet number is touched, a pairwise
# install then continues the transmit number and starts the receive number,
# each once and apart (key_sites.awk). test_keys.c runs these steps in this
# order on the guard and the number rule themselves.
key-sites:
	@awk -f normalize.awk -f key_sites.awk $(OSDEP)/ioctl_cfg80211.c $(OSDEP)/ioctl_linux.c

# Leaving AP mode wipes the key table (stop_ap_mode()), and that has one
# place: the command thread, through the AP stop command. The join requests
# of the wireless extensions change no mode at all: the set-BSSID request
# once set the mode of the interface to the type of the BSS it found in the
# scan queue, and a scan entry never sets the mode of an interface. And an
# AP joins no BSS: the request refuses for an AP before the join request it
# makes, as the set-SSID request does. A mesh interface leaves its mode the
# same way (rtw_set_802_11_infrastructure_mode() calls stop_ap_mode() for
# both), so it is refused too. No host test compiles these handlers.
mode-sites:
	@awk '$(NORM) /^static int rtw_wx_set_wap\(/ { p = 1 } \
	     p && /check_fwstate\(pmlmepriv, WIFI_AP_STATE [|] WIFI_MESH_STATE\) == _TRUE/ { g = 1 } \
	     p && /rtw_set_802_11_infrastructure_mode\(/ { bad = 1 } \
	     p && /^\t+if \(rtw_set_802_11_bssid\(padapter, temp->sa_data\) == _FALSE\) \{$$/ { if (g) ok = 1; else bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(ok && !bad) }' $(OSDEP)/ioctl_linux.c || \
		{ echo "FAIL mode-sites: rtw_wx_set_wap() changes the mode of the interface, or asks for a join by one that is an AP or a mesh point"; exit 1; }

# Helpers of the tested headers that the tests can only check alone: the
# module must call them where it matters. validate_recv_ctrl_frame() looks the
# sender of a control frame up by the address rtw_rx_ctrl_frame_peer() gives
# (without the bandwidth signaling bit), and by nothing else.
# rtw_rx_key_install() drops the fragments a station has queued when its
# pairwise key is replaced, and tells a replacement by the key state as it is
# before the hand-over changes it: fragments of two keys are never joined.
# The same step is where software decryption changes keys: the install takes
# the station's key and TKIP MIC key over into the RX key state behind the
# flush and before the walk is let in again, and the two software ciphers and
# the MIC check read them there and not in the station entry, where the key
# is written before the hand-over.
# The install that takes a station's session leaves no key in place for a
# call that brings none (nokey_sites.awk); that a unicast frame is decrypted
# and taken only while a key is in place is held by tools/rx-body-test.
# The joins shut the port of the new association and zero the key TX reads
# in one hold of tx_key_lock, the lock a frame's port and key are read
# under, through rtw_sta_pairwise_key_forget(), before the entry is marked
# as linked; a join that is neither WPS nor 802.1X opens the port there
# instead, under the same lock (nokey_sites.awk).
# rtw_cfg80211_sae_assoc_when_done() starts the association of an SAE join by
# rtw_sae_assoc_due() and by nothing else: a join that also waited for a
# PMKSA never associated with a supplicant that sets none.
# rtw_cfg80211_external_auth_status() takes a station's status only when it
# names the BSS being joined (rtw_sae_status_for_request()), and keeps that
# BSSID; rtw_cfg80211_sae_start_assoc() asks again on the command thread: the
# late status of a join that timed out does not associate the next one. That
# look and the stores are one step under security_key_mutex, the lock under
# which start_clnt_auth() forgets an earlier status for its own request.
# A status that is no success ends the join (rtw_sae_join_failed()), on the
# command thread and with that status as the result, instead of leaving it to
# the join timer.
# Those rules, the authentication timer (no retry while user space
# authenticates) and the authentication frames handed to user space go by
# whether this join asked for an external authentication (extauth_asked), not
# by the connect's auth type: a join of an SAE connect that has a PMKSA for
# the BSS authenticates with Open System itself. start_clnt_auth() decides it,
# with auth_alg for both paths, and stores it under security_key_mutex with
# the clearing of the earlier status, before the join is in its
# authentication stage.
# _issue_assocreq() puts the cached PMKID into its own copy of the RSN
# element, one with room for the longest element, and sends that copy: the
# elements of the join are read there and never written. The one put of the
# RSN element there (by rtw_set_ie() or rtw_mgnt_set_ie(), counted alike) is
# the room-tested rtw_mgnt_set_ie() of that copy.
# A station's pairwise key that is taken away ("none") leaves the hardware
# too: rtw_setstakey_cmd_session() makes a removal for a request that brought
# no key (no algorithm, no key bytes; made with the BSS's algorithm, the
# command would write the entry's key back), and set_stakey_hdl() clears for
# it the pairwise entry of the address alone (stakey_remove(): by its cipher,
# tools/key-cam-test), not the AP's group key under the same address.
# cfg80211_rtw_del_key() answers 0 for no key that stays in use: a pairwise key
# is taken away (a station's for the AP it is associated with, an AP's for a
# station that is there, both as a set-key of "none"), a key of a peer that is
# not there is not in use, and a group, management group or WEP key in place
# (rtw_shared_key_in_place()) is taken away (rtw_shared_key_delete()), in every
# state (a station that is not associated too, where nothing transmits until a
# join begins): out of
# the CAM by a set-key command that removes (rtw_shared_key_cam_remove_cmd(),
# setkey_hdl(); which entries go, ../key-cam-test runs), then out of the
# table with the RX walk held
# (rtw_rx_shared_key_remove(), rtw_shared_key_remove(): the flag a reader asks
# first, then the bytes; the replay state of a group key ID stays, so a key
# given again for it takes over only at its own set-key command, behind the
# removal). A command that was not made takes nothing away and is answered as
# an error. Only a key the interface itself encrypts
# with (rtw_shared_key_tx_in_use()) is refused instead. The WEP default key
# flag (bWepDefaultKeyIdxSet) is cleared once its key went, never for a refused
# request or a pairwise key's.
# Software decrypts a group-addressed frame, and checks its Michael MIC, only
# with a key ID that holds a group key (rtw_group_key_slot_ready()): the frame
# names the key ID, and an empty one holds zeroes. rtw_tkip_decrypt(),
# rtw_aes_decrypt() and recvframe_chkmic() ask it for the frame's key ID; none
# of them goes by "a group key is installed" alone.
# A group-addressed TKIP or CCMP frame and every WEP frame are encrypted in
# software with a key of the interface when the frame is sent, of the key ID or
# default key slot it was bound to (key_idx, wep_keyid), and a frame waits in a
# queue after it was bound. A WEP frame's slot is the transmit index, read once
# where the frame is bound (update_attrib_sec_info(), issue_auth()).
# xmitframe_swencrypt() asks rtw_tx_shared_key_there() before it encrypts and
# again behind an smp_rmb() after, and fails; its four callers fail the frame
# with it. Where the whole
# security state is zeroed (stop_ap_mode(), rtw_sec_state_reset()), "no group
# key" and the WEP lengths are stored first, then smp_wmb(), then the bytes.
# rtw_mgmt_xmitframe_coalesce() reads the mark that the peer's pairwise key is
# installed before it takes tx_key_lock: it reads it again under the lock,
# ahead of the copy of the key, and refuses the frame when the key is gone (a
# join or a removal zeroes the key under that lock with the mark cleared).
# rtw_mgmt_xmitframe_coalesce() signs a group-addressed robust management
# frame with the management group key with security_key_mutex held from the
# look at "installed" to the signature. Every write of that key's state (the
# installs of cfg80211 and the wireless extensions, AP and station side, the
# zeroing in stop_ap_mode(), a deleted key leaving the table) holds the same
# lock (bip_lock.awk): a frame is signed with one whole key and carries its
# key ID, never zeroes or half of a replaced key. An AP's current management
# group key is refused as a deletion (rtw_shared_key_tx_in_use()).
# rtw_rsne_set_pmkid() takes the place of the PMKID count from the element's
# capabilities, and an element that ends before them has none: the function
# leaves before it reads them. The tests have such elements, but without the
# guard the place is computed from a null pointer, which the sanitizer of one
# compiler reports and that of another does not; the length it then computes
# fails the buffer check by the address of the element alone.
# rtw_report_sec_ie() writes an element in hex into an event string of fixed
# size: it compares the string with that size before it allocates, and counts
# the bytes in a type that can reach the count.
# The RX walk (the walker bit of rx_urb_flags) is given up with
# clear_bit_unlock() at its three places, the holder's release, the NAPI
# poll and the tasklet: what was written during a walk or a hold is ordered
# before the next one sees the bit clear.
# A station's received count (the station dump) is taken where a frame
# leaves for the stack, beside the interface's own: at both
# rtw_rx_stack_add() of rtw_os_recv_indicate_pkt() and ahead of the two
# queues the poll delivers from, never where the MPDU arrives.
# The holder's release puts a full barrier between its clear of the hold bit
# and its look at the buffer queue (a completion queues, then has the bit
# read: without the barrier each side can miss the other's write), and the
# tasklet looks at the hold bit before every buffer it takes, so a holder
# waits for one aggregate and not for a queue that transfers keep filling.
# rtw_tdls_install_key() (CONFIG_TDLS) copies the peer's TPK-TK into the
# entry's pairwise key, under tx_key_lock, before rtw_rx_key_install() takes
# that key over for software decryption: never the zeroes of a new entry.
# An ad-hoc network that asks for keys the driver does not put in place (it
# has static WEP keys there and no others) is refused at the cfg80211 join,
# at the common join entries and at the set-key handlers (ibss_sites.awk).
# rtw_xmit_tdls_coalesce() (CONFIG_TDLS) draws no packet number: a TDLS frame
# goes out with the one update_tdls_attrib() drew under the station's
# tx_key_lock, for the station that function found, and not at all when it
# found none or bound nothing.
wiring: $(CORE)/rtw_recv.c $(CORE)/rtw_br_ext.c $(CORE)/rtw_debug.c $(CORE)/rtw_security.c $(CORE)/rtw_mlme.c $(CORE)/rtw_mlme_ext.c $(CORE)/rtw_xmit.c $(CORE)/rtw_sta_mgt.c $(CORE)/rtw_tdls.c $(CORE)/rtw_ieee80211.c $(CORE)/rtw_cmd.c $(CORE)/rtw_ap.c br_sites.awk nokey_sites.awk ibss_sites.awk grpmic_sites.awk bip_lock.awk $(CORE)/rtw_ioctl_set.c $(OSDEP)/ioctl_cfg80211.c $(OSDEP)/ioctl_linux.c
	@awk -f normalize.awk -f nokey_sites.awk $(CORE)/rtw_mlme.c $(CORE)/rtw_sta_mgt.c $(CORE)/rtw_recv.c
	@awk -f normalize.awk -f ibss_sites.awk $(OSDEP)/ioctl_cfg80211.c $(OSDEP)/ioctl_linux.c $(CORE)/rtw_ioctl_set.c
	@awk -f normalize.awk -f grpmic_sites.awk $(OSDEP)/ioctl_cfg80211.c $(OSDEP)/ioctl_linux.c $(CORE)/rtw_recv.c
	@awk '$(NORM) /^void rtw_tdls_install_key\(/ { p = 1 } \
	     p && /^\tspin_lock_bh\(&ptdls_sta->sta_xmitpriv\.tx_key_lock\);$$/ { l = 1 } \
	     p && /^\t_rtw_memcpy\(ptdls_sta->dot118021x_UncstKey\.skey, ptdls_sta->tpk\.tk, sizeof\(ptdls_sta->tpk\.tk\)\);$$/ { if (l == 1) c = 1 } \
	     p && /^\tspin_unlock_bh\(&ptdls_sta->sta_xmitpriv\.tx_key_lock\);$$/ { l = 2 } \
	     p && /rtw_rx_key_install\(padapter, &ptdls_sta->rx_key, _AES_, 0, _TRUE\);/ { if (c && l == 2) ok = 1; else bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(ok && !bad) }' $(CORE)/rtw_tdls.c || \
		{ echo "wiring: rtw_tdls_install_key() does not put the peer's TPK-TK into its entry's pairwise key, under tx_key_lock, before RX takes that key over"; exit 1; }
	@n=$$(grep -c 'clear_bit_unlock(RTW_RX_URB_WALKING, &precvpriv->rx_urb_flags);[[:space:]]*$$' $(OSDEP)/usb_ops_linux.c); \
	 b=$$(grep -c 'clear_bit(RTW_RX_URB_WALKING' $(OSDEP)/usb_ops_linux.c); \
	 [ "$$n" = 2 ] && [ "$$b" = 0 ] || \
		{ echo "wiring: the RX walk is given up $$n times with clear_bit_unlock() (2 expected: the holder's release, and usb_rx_walk_end() for the poll and the tasklet) and $$b times with a clear_bit() that orders nothing"; exit 1; }
	@awk '/^void rtw_os_recv_indicate_pkt\(/ { p = 1 } \
	     p && /sta_rx_delivered\(rframe->u\.hdr\.psta\);/ { n++; if (prev ~ /rtw_rx_stack_add\(precvpriv, 1, len\);/) a++; else if (!q) b++ } \
	     p && /rtw_rx_stack_add\(/ { s++ } \
	     p && /skb_queue_tail\(&precvpriv->rx_(poll_skbs|napi_skb_queue), pkt\);/ { q++ } \
	     p { prev = $$0 } \
	     p && /^}/ { exit } END { exit !(n == 3 && s == 2 && a == 2 && b == 1 && q == 2) }' $(OSDEP)/recv_linux.c || \
		{ echo "wiring: rtw_os_recv_indicate_pkt() does not count a frame for its station at each of its three ways out to the stack (beside both rtw_rx_stack_add(), and ahead of the two queues of the poll)"; exit 1; }
	@n=$$(grep -c 'sinfo->rx_packets = sta_rx_delivered_pkts(psta);' $(OSDEP)/ioctl_cfg80211.c); \
	 b=$$(grep -c 'sinfo->rx_packets = sta_rx_data_pkts' $(OSDEP)/ioctl_cfg80211.c); \
	 [ "$$n" = 1 ] && [ "$$b" = 0 ] || \
		{ echo "wiring: the station dump reports as received something else than the MSDUs handed to the stack (sta_rx_delivered_pkts())"; exit 1; }
	@awk '$(NORM) /^void rtw_sta_stats_reset\(/ { p = 1 } \
	     p && /^\t_rtw_memset\(&sta->sta_stats, 0, sizeof\(sta->sta_stats\)\);$$/ { m = 1 } \
	     p && m && /^\tatomic64_set\(&sta->sta_stats\.rx_delivered_pkts, 0\);$$/ { ok = 1 } \
	     p && /^}/ { exit } END { exit !ok }' $(HALCOM)/hal_com.c || \
		{ echo "wiring: rtw_sta_stats_reset() does not clear a station's received count with an atomic store after its memset (sta_rx_delivered() counts it without a lock)"; exit 1; }
	@awk '$(NORM) /^void usb_rx_walk_release\(/ { p = 1 } \
	     p && /^\tclear_bit\(RTW_RX_URB_HOLD, &precvpriv->rx_urb_flags\);$$/ { h = 1 } \
	     p && h && /^\tsmp_mb__after_atomic\(\);$$/ { m = 1 } \
	     p && /skb_queue_empty\(&precvpriv->rx_skb_queue\)/ { n++; if (m) ok = 1 } \
	     p && /^}/ { exit } END { exit !(ok && n == 1) }' $(OSDEP)/usb_ops_linux.c || \
		{ echo "wiring: usb_rx_walk_release() does not order its read of the buffer queue behind its clear of the hold bit (smp_mb__after_atomic())"; exit 1; }
	@awk '$(NORM) /^#define RTW_RX_URB_HOLD/ { d = 1 } d && /^void usb_read_port_complete\(.*\)$$/ { p = 1 } \
	     p && /skb_queue_tail\(&precvpriv->rx_skb_queue, precvbuf->pskb\);/ { q = 1 } \
	     p && /usb_rx_kick\(padapter\);/ { n++; if (q && prev ~ /^\t\t\tsmp_mb\(\);$$/) ok = 1 } \
	     p { prev = $$0 } \
	     p && /^}/ { exit } END { exit !(ok && n == 1) }' $(OSDEP)/usb_ops_linux.c || \
		{ echo "wiring: usb_read_port_complete() kicks the walk without a full barrier between the buffer it queued and the kick (smp_mb(), the pair of usb_rx_walk_release()'s)"; exit 1; }
	@awk '$(NORM) /^#define RTW_RX_URB_HOLD/ { d = 1 } d && /^void usb_recv_tasklet\(/ { p = 1 } \
	     p && /skb_dequeue\(&precvpriv->rx_skb_queue\)/ { n++; if (prev ~ /^\twhile \(!test_bit\(RTW_RX_URB_HOLD, &precvpriv->rx_urb_flags\)$$/) ok = 1 } \
	     p { prev = $$0 } \
	     p && /^}/ { exit } END { exit !(ok && n == 1) }' $(OSDEP)/usb_ops_linux.c || \
		{ echo "wiring: usb_recv_tasklet() takes a buffer off the queue without a look at the hold bit first: a holder waits for as long as transfers keep coming"; exit 1; }
	@n=$$(grep -c '^[[:space:]]*goes_on = usb_rx_xfer_done(precvpriv, purb);[[:space:]]*$$' $(OSDEP)/usb_ops_linux.c); \
	 c=$$(grep -c '^void usb_read_port_complete(struct urb \*purb, struct pt_regs \*regs)[[:space:]]*$$' $(OSDEP)/usb_ops_linux.c); \
	 w=$$(grep -c 'if (goes_on) {[[:space:]]*$$' $(OSDEP)/usb_ops_linux.c); \
	 g=$$(grep -c 'rtl8814a_rx_xfer_goes_on(&precvpriv->rx_urb_prev_full, purb->actual_length,' $(OSDEP)/usb_ops_linux.c); \
	 x=$$(grep -c 'rtl8814a_rx_xfer_cut(&precvpriv->rx_urb_prev_full, purb->actual_length,' $(OSDEP)/usb_ops_linux.c); \
	 [ "$$c" = 2 ] && [ "$$n" = 2 ] && [ "$$w" = 2 ] && [ "$$g" = 1 ] && [ "$$x" = 1 ] || \
		{ echo "wiring: $$n of $$c bulk-in completion handlers move the pipe's state with usb_rx_xfer_done() for every transfer, an errored one too ($$g rtl8814a_rx_xfer_goes_on(), $$x rtl8814a_rx_xfer_cut() in it), $$w leave the one it names unwalked"; exit 1; }
	@n=$$(grep -c 'ATOMIC_INC(&precvpriv->rx_urb_stats.after_full);' $(OSDEP)/usb_ops_linux.c); \
	 l=$$(grep -B1 'ATOMIC_INC(&precvpriv->rx_urb_stats.after_full);' $(OSDEP)/usb_ops_linux.c | \
		grep -c 'if (rtl8814a_rx_xfer_lost(goes_on, purb->actual_length))[[:space:]]*$$'); \
	 [ "$$n" = 1 ] && [ "$$l" = 1 ] || \
		{ echo "wiring: rx_urb_after_full is counted $$n times in the completion handlers, $$l of them by rtl8814a_rx_xfer_lost()"; exit 1; }
	@awk '$(NORM) /^u32 rtl8814au_hal_init\(/ { p = 1 } \
	      p && /^\tstatus = rtw_hal_power_on\(Adapter\);/ { c = 1 } \
	      p && c && /^\trtl8814a_rx_xfer_restart\(&GET_PRIMARY_ADAPTER\(Adapter\)->recvpriv.rx_urb_prev_full\);/ { ok = 1 } \
	      p && /^}/ { exit } END { exit !ok }' $(HAL)/usb_halinit.c || \
		{ echo "wiring: rtl8814au_hal_init() does not clear the bulk-in pipe's state (rtl8814a_rx_xfer_restart()) once the chip is powered on"; exit 1; }
	@n=$$(grep -c 'rtl8814a_rx_xfer_goes_on(&rx_selftest_prev_full, count, MAX_RECVBUF_SZ)' $(CORE)/rtw_debug.c); \
	 l=$$(grep -c 'if (rtl8814a_rx_xfer_lost(1, count))[[:space:]]*$$' $(CORE)/rtw_debug.c); \
	 [ "$$n" = 1 ] && [ "$$l" = 1 ] || \
		{ echo "wiring: the RX self-test does not treat its writes as the transfers of a pipe ($$n of 1 rtl8814a_rx_xfer_goes_on(), $$l of 1 rtl8814a_rx_xfer_lost())"; exit 1; }
	@awk '$(NORM) /^s32 rtw_xmit_tdls_coalesce\(/ { p = 1 } \
	     p && /_IV\(pattrib->iv,/ { bad = 1 } \
	     p && /rtw_get_stainfo\(|rtw_get_bcmc_stainfo\(/ { bad = 1 } \
	     p && /^\tpsta = pattrib->psta;$$/ { c = 1; next } \
	     p && c == 1 { c = /^\tif \(psta == NULL\) \{$$/ ? 2 : 0; next } \
	     p && c == 2 { c = /^\t\tres = _FAIL;$$/ ? 3 : 0; next } \
	     p && c == 3 { if (/^\t\tgoto exit;$$/) sta = 1; c = 0 } \
	     p && /_rtw_memcpy\(pframe, pattrib->iv, pattrib->iv_len\);/ { iv = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(sta && iv && !bad) }' $(CORE)/rtw_xmit.c && \
	 awk '$(NORM) /^s32 update_tdls_attrib\(/ { p = 1 } \
	     p && /^\tif \(res == _FAIL\)$$/ { c = 1; next } \
	     p && c == 1 { if (/^\t\tpattrib->psta = NULL;$$/) ok = 1; c = 0 } \
	     p && /^}/ { exit } \
	     END { exit !ok }' $(CORE)/rtw_xmit.c || \
		{ echo "wiring: rtw_xmit_tdls_coalesce() draws a packet number of its own, or builds a frame update_tdls_attrib() bound nothing for"; exit 1; }
	@awk '$(NORM) /^void rtw_tx_key_in_hw\(/ { p = 1 } \
	     p && /spin_lock_bh\(&stapriv->sta_hash_lock\);/ { h = 1 } \
	     p && /spin_lock\(&sx->tx_key_lock\);/ { if (h) k = 1 } \
	     p && /rtw_tx_key_cmd_takes\(sx->tx_key_gen, cmd_gen, has_session, rtw_sta_session_same\(sta->session, session\)\)/ { if (k) ok = 1 } \
	     p && /rtw_tx_key_cmd_current\(/ { bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(ok && !bad) }' $(CORE)/rtw_xmit.c || \
		{ echo "wiring: rtw_tx_key_in_hw() hands a command's key to the MAC without asking whether the entry is still the association the command was made for (rtw_tx_key_cmd_takes(), under sta_hash_lock)"; exit 1; }
	@awk '$(NORM) /^bool rtw_rx_key_install_sta\(/ { p = 1 } \
	     p && /rtw_sta_session_is_locked\(pstapriv, sta, session\)/ { n++ } \
	     p && /rtw_rx_defrag_flush\(adapter, sta\);/ { fl = 1 } \
	     p && /rtw_rx_key_set\(/ { if (n == 2 && fl) s = 1; else bad = 1 } \
	     p && /rtw_rx_key_sw_take\(key, sta\);/ { if (s) t = 1; else bad = 1 } \
	     p && /_exit_critical_bh\(&pstapriv->sta_hash_lock, &irqL\);/ { if (s && t) ok = 1 } \
	     p && /rtw_rx_walker_release\(adapter\);/ { if (!ok) bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(ok && !bad) }' $(CORE)/rtw_recv.c || \
		{ echo "wiring: rtw_rx_key_install_sta() does not write the replay state and take the software key over under the lock a session ends under, after looking at the session there, behind the flush and with the walk held"; exit 1; }
	@awk '$(NORM) /^bool rtw_sta_cipher_set\(/ { p = 1 } \
	     p && /_enter_critical_bh\(&pstapriv->sta_hash_lock, &irqL\);/ { h = 1 } \
	     p && /spin_lock\(&psta->sta_xmitpriv\.tx_key_lock\);/ { if (h) k = 1 } \
	     p && /ieee8021x_blocked/ { bad = 1 } \
	     p && /psta->dot118021XPrivacy = \*cipher;/ { if (k) b = 1; else bad = 1 } \
	     p && /spin_unlock\(&psta->sta_xmitpriv\.tx_key_lock\);/ { if (b) ok = 1; k = 0 } \
	     p && /^}/ { exit } \
	     END { exit !(ok && !bad) }' $(CORE)/rtw_sta_mgt.c || \
		{ echo "wiring: rtw_sta_cipher_set() sets a station's cipher outside tx_key_lock, the lock a frame's cipher and port are decided under, or touches the station's 802.1X port, which only the hand-over of a pairwise key opens"; exit 1; }
	@awk '$(NORM) /^bool rtw_sta_key_removed\(/ { p = 1 } \
	     p && /_enter_critical_bh\(&pstapriv->sta_hash_lock, &irqL\);/ { h = 1 } \
	     p && /there = rtw_sta_session_is_locked\(pstapriv, psta, session\);/ { if (h) s = 1; else bad = 1 } \
	     p && /_exit_critical_bh\(&pstapriv->sta_hash_lock, &irqL\);/ { if (s) x = 1; h = 0 } \
	     p && /return rtw_sta_key_removal_done\(made, there\);/ { if (x) ok = 1; else bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(ok && !bad) }' $(CORE)/rtw_sta_mgt.c || \
		{ echo "wiring: rtw_sta_key_removed() answers a removal without looking, under the lock a session ends under, whether the association of the lookup still stands (rtw_sta_key_removal_done())"; exit 1; }
	@awk '$(NORM) /^struct sta_info \*rtw_tx_key_handover_begin\(/ { p = 1 } \
	     p && /rtw_tx_key_lock_sta\(adapter, sta, addr, session\)/ { n++ } \
	     p && /spin_lock(_bh)?\(/ { bad = 1 } \
	     p && /^\t\treturn sta;$$/ { r++ } \
	     p && /^}/ { exit } \
	     END { exit !(n == 2 && r == 1 && !bad) }' $(CORE)/rtw_xmit.c && \
	 awk '$(NORM) /^static struct sta_info \*rtw_tx_key_lock_sta\(/ { p = 1 } \
	     p && /spin_lock_bh\(&stapriv->sta_hash_lock\);/ { h = NR } \
	     p && /rtw_sta_session_same\(sta->session, session\)/ { if (h) c = NR } \
	     p && /spin_lock\(&sta->sta_xmitpriv.tx_key_lock\);/ { if (c) ok = 1 } \
	     p && /^}/ { exit } \
	     END { exit !ok }' $(CORE)/rtw_xmit.c || \
		{ echo "wiring: rtw_tx_key_handover_begin() does not return its station from the look under sta_hash_lock that also takes tx_key_lock (rtw_tx_key_lock_sta())"; exit 1; }
	@awk -v want=3 -f br_sites.awk $(CORE)/rtw_br_ext.c
	@grep -q 'rtw_dhcp_request_udp_off((unsigned char \*)iph, skb_headlen(skb) - ETH_HLEN)' $(CORE)/rtw_br_ext.c && \
	 ! grep -q 'iph->ihl' $(CORE)/rtw_br_ext.c || \
		{ echo "wiring: dhcp_flag_bcast() does not find the UDP header through rtw_dhcp_request_udp_off(), or the client bridge still goes by iph->ihl itself"; exit 1; }
	@grep -q 'off = rtw_nd_lladdr_off(data, len);' $(CORE)/rtw_br_ext.c && ! grep -q 'scan_tlv' $(CORE)/rtw_br_ext.c || \
		{ echo "wiring: the client bridge does not find the link-layer address of a neighbor discovery message through rtw_nd_lladdr_off()"; exit 1; }
	@grep -q 'plen = rtw_ipv6_payload_len((unsigned char \*)iph, skb->len - ETH_HLEN);' $(CORE)/rtw_br_ext.c && \
	 ! grep -q 'iph->payload_len' $(CORE)/rtw_br_ext.c || \
		{ echo "wiring: the client bridge does not take the IPv6 payload length through rtw_ipv6_payload_len()"; exit 1; }
	@awk '$(NORM) /^sint validate_recv_ctrl_frame\(/ { p = 1 } \
	     p && /^\trtw_rx_ctrl_frame_peer\(pframe, peer\);/ { h = 1 } \
	     p && /rtw_get_stainfo\(/ { n++; if (!h || $$0 !~ /rtw_get_stainfo\(pstapriv, peer\);/) bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(n && !bad) }' $< || \
		{ echo "wiring: validate_recv_ctrl_frame() does not look the sender up through rtw_rx_ctrl_frame_peer()"; exit 1; }
	@awk '$(NORM) /^void rtw_rx_key_install\(/ { p = 1 } \
	     p && /^\tif \(pairwise && key->installed\)$$/ { c = 1; next } \
	     p && c == 1 && /^\t\trtw_rx_defrag_flush\(adapter, container_of\(key, struct sta_info, rx_key\)\);$$/ { c = 2; next } \
	     p && /rtw_rx_key_set\(/ { if (c == 2) ok = 1; exit } \
	     END { exit !ok }' $< || \
		{ echo "wiring: rtw_rx_key_install() does not drop the queued fragments of a pairwise key that is replaced, before its state changes"; exit 1; }
	@awk '$(NORM) /^void rtw_rx_key_install\(/ { p = 1 } \
	     p && /^\trtw_rx_walker_hold\(adapter\);$$/ { c = 1; next } \
	     p && c == 1 && /^\t\trtw_rx_defrag_flush\(/ { c = 2; next } \
	     p && c == 2 && /^\tif \(pairwise\)$$/ { c = 3; next } \
	     p && c == 3 { c = /^\t\trtw_rx_key_sw_take\(key, container_of\(key, struct sta_info, rx_key\)\);$$/ ? 4 : 2; next } \
	     p && /^\trtw_rx_walker_release\(adapter\);$$/ { if (c == 4) ok = 1; exit } \
	     END { exit !ok }' $< && \
	 grep -q '^[[:space:]]*_rtw_memcpy(key->sw_key, sta->dot118021x_UncstKey.skey, sizeof(key->sw_key));[[:space:]]*$$' $< && \
	 grep -q '^[[:space:]]*_rtw_memcpy(key->sw_mic, sta->dot11tkiprxmickey.skey, sizeof(key->sw_mic));[[:space:]]*$$' $< || \
		{ echo "wiring: rtw_rx_key_install() does not take the pairwise key over for software decryption behind the flush, with the walk held"; exit 1; }
	@[ "$$(grep -c 'prwskey = &stainfo->rx_key.sw_key\[0\];' $(CORE)/rtw_security.c)" = 2 ] && \
	 ! grep -q 'prwskey = &stainfo->dot118021x_UncstKey' $(CORE)/rtw_security.c && \
	 grep -q 'mickey = &stainfo->rx_key.sw_mic\[0\];' $< && ! grep -q 'mickey = &stainfo->dot11tkiprxmickey' $< || \
		{ echo "wiring: software decryption or the MIC check reads the pairwise key in the station entry, not the one RX took over"; exit 1; }

	@awk '$(NORM) /^static void rtw_cfg80211_sae_assoc_when_done\(/ { p = 1 } \
	     p && /rtw_sae_assoc_due\(/ { h = 1 } \
	     p && /rtw_join_pmksa_get\(|rtw_sec_pmksa_cached\(/ { bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(h && !bad) }' $(OSDEP)/ioctl_cfg80211.c || \
		{ echo "wiring: rtw_cfg80211_sae_assoc_when_done() does not decide by rtw_sae_assoc_due() alone (an SAE join associates on the status of its external authentication, with or without a PMKSA)"; exit 1; }
	@awk '$(NORM) /^void rtw_cfg80211_external_auth_status\(/ { p = 1 } \
	     p && /psecuritypriv->extauth_status = params->status;/ { n++; if (c != 3) bad = 1 } \
	     p && /^\t\tfor_request = rtw_sae_status_for_request\(params->bssid, get_my_bssid\(&pmlmeinfo->network\)\);$$/ { c = 1; next } \
	     p && c == 1 { c = /^\t\tif \(for_request\) \{$$/ ? 2 : 0; next } \
	     p && c == 2 { c = /^\t\t\t_rtw_memcpy\(psecuritypriv->extauth_bssid, params->bssid, ETH_ALEN\);$$/ ? 3 : 0; next } \
	     p && /^\t\tif \(!for_request\) \{$$/ { r = 1; next } \
	     p && r == 1 && /^\t\t\treturn;$$/ { r = 2 } \
	     p && r == 1 && /^\t\t\}$$/ { r = 0 } \
	     p && /^}/ { exit } \
	     END { exit !(n == 1 && !bad && r == 2) }' $(OSDEP)/ioctl_cfg80211.c && \
	 awk '$(NORM) /^static void rtw_cfg80211_sae_start_assoc\(/ { p = 1 } \
	     p && /\|\| !rtw_sae_status_for_request\(padapter->securitypriv.extauth_bssid, get_my_bssid\(&pmlmeinfo->network\)\)\) \{$$/ { h = 1 } \
	     p && /start_clnt_assoc\(/ { if (h) ok = 1 } \
	     p && /^}/ { exit } \
	     END { exit !ok }' $(OSDEP)/ioctl_cfg80211.c && \
	 awk '$(NORM) /^void start_clnt_auth\(/ { p = 1 } \
	     p && /^\t\t_rtw_memset\(padapter->securitypriv.extauth_bssid, 0, ETH_ALEN\);$$/ { h = 1 } \
	     p && /rtw_cfg80211_external_auth_request\(padapter, NULL\);/ { if (h) ok = 1 } \
	     p && /^}/ { exit } \
	     END { exit !ok }' $(CORE)/rtw_mlme_ext.c || \
		{ echo "wiring: the status of an SAE external authentication moves the join without being matched to the BSS being joined, where it arrives or on the command thread, or a new request leaves an earlier status standing"; exit 1; }
	@awk '$(NORM) /^void rtw_cfg80211_external_auth_status\(/ { p = 1 } \
	     p && /^\t\t_enter_critical_bh\(&padapter->security_key_mutex, &irqL\);$$/ { c = 1; next } \
	     p && c == 1 { c = /^\t\tfor_request = rtw_sae_status_for_request\(/ ? 2 : 0; next } \
	     p && c == 2 { c = /^\t\tif \(for_request\) \{$$/ ? 3 : 0; next } \
	     p && c == 3 { c = /^\t\t\t_rtw_memcpy\(psecuritypriv->extauth_bssid, / ? 4 : 0; next } \
	     p && c == 4 { c = /^\t\t\tpsecuritypriv->extauth_status = params->status;$$/ ? 5 : 0; next } \
	     p && c == 5 { c = /^\t\t\}$$/ ? 6 : 0; next } \
	     p && c == 6 { if (/^\t\t_exit_critical_bh\(&padapter->security_key_mutex, &irqL\);$$/) ok = 1; c = 0 } \
	     p && /^}/ { exit } \
	     END { exit !ok }' $(OSDEP)/ioctl_cfg80211.c && \
	 awk '$(NORM) /^void start_clnt_auth\(/ { p = 1 } \
	     p && /extauth_status = / { n++ } \
	     p && /^\t\t_enter_critical_bh\(&padapter->security_key_mutex, &irqL\);$$/ { c = 1; next } \
	     p && c == 1 { c = /^\t\tpadapter->securitypriv\.extauth_status = WLAN_STATUS_UNSPECIFIED_FAILURE;$$/ ? 2 : 0; next } \
	     p && c == 2 { c = /^\t\t_rtw_memset\(padapter->securitypriv\.extauth_bssid, 0, ETH_ALEN\);$$/ ? 3 : 0; next } \
	     p && c == 3 { c = /^\t\tpadapter->securitypriv\.extauth_asked = extauth;$$/ ? 4 : 0; next } \
	     p && c == 4 { if (/^\t\t_exit_critical_bh\(&padapter->security_key_mutex, &irqL\);$$/) ok = 1; c = 0 } \
	     p && /^}/ { exit } \
	     END { exit !(ok && n == 1) }' $(CORE)/rtw_mlme_ext.c || \
		{ echo "wiring: the look at the BSS of an SAE status and its stores, or the clearing a new request does, are not one step under security_key_mutex: a status found to be for one join can be stored behind the next request's clearing"; exit 1; }
	@awk '$(NORM) /^void rtw_cfg80211_external_auth_status\(/ { p = 1 } \
	     p && /psecuritypriv->extauth_status = params->status;/ { s = 1 } \
	     p && /^\t\trtw_cfg80211_sae_fail_when_done\(padapter, params->status\);$$/ { if (s) ok = 1 } \
	     p && /^}/ { exit } \
	     END { exit !ok }' $(OSDEP)/ioctl_cfg80211.c && \
	 awk '$(NORM) /^static void rtw_cfg80211_sae_fail_when_done\(/ { p = 1 } \
	     p && /if \(!rtw_sae_join_failed\(/ { h = 1 } \
	     p && /rtw_run_in_thread_cmd\(padapter, rtw_cfg80211_sae_end_join, padapter\)/ { if (h) ok = 1 } \
	     p && /^}/ { exit } \
	     END { exit !ok }' $(OSDEP)/ioctl_cfg80211.c && \
	 awk '$(NORM) /^static void rtw_cfg80211_sae_end_join\(/ { p = 1 } \
	     p && /^\t(if \(|\t\|\| )!rtw_sae_join_failed\(/ { h = 1 } \
	     p && /\|\| !rtw_sae_status_for_request\(psecuritypriv->extauth_bssid, get_my_bssid\(&pmlmeinfo->network\)\)\)$$/ { if (h) h = 2 } \
	     p && /^\tif \(report_join_res\(padapter, -1, status\) != _FAIL\)$$/ { if (h == 2) c = 1; next } \
	     p && c == 1 { ok = /^\t\tpmlmeinfo->state = WIFI_FW_NULL_STATE;$$/; c = 2 } \
	     p && /^}/ { exit } \
	     END { exit !ok }' $(OSDEP)/ioctl_cfg80211.c || \
		{ echo "wiring: a failure status of an SAE external authentication does not end the join by rtw_sae_join_failed(), on the command thread, for the BSS it was reported for"; exit 1; }
	@awk '$(NORM) /^void start_clnt_auth\(/ { p = 1 } \
	     p && /^\t\textauth = sae && !rtw_join_pmksa_get\(padapter, get_my_bssid\(&pmlmeinfo->network\), NULL\);$$/ { x = 1 } \
	     p && x && /^\t\t\tpadapter->securitypriv\.auth_alg = extauth \? WLAN_AUTH_SAE : WLAN_AUTH_OPEN;$$/ { g = 1 } \
	     p && /^\t\t_enter_critical_bh\(&padapter->security_key_mutex, &irqL\);$$/ { h = 1 } \
	     p && /^\t\t_exit_critical_bh\(&padapter->security_key_mutex, &irqL\);$$/ { h = 0 } \
	     p && /extauth_asked = / { n++; if (h && x && !s && $$0 ~ /^\t\tpadapter->securitypriv\.extauth_asked = extauth;$$/) a = 1 } \
	     p && /pmlmeinfo->state \|= WIFI_FW_AUTH_STATE;/ { s = 1 } \
	     p && /^\tif \(extauth\) \{$$/ { e = 1 } \
	     p && /rtw_cfg80211_external_auth_request\(padapter, NULL\);/ { r = e } \
	     p && /^}/ { exit } \
	     END { exit !(x && g && a && n == 1 && s && r) }' $(CORE)/rtw_mlme_ext.c || f=1; \
	 for fn in rtw_cfg80211_sae_start_assoc rtw_cfg80211_sae_assoc_when_done rtw_cfg80211_sae_end_join rtw_cfg80211_sae_fail_when_done; do \
		awk -v fn="$$fn" '$(NORM) index($$0, "static void " fn "(") == 1 { p = 1 } \
		     p && /rtw_sec_chk_auth_type\(/ { bad = 1 } \
		     p && /(\(|, |!)(padapter->securitypriv\.|psecuritypriv->)extauth_asked/ { ok = 1 } \
		     p && /^}/ { exit } \
		     END { exit !(ok && !bad) }' $(OSDEP)/ioctl_cfg80211.c || f=1; \
	 done; \
	 [ -z "$$f" ] && \
	 awk '$(NORM) /^void link_timer_hdl\(/ { p = 1 } \
	     p && /rtw_sec_chk_auth_type\(/ { bad = 1 } \
	     p && /^\t\tif \(padapter->securitypriv\.extauth_asked\)$$/ { ok = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(ok && !bad) }' $(CORE)/rtw_mlme_ext.c && \
	 awk '$(NORM) /^unsigned int OnAuthClient\(/ { p = 1 } \
	     p && /rtw_sec_chk_auth_type\(|rtw_join_pmksa_get\(/ { bad = 1 } \
	     p && /^\t\tif \(padapter->securitypriv\.extauth_asked\) \{$$/ { ok = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(ok && !bad) }' $(CORE)/rtw_mlme_ext.c || \
		{ echo "wiring: the SAE status rules, the authentication timer or the received authentication frames go by the connect's auth type, not by whether this join asked for an external authentication (extauth_asked, set by start_clnt_auth() under security_key_mutex with the status cleared, before the join is in its authentication stage, with auth_alg for both paths)"; exit 1; }
	@awk '$(NORM) /^void _issue_assocreq\(/ { p = 1 } \
	     p && /u8 rsne_buf\[2 \+ 255\];/ { b = 1 } \
	     p && /rtw_rsn_sync_pmkid\(/ { n++; \
	          if (index($$0, "rtw_rsn_sync_pmkid(padapter, rsne_buf, pIE->Length + 2, sizeof(rsne_buf), cached ? pmkid : NULL)")) c = 1 } \
	     p && /rtw_(mgnt_)?set_ie\((padapter, )?pframe, (end, )?EID_WPA2, / { m++; \
	          if (index($$0, "rtw_mgnt_set_ie(padapter, pframe, end, EID_WPA2, rsne[1], rsne + 2, ")) s = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(b && n == 1 && c && m == 1 && s) }' $(CORE)/rtw_mlme_ext.c || \
		{ echo "wiring: _issue_assocreq() does not put the cached PMKID into its own copy of the RSN element (room for the longest element) and send that copy"; exit 1; }
	@awk '$(NORM) /^u8 rtw_setstakey_cmd_session\(/ { p = 1 } \
	     p && /^\t\tif \(!keyed\) \{$$/ { c = 1; next } \
	     p && c == 1 { c = /^\t\t\tpsetstakey_para->algorithm = _NO_PRIVACY_;$$/ ? 2 : 0; next } \
	     p && c == 2 { c = /^\t\t\tpsetstakey_para->pairwise_only = 1;$$/ ? 3 : 0; next } \
	     p && c == 3 { if (/^\t\t\} else \{$$/) ok = e = 1; c = 0; next } \
	     p && e && /^\t\t\}$$/ { e = 0 } \
	     p && /psetstakey_para->algorithm = / { if (!e) bad = 1 } \
	     p && /_rtw_memcpy\(&psetstakey_para->key,/ { if (e) k = 1; else bad = 1 } \
	     p && /(^|[^A-Za-z0-9_>.])keyed[ \t]*=[^=]/ { bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(ok && k && !bad) }' $(CORE)/rtw_cmd.c || \
		{ echo "wiring: rtw_setstakey_cmd_session() does not make a removal (no algorithm, no key bytes, the pairwise entry alone) for a request that brought no key"; exit 1; }
	@awk '$(NORM) /^static void stakey_remove\(/ { p = 1 } \
	     p && index($$0, "rtw_camid_search_cipher(padapter, pparm->addr, -1, 0, _FALSE) :") { a++ } \
	     p && index($$0, "rtw_camid_search(padapter, pparm->addr, -1, -1)) >= 0) {") { b++ } \
	     p && /^}/ { p = 0 } \
	     /^u8 set_stakey_hdl\(/ { q = 1 } \
	     q && /^\t\tstakey_remove\(padapter, pparm\);$$/ { n++ } \
	     q && /^}/ { exit } \
	     END { exit !(a == 1 && b == 1 && n == 1) }' $(CORE)/rtw_mlme_ext.c || \
		{ echo "wiring: set_stakey_hdl() does not clear the pairwise entry alone for a removal that says so, and every entry under the address for one that does not"; exit 1; }
	@awk '$(NORM) /^static int cfg80211_rtw_del_key\(/ { p = 1 } \
	     p && /^\tif \(pairwise && mac_addr && !is_broadcast_ether_addr\(mac_addr\)\) \{$$/ { c = 1; next } \
	     p && c == 1 { c = /^\t\tif \(sta_mode && _rtw_memcmp\(mac_addr, get_bssid\(pmlmepriv\), ETH_ALEN\) != _TRUE\)$$/ ? 2 : 0; next } \
	     p && c == 2 { c = /^\t\t\treturn 0;$$/ ? 3 : 0; next } \
	     p && c == 3 { c = /^\t\tif \(ap_mode && !rtw_get_stainfo\(&padapter->stapriv, \(void \*\)mac_addr\)\)$$/ ? 4 : 0; next } \
	     p && c == 4 { c = /^\t\t\treturn 0;$$/ ? 5 : 0; next } \
	     p && c == 5 && index($$0, "strscpy((char *)param->u.crypt.alg, \"none\", sizeof(param->u.crypt.alg));") { a = 1 } \
	     p && c == 5 && /^\t\tparam->u\.crypt\.set_tx = 1;$$/ { t = 1 } \
	     p && c == 5 && /^\t\t\tret = rtw_cfg80211_set_encryption\(ndev, param\);$$/ { if (a && t) s = 1 } \
	     p && c == 5 && /^\t\t\tret = rtw_cfg80211_ap_del_pairwise\(ndev, param\);$$/ { if (a && t) ap = 1 } \
	     p && c == 5 && /^\t\treturn ret;$$/ { if (s && ap) c = 6; next } \
	     p && ok && /^#else/ { e = 1 } \
	     p && !e && /bWepDefaultKeyIdxSet = 0;/ && c != 9 { bad = 1 } \
	     p && c == 6 && /^\tret = rtw_shared_key_delete\(padapter, key_index, ap_mode,$$/ { c = 7; next } \
	     p && c == 7 { c = /^\t\t\t\t    ap_mode \|\| check_fwstate\(pmlmepriv, _FW_LINKED \| _FW_UNDER_LINKING\) == _TRUE\);$$/ ? 8 : 0; next } \
	     p && c == 8 && /^\t\/\*/ { next } \
	     p && c == 8 { c = /^\tif \(ret == 0 && key_index == psecuritypriv->dot11PrivacyKeyIndex\)$$/ ? 9 : 0; next } \
	     p && c == 9 { c = /^\t\tpsecuritypriv->bWepDefaultKeyIdxSet = 0;$$/ ? 10 : 0; next } \
	     p && c == 10 { if (/^\treturn ret;$$/) ok = 1; c = 0 } \
	     p && /^}/ { exit } \
	     END { exit !(ok && !bad) }' $(OSDEP)/ioctl_cfg80211.c && \
	 awk '$(NORM) /^int rtw_shared_key_delete\(/ { p = 1 } \
	     p && /^\tif \(!rtw_shared_key_in_place\(sec, idx\)\)$$/ { if (!n) n = 1 } \
	     p && /^\tif \(live && rtw_shared_key_tx_in_use\(sec, idx, ap\)\)$$/ { if (n == 1) n = 2 } \
	     p && /^\t\treturn -EOPNOTSUPP;$$/ { if (n == 2) n = 3 } \
	     p && /^\tif \(idx < WEP_KEYS && rtw_shared_key_cam_remove_cmd\(adapter, idx, grp_alg, wep\) != _SUCCESS\)$$/ { if (n == 3) n = 4 } \
	     p && /^\t\treturn -EAGAIN;$$/ { if (n == 4) n = 5 } \
	     p && /^\trtw_rx_shared_key_remove\(adapter, idx\);$$/ { if (n == 5) n = 6 } \
	     p && /^}/ { exit } \
	     END { exit !(n == 6) }' $(CORE)/rtw_mlme.c && \
	 awk '$(NORM) /^static int rtw_cfg80211_ap_del_pairwise\(/ { p = 1 } \
	     p && /^\treturn rtw_cfg80211_ap_set_encryption\(ndev, param\);$$/ { ok = 1 } \
	     p && /^}/ { exit } \
	     END { exit !ok }' $(OSDEP)/ioctl_cfg80211.c || \
		{ echo "wiring: cfg80211_rtw_del_key() answers 0 for a key that stays in use: a pairwise key is taken away (the station's for its AP, the AP's for a station that is there, a set-key of none), and a group, management group or WEP key in place is taken away by rtw_shared_key_delete() (CAM command, then table; -EAGAIN with nothing taken when the command was not made) unless the interface encrypts with it (-EOPNOTSUPP), in every state (live while linked or joining), and the WEP default key flag goes only with its key"; exit 1; }
	@awk '$(NORM) /^void rtw_rx_shared_key_remove\(/ { p = 1 } \
	     p && /^\trtw_rx_walker_hold\(adapter\);$$/ { if (!n) n = 1 } \
	     p && /^\trtw_shared_key_remove\(sec, idx\);$$/ { if (n == 1) n = 2 } \
	     p && /^\trtw_rx_walker_release\(adapter\);$$/ { if (n == 2) n = 3 } \
	     p && !/^[ \t]*(\/\*|\*)/ && /grp_rx_key|rtw_rx_key_set\(|rtw_rx_pn_reset\(/ { bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(n == 3 && !bad) }' $(CORE)/rtw_recv.c && \
	 awk '$(NORM) /^void rtw_shared_key_remove\(/ { p = 1 } \
	     p && /^\t\t\tsec->dot11DefKeylen\[idx\] = 0;$$/ { if (!w) w = 1 } \
	     p && index($$0, "_rtw_memset(&sec->dot11DefKey[idx], 0, sizeof(sec->dot11DefKey[idx]));") { if (w == 1) w = 2 } \
	     p && /^\t\t\t\tsec->binstallGrpkey = _FALSE;$$/ { if (!g) g = 1 } \
	     p && index($$0, "_rtw_memset(&sec->dot118021XGrpKey[idx], 0, sizeof(sec->dot118021XGrpKey[idx]));") { if (g == 1) g = 2 } \
	     p && /^\t\t\tsec->binstallBIPkey = _FALSE;$$/ { if (!b) b = 1 } \
	     p && index($$0, "_rtw_memset(&sec->dot11wBIPKey[idx], 0, sizeof(sec->dot11wBIPKey[idx]));") { if (b == 1) b = 2 } \
	     p && /^}/ { exit } \
	     END { exit !(w == 2 && g == 2 && b == 2) }' $(CORE)/rtw_security.c && \
	 awk '$(NORM) /^sint rtw_shared_key_cam_remove_cmd\(/ { p = 1 } \
	     p && /^\tpsetkeyparm->remove = 1;$$/ { r = 1 } \
	     p && /^\tpcmd->cmdcode = _SetKey_CMD_;$$/ { k = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(r && k) }' $(CORE)/rtw_mlme.c && \
	 awk '$(NORM) /^u8 setkey_hdl\(/ { p = 1 } \
	     p && /^\tif \(pparm->keyid > 3\)$$/ { c = 1 } \
	     p && c == 1 && /^\tif \(pparm->remove\) \{$$/ { c = 2; next } \
	     p && c == 2 { c = /^\t\tsetkey_remove\(padapter, pparm\);$$/ ? 3 : 0; next } \
	     p && c == 3 { if (/^\t\treturn H2C_SUCCESS;$$/) ok = 1; c = 0 } \
	     p && !ok && index($$0, "rtw_rx_key_switch_begin(") { exit } \
	     p && /^}/ { exit } \
	     END { exit !ok }' $(CORE)/rtw_mlme_ext.c || \
		{ echo "wiring: a group, management group or WEP key that is deleted is taken away with the RX walk held, the flag a reader asks before the bytes; the replay state of a group key ID stays (a key given again is a replacement); its command removes (setkey_parm.remove), and setkey_hdl() hands it to setkey_remove() (../key-cam-test runs that)"; exit 1; }
	@awk -v fn=rtw_cfg80211_ap_set_encryption -v lock='padapter->security_key_mutex' -f normalize.awk -f bip_lock.awk $(OSDEP)/ioctl_cfg80211.c && \
	 awk -v fn=rtw_cfg80211_set_encryption -v lock='padapter->security_key_mutex' -f normalize.awk -f bip_lock.awk $(OSDEP)/ioctl_cfg80211.c && \
	 awk -v fn=rtw_set_encryption -v lock='padapter->security_key_mutex' -f normalize.awk -f bip_lock.awk $(OSDEP)/ioctl_linux.c && \
	 awk -v fn=wpa_set_encryption -v lock='padapter->security_key_mutex' -f normalize.awk -f bip_lock.awk $(OSDEP)/ioctl_linux.c && \
	 awk -v fn=stop_ap_mode -v lock='padapter->security_key_mutex' -v extra='rtw_zero_keep(&padapter->securitypriv, ' -f normalize.awk -f bip_lock.awk $(CORE)/rtw_ap.c && \
	 awk -v fn=rtw_rx_shared_key_remove -v lock='adapter->security_key_mutex' -v extra='rtw_shared_key_remove(sec, idx);' -f normalize.awk -f bip_lock.awk $(CORE)/rtw_recv.c || \
		{ echo "wiring: a write of the management group key's state (key, key ID, packet number, installed, the same-key mark) is made without security_key_mutex, under which rtw_mgmt_xmitframe_coalesce() signs with it"; exit 1; }
	@awk '$(NORM) /^static s32 xmitframe_swencrypt\(/ { p = 1 } \
	     p && /^\t\tif \(!rtw_tx_shared_key_there\(psecuritypriv, pattrib->encrypt, group, keyid\)\)$$/ { a++ } \
	     p && /^\t\tif \(group && \(pattrib->encrypt == _TKIP_ \|\| pattrib->encrypt == _AES_\)\)$$/ { if (a == 1) c = 1; next } \
	     p && c == 1 { c = index($$0, "_rtw_memcpy(pattrib->dot118021x_UncstKey.skey, psecuritypriv->dot118021XGrpKey[pattrib->key_idx].skey, 16);") ? 2 : 0; next } \
	     p && /^\t\tswitch \(pattrib->encrypt\) \{$$/ { if (c == 2) sw = 1 } \
	     p && /^}/ { exit } \
	     END { exit !sw }' $(CORE)/rtw_xmit.c && \
	 awk '$(NORM) /^u32\trtw_tkip_encrypt\(/ { p = 1; n++ } /^u32\trtw_aes_encrypt\(/ { p = 1; n++ } \
	     p && !/^[ \t]*(\/\*|\*)/ && index($$0, "dot118021XGrpKey") { bad = 1 } \
	     p && /^\t\t\tprwskey = pattrib->dot118021x_UncstKey\.skey;$$/ { k++ } \
	     p && /^}/ { p = 0 } \
	     END { exit !(n == 2 && k == 2 && !bad) }' $(CORE)/rtw_security.c && \
	 awk '$(NORM) /^static s32 xmitframe_addmic\(/ { p = 1 } \
	     p && index($$0, "dot118021XGrpKeyid") && !/^[ \t]*(\/\*|\*)/ { bad = 1 } \
	     p && /^\t\t\tif \(bmcst\) \{$$/ { c = 1; next } \
	     p && c == 1 { c = /^\t\t\t\tif \(!rtw_tx_shared_key_there\(psecuritypriv, _TKIP_, true, pattrib->key_idx\)\)$$/ ? 2 : 0; next } \
	     p && c == 2 { c = /^\t\t\t\t\treturn _FAIL;$$/ ? 3 : 0; next } \
	     p && c == 3 { c = index($$0, "_rtw_memcpy(pattrib->dot11tkiptxmickey.skey, psecuritypriv->dot118021XGrptxmickey[pattrib->key_idx].skey, 16);") ? 4 : 0; next } \
	     p && c == 4 { c = /^\t\t\t\tsmp_rmb\(\);$$/ ? 5 : 0; next } \
	     p && c == 5 { c = /^\t\t\t\tif \(!rtw_tx_shared_key_there\(psecuritypriv, _TKIP_, true, pattrib->key_idx\)\)$$/ ? 6 : 0; next } \
	     p && c == 6 { c = /^\t\t\t\t\treturn _FAIL;$$/ ? 7 : 0; next } \
	     p && c == 7 { c = /^\t\t\t\}$$/ ? 8 : 0; next } \
	     p && c == 8 && /^\t\t\trtw_secmicsetkey\(&micdata, &pattrib->dot11tkiptxmickey\.skey\[0\]\);$$/ { ok = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(ok && !bad) }' $(CORE)/rtw_xmit.c && \
	 awk '$(NORM) /^enum rtw_mgmt_protect rtw_mgmt_xmitframe_coalesce\(/ { p = 1 } \
	     p && /^\t\tAES_IV\(pattrib->iv, \(\*pn\), kid\);$$/ { c = 1; next } \
	     p && c == 1 && /^\t\t\/\*/ { next } \
	     p && c == 1 { if (/^\t\tpattrib->key_idx = kid;$$/) ok = 1; c = 0 } \
	     p && /^}/ { exit } \
	     END { exit !ok }' $(CORE)/rtw_xmit.c && \
	 awk '$(NORM) /^void rtw_shared_key_remove\(/ { p = 1 } \
	     p && /^\t\t\tsec->dot11DefKeylen\[idx\] = 0;$$/ { w = 1 } \
	     p && /^\t\t\tsec->grp_key_in_place &= \(u8\)~BIT\(idx\);$$/ { g = 1 } \
	     p && /^\t\t\tsmp_wmb\(\);$$/ { if (w == 1) w = 2; if (g == 1) g = 2 } \
	     p && index($$0, "_rtw_memset(&sec->dot11DefKey[idx], ") { if (w == 2) w = 3; else bad = 1 } \
	     p && index($$0, "_rtw_memset(&sec->dot118021XGrpKey[idx], ") { if (g == 2) g = 3; else bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(w == 3 && g == 3 && !bad) }' $(CORE)/rtw_security.c || \
		{ echo "wiring: a group-addressed TKIP or CCMP frame is encrypted, and its Michael MIC made, with the group key of the key ID it was bound to (key_idx, what its IV names; a management frame sets it), copied once into the frame between a look and a look behind smp_rmb(); rtw_tkip_encrypt() and rtw_aes_encrypt() read the frame's copy only; rtw_shared_key_remove() clears a key ID's mark and length, then smp_wmb(), then the bytes"; exit 1; }
	@awk '$(NORM) /^static s32 update_attrib_sec_info\(/ { p = 1 } \
	     p && index($$0, "wep_keyid =") { n++ } \
	     p && /^\t\tif \(RTW_STA_AUTH_ALGO\(psecuritypriv, psta\) == dot11AuthAlgrthm_8021X\)$$/ { c = 1; next } \
	     p && c == 1 { c = /^\t\t\tpattrib->wep_keyid = \(u8\)psecuritypriv->dot11PrivacyKeyIndex;$$/ ? 2 : 0; next } \
	     p && c == 2 { c = /^\t\telse$$/ ? 3 : 0; next } \
	     p && c == 3 { c = /^\t\t\tpattrib->wep_keyid = pattrib->key_idx;$$/ ? 4 : 0; next } \
	     p && c == 4 && /^\t\tWEP_IV\(pattrib->iv, psta->dot11txpn, pattrib->key_idx\);$$/ { ok = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(ok && n == 2) }' $(CORE)/rtw_xmit.c && \
	 awk '$(NORM) /^static s32 xmitframe_swencrypt\(/ { p = 1 } \
	     p && /^\tu32 keyid = is_wep_enc\(pattrib->encrypt\) \? pattrib->wep_keyid : pattrib->key_idx;$$/ { ok++ } \
	     p && !/^[ \t]*(\/\*|\*)/ && index($$0, "dot11PrivacyKeyIndex") { bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(ok == 1 && !bad) }' $(CORE)/rtw_xmit.c && \
	 awk '$(NORM) /^void rtw_wep_encrypt\(/ { p = 1 } \
	     p && !/^[ \t]*(\/\*|\*)/ && index($$0, "dot11PrivacyKeyIndex") { bad = 1 } \
	     p && /^\t\tkeylength = psecuritypriv->dot11DefKeylen\[pattrib->wep_keyid\];$$/ { k = 1 } \
	     p && /^\t\t_rtw_memcpy\(&wepkey\[3\], &psecuritypriv->dot11DefKey\[pattrib->wep_keyid\]\.skey\[0\], keylength\);$$/ { if (k && !l) m = 1; else bad = 1 } \
	     p && /^\t\tfor \(curfragnum = 0; curfragnum < pattrib->nr_frags; curfragnum\+\+\) \{$$/ { l = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(k && m && !bad) }' $(CORE)/rtw_security.c && \
	 awk '$(NORM) /^void issue_auth\(/ { p = 1 } \
	     p && index($$0, "wep_keyid =") { n++ } \
	     p && index($$0, "key_index << 30") { bad = 1 } \
	     p && /^\t\t\tpattrib->wep_keyid = \(u8\)padapter->securitypriv\.dot11PrivacyKeyIndex;$$/ { c = 1; next } \
	     p && c == 1 { c = /^\t\t\tif \(!rtw_wep_keylen_ok\(padapter->securitypriv\.dot11DefKeylen\[pattrib->wep_keyid\]\)\) \{$$/ ? 2 : 0; next } \
	     p && c == 2 && index($$0, "val32 = ((pmlmeinfo->iv++) | ((u32)pattrib->wep_keyid << 30));") { c = 3 } \
	     p && c == 3 && /^\trtw_wep_encrypt\(padapter, \(u8 \*\)pmgntframe\);$$/ { c = 4 } \
	     p && /^}/ { exit } \
	     END { exit !(c == 4 && n == 1 && !bad) }' $(CORE)/rtw_mlme_ext.c || \
		{ echo "wiring: a WEP frame is encrypted with the default key slot it was bound to (wep_keyid: the transmit index read once by update_attrib_sec_info(), the key ID its IV names unless 802.1X, and by issue_auth(), whose check and IV take it too); xmitframe_swencrypt() looks at that slot; rtw_wep_encrypt() reads its length and bytes once, before the fragment loop"; exit 1; }
	@awk '$(NORM) /^static s32 xmitframe_swencrypt\(/ { p = 1 } \
	     p && /^\t\tif \(!rtw_tx_shared_key_there\(psecuritypriv, pattrib->encrypt, group, keyid\)\)$$/ { a++; w = 1; next } \
	     p && w { if (/^\t\t\treturn _FAIL;$$/) f++; w = 0 } \
	     p && /^\t\tswitch \(pattrib->encrypt\) \{$$/ { if (a == 1 && f == 1) sw = 1 } \
	     p && /^\t\tsmp_rmb\(\);$$/ { if (sw && a == 1) rb = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(a == 2 && f == 2 && sw && rb) }' $(CORE)/rtw_xmit.c && \
	 awk '$(NORM) /^[ \t]+xmitframe_swencrypt\(padapter, pxmitframe\);$$/ { bad = 1 } \
	     /^\tif \(xmitframe_swencrypt\(padapter, pxmitframe\) == _FAIL\) \{$$/ { d = 1; next } \
	     d == 1 { d = /^\t\tres = _FAIL;$$/ ? 2 : 0; next } \
	     d == 2 { if (/^\t\tgoto exit;$$/) nd++; d = 0; next } \
	     /^\tif \(xmitframe_swencrypt\(padapter, pxmitframe\) == _FAIL\)$$/ { m = 1; next } \
	     m == 1 { if (/^\t\tgoto xmitframe_coalesce_fail;$$/) nm++; m = 0 } \
	     END { exit !(nd == 3 && nm == 1 && !bad) }' $(CORE)/rtw_xmit.c && \
	 awk '$(NORM) /^void stop_ap_mode\(/ { p = 1 } \
	     p && /^\tpadapter->securitypriv\.binstallGrpkey = _FALSE;$$/ { if (!c) c = 1; next } \
	     p && c == 1 { c = /^\t_rtw_memset\(padapter->securitypriv\.dot11DefKeylen, 0, sizeof\(padapter->securitypriv\.dot11DefKeylen\)\);$$/ ? 2 : -1; next } \
	     p && c == 2 { c = /^\tsmp_wmb\(\);$$/ ? 3 : -1; next } \
	     p && index($$0, "rtw_zero_keep(&padapter->securitypriv, ") { if (c == 3) c = 4; else bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(c == 4 && !bad) }' $(CORE)/rtw_ap.c || \
		{ echo "wiring: xmitframe_swencrypt() asks rtw_tx_shared_key_there() before and after it encrypts and fails; its callers fail the frame; stop_ap_mode() stores no group key and no WEP length, then smp_wmb(), before it zeroes the security state"; exit 1; }
	@awk '$(NORM) /^static void rtw_sec_state_reset\(/ { p = 1 } \
	     p && /^\tsec->binstallGrpkey = _FALSE;$$/ { if (!c) c = 1; next } \
	     p && c == 1 { c = /^\t_rtw_memset\(sec->dot11DefKeylen, 0, sizeof\(sec->dot11DefKeylen\)\);$$/ ? 2 : -1; next } \
	     p && c == 2 { c = /^\tsmp_wmb\(\);$$/ ? 3 : -1; next } \
	     p && index($$0, "rtw_zero_keep(sec, ") { if (c != 3) bad = 1 } \
	     p && /^\t\tsec->dot11PrivacyAlgrthm = _NO_PRIVACY_;$$/ { if (c == 3) c = 4; else bad = 1 } \
	     p && c == 4 && index($$0, "_rtw_memset(sec->dot11DefKey, 0, sizeof(sec->dot11DefKey));") { c = 5 } \
	     p && /^}/ { exit } \
	     END { exit !(c == 5 && !bad) }' $(OSDEP)/mlme_linux.c || \
		{ echo "wiring: rtw_sec_state_reset() stores no group key and no WEP length, then smp_wmb(), before it zeroes anything, and leaves no WEP key of an association that ended without 802.1X"; exit 1; }
	@awk '$(NORM) /^u32 rtw_tkip_decrypt\(/ { p = 1 } /^u32\trtw_aes_decrypt\(/ { p = 2 } \
	     p && index($$0, "binstallGrpkey") { bad = 1 } \
	     p && index($$0, "!rtw_group_key_slot_ready(psecuritypriv, prxattrib->key_index)") { n[p]++ } \
	     p && /^}/ { p = 0 } \
	     END { exit !(n[1] == 1 && n[2] == 1 && !bad) }' $(CORE)/rtw_security.c && \
	 awk '$(NORM) /^sint recvframe_chkmic\(.*\)$$/ { p = 1 } \
	     p && index($$0, "binstallGrpkey") { bad = 1 } \
	     p && index($$0, "if (!rtw_group_key_slot_ready(psecuritypriv, prxattrib->key_index)) {") { n++ } \
	     p && /^}/ { p = 0 } \
	     END { exit !(n == 1 && !bad) }' $(CORE)/rtw_recv.c || \
		{ echo "wiring: rtw_tkip_decrypt(), rtw_aes_decrypt() and recvframe_chkmic() take a group-addressed frame only with a key ID that holds a group key (rtw_group_key_slot_ready() of the frame's key ID)"; exit 1; }
	@awk '$(NORM) /^enum rtw_mgmt_protect rtw_mgmt_xmitframe_coalesce\(/ { p = 1 } \
	     p && /^\t\t\tspin_lock_bh\(&pn_sta->sta_xmitpriv\.tx_key_lock\);$$/ { c = 1; next } \
	     p && c == 1 && /^\t\tif \(pn_uc && pn_sta->bpairwise_key_installed != _TRUE\) \{$$/ { c = 2; next } \
	     p && c == 2 { c = /^\t\t\tspin_unlock_bh\(&pn_sta->sta_xmitpriv\.tx_key_lock\);$$/ ? 3 : 0; next } \
	     p && c == 3 { c = /^\t\t\tgoto xmitframe_coalesce_fail;$$/ ? 4 : 0; next } \
	     p && /_rtw_memcpy\(pattrib->dot118021x_UncstKey\.skey, pn_sta->dot118021x_UncstKey\.skey, 16\);/ { if (c == 4) ok = 1; else bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(ok && !bad) }' $(CORE)/rtw_xmit.c || \
		{ echo "wiring: rtw_mgmt_xmitframe_coalesce() copies the peer's pairwise key under tx_key_lock without a second look, under that lock, at the mark that the key is installed, or does not refuse the frame when it is gone"; exit 1; }
	@awk '$(NORM) /^uint rtw_rsne_set_pmkid\(/ { p = 1 } \
	     p && /^\tif \(!info\.cap\)$$/ { c = 1; next } \
	     p && c == 1 { if (/^\t\treturn ie_len;$$/) g = 1; c = 0 } \
	     p && /info\.cap/ { n++; if (!g) bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(g && n && !bad) }' $(CORE)/rtw_ieee80211.c || \
		{ echo "wiring: rtw_rsne_set_pmkid() reads the capabilities of an element before it has left for one that ends before them"; exit 1; }
	@awk '$(NORM) /^void rtw_report_sec_ie\(/ { p = 1 } \
	     p && index($$0, "if (sizeof(head) + 2 * len + 1 > IW_CUSTOM_MAX)") { g = 1 } \
	     p && /rtw_zmalloc\(IW_CUSTOM_MAX\)/ { if (g) ok = 1 } \
	     p && /^\tu8[^;]*[ \t,*]i[,;]/ { bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(ok && !bad) }' $(OSDEP)/mlme_linux.c || \
		{ echo "wiring: rtw_report_sec_ie() does not compare the event string with IW_CUSTOM_MAX before it allocates, or counts the element's bytes in a u8"; exit 1; }

$(OUT): main.c $(SRCS) $(HDRS) ccmp_extract.h ccmp_vectors.h bip_extract.h michael_extract.h mic_hdr_extract.h bip_vectors.h mic_vectors.h getters_shim.h getters_extract.h wep_extract.h keys_shim.h keys_extract.h
	$(CC) $(CFLAGS) -o $@ main.c $(SRCS)

# The software CCMP code of the driver, cut out of its source file: the AES
# helpers with aes_cipher, and aes_decipher. What lies between them and around
# them needs the whole driver.
ccmp_extract.h: $(CORE)/rtw_security.c
	awk '/^#define MAX_MSG_SIZE/ { p = 1 } /^u32\trtw_aes_encrypt\(/ { p = 0 } \
	     /^static sint aes_decipher\(/ { p = 1 } /^u32\trtw_aes_decrypt\(/ { p = 0 } p' $< > $@
	@grep -q '^static sint aes_decipher' $@ && grep -q '^static sint aes_cipher' $@ || { echo "ccmp_extract.h: markers not found in $<"; rm -f $@; exit 1; }

# BIP verification of the driver: the AES tables and the AES-CMAC (OMAC1) up to
# omac1_aes_128(), and rtw_BIP_verify(), cut out of its source file.
bip_extract.h: $(CORE)/rtw_security.c
	awk '/^\/\* AES tables\*\// { p = 1 } /^#ifdef CONFIG_RTW_MESH_AEK/ { p = 0 } \
	     /^u32\trtw_BIP_verify\(/ { p = 1 } /^#endif \/\* CONFIG_IEEE80211W \*\// { p = 0 } p' $< > $@
	@grep -q '^int omac1_aes_128(' $@ && grep -q '^u32	rtw_BIP_verify(' $@ || { echo "bip_extract.h: markers not found in $<"; rm -f $@; exit 1; }

# What those take from include/rtw_security.h: ROL32/ROR32, struct mic_data,
# the AES tables' declarations and the AES helper macros (up to PUTU32).
mic_hdr_extract.h: $(PARSER_INC)/rtw_security.h
	awk '/^#define ROL32\(/ { p = 1 } /^#define WPA_GET_BE32/ { p = 0 } p' $< > $@
	@grep -q '^struct mic_data {' $@ && grep -q '^#define GETU32' $@ || { echo "mic_hdr_extract.h: markers not found in $<"; rm -f $@; exit 1; }

# TKIP Michael of the driver: from secmicgetuint32() to rtw_seccalctkipmic().
michael_extract.h: $(CORE)/rtw_security.c
	awk '/^static u32 secmicgetuint32\(/ { p = 1 } /^\/\* macros for extraction\/creation/ { p = 0 } p' $< > $@
	@grep -q '^void rtw_secgetmic(' $@ && grep -q '^void rtw_seccalctkipmic(' $@ || { echo "michael_extract.h: markers not found in $<"; rm -f $@; exit 1; }

# Software WEP of the driver: RC4, the CRC-32 and the ICV check, cut out of
# its source file (from the CRC-32 polynomial to rtw_wep_encrypt).
wep_extract.h: $(CORE)/rtw_security.c
	awk '/^#define CRC32_POLY/ { p = 1 } /^void rtw_wep_encrypt\(/ { p = 0 } p' $< > $@
	@grep -q '^static int wep_icv_ok' $@ && grep -q '^static void arcfour_init' $@ || { echo "wep_extract.h: markers not found in $<"; rm -f $@; exit 1; }

# The element and attribute getters of the driver, cut out of their source
# file whole, in source order, with the OUIs they search for; behind them the
# two parsers of the same file that take a width and an action code from a
# length somebody else chose, the WPA and RSN element parsers with the
# suite selectors they compare against, and the rewrite of an RSN element's
# PMKID list. The constants of getters_shim.h are checked
# against the headers that define them, and the field macros those two use
# are cut out of the driver's headers (GETTER_MACROS), not copied. The two
# stream-map functions of core/rtw_vht.c, the rule an operating mode
# notification is built on, are cut out of that file by the same walk.
GETTERS := rtw_get_ie rtw_get_ie_ex_n rtw_get_wpa_ie rtw_get_wpa2_ie rtw_get_wapi_ie_n \
	rtw_get_sec_ie_n rtw_vendor_ie_attrs rtw_get_vendor_ie rtw_get_attr_of_run rtw_get_vendor_attr \
	rtw_get_wps_ie_n rtw_get_wps_attr_n rtw_get_wps_attr_content_n rtw_get_p2p_merged_ies_len \
	rtw_p2p_merge_ies rtw_get_p2p_ie_n rtw_get_p2p_attr_n rtw_get_p2p_attr_content_n \
	rtw_get_p2p_attr_content_from_attrs_n rtw_get_p2p_dev_addr rtw_get_wfd_ie_n rtw_get_wfd_attr_n rtw_get_wfd_attr_content_n \
	rtw_ies_get_chbw rtw_action_frame_parse \
	rtw_get_wpa_cipher_suite rtw_get_wpa2_cipher_suite rtw_get_akm_suite_bitmap \
	rtw_parse_wpa_ie rtw_rsne_info_parse rtw_parse_wpa2_ie rtw_rsne_set_pmkid \
	rtw_bcn_sec_parse rtw_vht_mcsmap_to_nss rtw_vht_nss_to_mcsmap rtw_rsn_names_mgmt_group_cipher
GETTER_MACROS := BIT_LEN_MASK_8 LE_P1BYTE_TO_HOST_1BYTE LE_BITS_TO_1BYTE GET_HT_CAP_ELE_CHL_WIDTH \
	GET_HT_OP_ELE_PRI_CHL GET_HT_OP_ELE_2ND_CHL_OFFSET GET_HT_OP_ELE_STA_CHL_WIDTH \
	GET_VHT_OPERATION_ELE_CHL_WIDTH HAL_PRIME_CHNL_OFFSET_DONT_CARE HAL_PRIME_CHNL_OFFSET_LOWER \
	HAL_PRIME_CHNL_OFFSET_UPPER _DSSET_IE_ RTW_IEEE80211_FCTL_FTYPE RTW_IEEE80211_FCTL_STYPE \
	RTW_IEEE80211_FTYPE_MGMT RTW_IEEE80211_STYPE_ACTION \
	WPA_SELECTOR_LEN RSN_SELECTOR_LEN WPA_CIPHER_NONE WPA_CIPHER_WEP40 WPA_CIPHER_WEP104 WPA_CIPHER_TKIP \
	WPA_CIPHER_CCMP WLAN_AKM_TYPE_8021X WLAN_AKM_TYPE_PSK WLAN_AKM_TYPE_FT_8021X WLAN_AKM_TYPE_FT_PSK \
	WLAN_AKM_TYPE_8021X_SHA256 WLAN_AKM_TYPE_PSK_SHA256 WLAN_AKM_TYPE_TDLS WLAN_AKM_TYPE_SAE \
	WLAN_AKM_TYPE_FT_OVER_SAE WLAN_AKM_TYPE_8021X_SUITE_B WLAN_AKM_TYPE_8021X_SUITE_B_192 \
	WLAN_AKM_TYPE_FILS_SHA256 WLAN_AKM_TYPE_FILS_SHA384 WLAN_AKM_TYPE_FT_FILS_SHA256 \
	WLAN_AKM_TYPE_FT_FILS_SHA384 BIT_LEN_MASK_16 LE_P2BYTE_TO_HOST_2BYTE LE_BITS_TO_2BYTE \
	GET_RSN_CAP_MFP_OPTION MFP_NO MFP_INVALID MFP_OPTIONAL MFP_REQUIRED \
	P2P_ATTR_DEVICE_ID P2P_ATTR_DEVICE_INFO ETH_ALEN
GETTER_MACRO_HDRS := $(addprefix $(PARSER_INC)/,basic_types.h rtw_ht.h rtw_vht.h rtw_rf.h wifi.h ieee80211.h)
getters_extract.h: $(CORE)/rtw_ieee80211.c $(CORE)/rtw_vht.c getters_shim.h $(GETTER_MACRO_HDRS) $(PARSER_INC)/cmn_info/rtw_sta_info.h
	@grep -Eq '^#define[[:space:]]+_HT_EXTRA_INFO_IE_[[:space:]]+61([[:space:]]|$$)' $(PARSER_INC)/wifi.h && \
	 grep -Eq '^[[:space:]]*EID_OpModeNotification[[:space:]]*=[[:space:]]*199[[:space:]]*,' $(PARSER_INC)/wifi.h || \
		{ echo "rtw_rx_ie.h: the element IDs of rtw_bcn_ie_min_len() differ from wifi.h"; exit 1; }
	@for c in 'MAX_IE_SZ[[:space:]]+768 wlan_bssdef.h' '_WPA_IE_ID_[[:space:]]+0xdd rtw_security.h' \
	          '_WPA2_IE_ID_[[:space:]]+0x30 rtw_security.h' '_WAPI_IE_[[:space:]]+68 wifi.h' \
	          '_VENDOR_SPECIFIC_IE_[[:space:]]+221 wifi.h' '_TIMESTAMP_[[:space:]]+8 wifi.h' \
	          '_BEACON_ITERVAL_[[:space:]]+2 wifi.h' '_CAPABILITY_[[:space:]]+2 wifi.h' \
	          'WLAN_EID_VENDOR_SPECIFIC[[:space:]]+221 ieee80211.h' '_FAIL[[:space:]]+0 osdep_service.h' \
	          '_SUCCESS[[:space:]]+1 osdep_service.h' 'WLAN_EID_RSN[[:space:]]+48 ieee80211.h'; do \
		set -- $$c; grep -Eq "^#define[[:space:]]+$$1([[:space:]]|$$)" $(PARSER_INC)/$$2 || \
			{ echo "getters_shim.h: $$1 differs from $$2"; exit 1; }; done
	@for c in 'EID_HTCapability 45 wifi.h' 'EID_HTInfo 61 wifi.h' 'EID_VHTOperation 192 wifi.h' \
	          'SCA 1 ieee80211.h' 'SCB 3 ieee80211.h' 'RTW_WLAN_CATEGORY_P2P 0x7f ieee80211.h' \
	          'ACT_PUBLIC_LOCATION_TRACK 15 ieee80211.h' 'CHANNEL_WIDTH_20 0 cmn_info/rtw_sta_info.h' \
	          'CHANNEL_WIDTH_40 1 cmn_info/rtw_sta_info.h' 'CHANNEL_WIDTH_80 2 cmn_info/rtw_sta_info.h'; do \
		set -- $$c; grep -Eq "^[[:space:]]*$$1[[:space:]]*=[[:space:]]*$$2[[:space:]]*,"  $(PARSER_INC)/$$3 || \
			{ echo "getters_shim.h: $$1 differs from $$3"; exit 1; }; done
	@awk '/ACT_PUBLIC_LOCATION_TRACK = 15,/ { getline; ok = $$1 == "ACT_PUBLIC_MAX" } END { exit !ok }' \
		$(PARSER_INC)/ieee80211.h || { echo "getters_shim.h: ACT_PUBLIC_MAX is not 16 in ieee80211.h"; exit 1; }
	awk -v names="$(GETTER_MACROS)" 'BEGIN { n = split(names, a, " "); for (i = 1; i <= n; i++) want[a[i]] = 1 } \
	     c { print; c = /\\$$/; next } \
	     /^#define[ \t]/ { s = $$2; sub(/\(.*/, "", s); if ((s in want) && !(s in got)) { print; got[s] = 1; c = /\\$$/ } } \
	     END { for (k in want) if (!(k in got)) { print "getters_extract.h: macro " k " not found" > "/dev/stderr"; bad = 1 } \
	           exit bad }' $(GETTER_MACRO_HDRS) > $@ || { rm -f $@; exit 1; }
	awk '/^struct (rsne_info|rtw_bcn_sec) \{/ { p = 1 } p { print } p && /^\};/ { p = 0; ok++ } \
	     END { if (ok != 2) { print "getters_extract.h: struct rsne_info and struct rtw_bcn_sec not found once each" > "/dev/stderr"; exit 1 } }' \
		$(PARSER_INC)/ieee80211.h >> $@ || { rm -f $@; exit 1; }
	awk -v names="$(GETTERS)" 'BEGIN { n = split(names, a, " "); for (i = 1; i <= n; i++) want[a[i]] = 1 } \
	     /^static const u8 rtw_(wps|p2p|wfd)_oui\[4\]/ { print; next } \
	     /^u8 (RTW_WPA_OUI_TYPE|WPA_CIPHER_SUITE_[A-Z0-9]+|RSN_CIPHER_SUITE_[A-Z0-9]+|WLAN_AKM_[A-Z0-9_]+)\[\] = \{.*\};/ { print; next } \
	     !p && /^[a-z]/ && !/;[ \t]*$$/ { s = $$0; sub(/\(.*/, "", s); m = split(s, w, /[ *\t]+/); \
	                                     if (w[m] in want) { p = 1; got[w[m]] = 1 } } \
	     p { print } p && /^}/ { p = 0; print "" } \
	     END { for (k in want) if (!(k in got)) { print "getters_extract.h: " k " not found" > "/dev/stderr"; bad = 1 } \
	           exit bad }' $< $(CORE)/rtw_vht.c >> $@ || { rm -f $@; exit 1; }

# The set-key guard of the driver, cut out of its source files whole: the
# cipher a set-key call names, whether the key handed over is the one in
# place, and what a key that is taken away leaves in the station's entry.
# The constants of keys_shim.h are checked against the headers that define
# them.
KEYFNS := rtw_key_alg_cipher rtw_wep_key_len rtw_wep_key_copy rtw_key_len_covers rtw_key_idx_ok rtw_key_reinstall rtw_pairwise_key_reinstall rtw_group_key_reinstall \
	rtw_bip_key_reinstall rtw_pairwise_key_remove rtw_shared_key_in_place rtw_group_key_slot_ready rtw_shared_key_tx_in_use rtw_shared_key_remove rtw_tx_shared_key_there
keys_extract.h: $(PARSER_INC)/rtw_security.h $(CORE)/rtw_security.c keys_shim.h
	@for c in '_NO_PRIVACY_[[:space:]]+0x0 rtw_security.h' '_WEP40_[[:space:]]+0x1 rtw_security.h' \
	          '_TKIP_[[:space:]]+0x2 rtw_security.h' '_AES_[[:space:]]+0x4 rtw_security.h' \
	          '_WEP104_[[:space:]]+0x5 rtw_security.h' '_BIP_[[:space:]]+0x8 rtw_security.h' \
	          'BIP_MAX_KEYID[[:space:]]+5 ieee80211.h' 'WEP_KEYS[[:space:]]+4 ieee80211.h'; do \
		set -- $$c; grep -Eq "^#define[[:space:]]+$$1([[:space:]]|$$)" $(PARSER_INC)/$$2 || \
			{ echo "keys_shim.h: $$1 differs from $$2"; exit 1; }; done
	awk -v names="$(KEYFNS)" 'BEGIN { n = split(names, a, " "); for (i = 1; i <= n; i++) want[a[i]] = 1 } \
	     !p && /^[a-z]/ && !/;[ \t]*$$/ { s = $$0; sub(/\(.*/, "", s); m = split(s, w, /[ *\t]+/); \
	                                     if (w[m] in want) { p = 1; got[w[m]] = 1 } } \
	     p { print } p && /^}/ { p = 0; print "" } \
	     END { for (k in want) if (!(k in got)) { print "keys_extract.h: " k " not found" > "/dev/stderr"; bad = 1 } \
	           exit bad }' $(PARSER_INC)/rtw_security.h $(CORE)/rtw_security.c > $@ || { rm -f $@; exit 1; }

# Places no host test compiles that must go by a rule the tests check alone:
# the WEP key slot check, the shared key challenge answer, and where
# recv_linux.c counts what it hands to the stack (call_sites.awk).
.PHONY: call-sites
wiring: call-sites
call-sites: $(CORE)/rtw_security.c $(CORE)/rtw_mlme_ext.c $(OSDEP)/recv_linux.c call_sites.awk
	@awk -f normalize.awk -f call_sites.awk $(CORE)/rtw_security.c $(CORE)/rtw_mlme_ext.c $(OSDEP)/recv_linux.c

mutants:
	sh ./mutants.sh

rxparse_fuzz: fuzz.c $(SRCS) $(HDRS) ccmp_extract.h ccmp_vectors.h bip_extract.h michael_extract.h mic_hdr_extract.h bip_vectors.h mic_vectors.h getters_shim.h getters_extract.h wep_extract.h keys_shim.h keys_extract.h
	clang $(CFLAGS) -fsanitize=fuzzer -o $@ fuzz.c $(SRCS)

fuzz: rxparse_fuzz
	./rxparse_fuzz -max_len=4096 -max_total_time=$(FUZZ_SECS)

pcap: $(OUT)
	./$(OUT) 0 0 radiotap.pcap
	@n=$$(tshark -r radiotap.pcap 2>/dev/null | wc -l); \
	 m=$$(tshark -r radiotap.pcap -Y '_ws.malformed || _ws.expert.severity == "Error"' 2>/dev/null | wc -l); \
	 echo "tshark: $$n frames, $$m malformed"; [ "$$n" -gt 0 ] && [ "$$m" -eq 0 ]

# The builder over its whole input domain, under the same flags as the tests
# (so make check also runs it under the sanitizers on the inputs test_rtap.c
# leaves out).
$(RTAP_OUT): rtap_vectors.c rxparse_host.h $(PARSER_INC)/rtw_rx_radiotap.h $(PARSER_INC)/rtw_rx_quality.h
	$(CC) $(CFLAGS) -o $@ rtap_vectors.c

rtap-vectors: $(RTAP_OUT)
	@$(abspath $(RTAP_OUT))

corpus: $(OUT)
	rm -rf corpus && mkdir corpus
	./$(OUT) corpus corpus $(SEED)

vectors:
	python3 ccmp_vectors.py > ccmp_vectors.h.tmp && mv ccmp_vectors.h.tmp ccmp_vectors.h
	python3 bip_vectors.py > bip_vectors.h.tmp && mv bip_vectors.h.tmp bip_vectors.h

clean:
	rm -rf rxparse_test rxparse_fuzz rtap_vectors radiotap.pcap corpus ccmp_extract.h bip_extract.h michael_extract.h mic_hdr_extract.h getters_extract.h wep_extract.h keys_extract.h *.dSYM mutant.*

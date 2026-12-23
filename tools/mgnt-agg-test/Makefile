# SPDX-License-Identifier: GPL-2.0
#
# User-space tests of the layout of injected frames that share a bus transfer,
# of the bound on their backlog, and of the rules by which a transfer that
# collects frames is opened, kept and sent.
# They compile the header the module itself is built from (../../include), not
# a copy.
#
#   make check          the source checks (restart-sites, pend-sites, vif-stats), then fixed cases, ITERS random
#                       transfers and ITERS / 20 runs of the driver model, under ASan and UBSan
#   make mutants        proof that the tests can fail: every change mutants.sh
#                       makes to the header must fail the run, and every break restart-sites-neg.sh makes
#                       to a hold release in core/ must fail restart-sites
#
CC ?= cc
ITERS ?= 20000
SEED ?= 0
INC ?= ../../include
CORE ?= ../../core
OSDEP ?= ../../os_dep/linux
HAL ?= ../../hal/rtl8814a/usb
# a tab for the patterns of the source checks: grep takes "\t" for a tab on
# BSD and for a "t" on GNU
TAB := $(shell printf '\t')

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := mgnt_agg_test

.PHONY: check restart-sites pend-sites vif-stats mutants clean

check: restart-sites pend-sites vif-stats $(OUT)
	./$(OUT) $(ITERS) $(SEED)

# Source checks: where a hold on the data queues ends (rtw_xmit_ac_blocked(),
# pre_xmitframe()), the frames that queued behind it are started.
restart-sites: $(CORE)/rtw_cmd.c $(CORE)/rtw_mi.c $(CORE)/rtw_wlan_util.c
	@n=$$(cat $(CORE)/*.c | grep -c 'csa_ch = 0;'); \
	 awk '/^void rtw_csa_ch_clear\(/ { p = 1 } p && /csa_ch = 0;/ { c = 1 } \
	      p && c && /^\trtw_mi_os_xmit_schedule\(adapter\);/ { ok = 1 } p && /^}/ { exit } END { exit !ok }' $< && \
	 awk '/^void rtw_dfs_ch_switch_hdl\(/ { p = 1 } p && /csa_ch = 0;/ { c = 1 } \
	      p && c && /^\trtw_mi_os_xmit_schedule\(pri_adapter\);/ { ok = 1 } p && /^}/ { exit } END { exit !ok }' $< && \
	 awk '/^static u8 rtw_csa_hold_release\(/ { p = 1; next } p && /csa_ch = 0;/ { c++; s = 1; next } \
	      p && s == 1 { s = 0; if (/^\t\treturn 1;$$/) ok++; next } p && /^}/ { exit } \
	      END { exit !(c == 1 && ok == 1) }' $(CORE)/rtw_wlan_util.c && \
	 awk '/^static u8 rtw_csa_hold_release\(/ { next } /rtw_csa_hold_release\(/ { all++ } \
	      /^\tkick = rtw_csa_hold_release\(/ { calls++; k = 1; next } \
	      k == 1 && /^\t_exit_critical_bh\(/ { k = 2; next } \
	      k && /^\t+return/ { bad = 1 } \
	      k == 2 && /^\tif \(kick\)$$/ { k = 3; next } \
	      k == 3 { if (/^\t\trtw_mi_os_xmit_schedule\(padapter\);$$/) { kicked++; k = 0 } else bad = 1; next } \
	      k && /^}/ { bad = 1; k = 0 } \
	      END { exit !(calls >= 1 && all == calls && kicked == calls && !bad) }' $(CORE)/rtw_wlan_util.c && \
	 [ "$$n" = 3 ] || \
		{ echo "restart-sites: a pending channel switch is cleared ($$n writes of csa_ch = 0 in $(CORE), 3 wanted: rtw_csa_ch_clear(), rtw_dfs_ch_switch_hdl(), rtw_csa_hold_release() returning 1 to callers that start the queue after the lock) without starting the frames queued behind it"; exit 1; }
	@n=$$(cat $(CORE)/*.c | grep -c 'radar_detected = 0;'); \
	 awk '/^static void rtw_dfs_rd_clear_detected\(/ { p = 1 } p && /radar_detected = 0;/ { c = 1 } \
	      p && c && /^\trtw_mi_os_xmit_schedule\(adapter\);/ { ok = 1 } p && /^}/ { exit } END { exit !ok }' $< && \
	 [ "$$n" = 1 ] || \
		{ echo "restart-sites: the radar flag is cleared ($$n writes of radar_detected = 0 in $(CORE), 1 wanted) without starting the frames queued behind it"; exit 1; }
	@awk '/^inline void rtw_mi_update_iface_status\(/ { p = 1 } \
	      p && /^\t_enter_critical\(&dvobj->iface_state_lock, &irqL\);/ { c = 1; next } \
	      p && c == 1 { c = /^\twas_linking = MSTATE_STA_LG_NUM\(iface_state\);/ ? 2 : -1; next } \
	      p && c == 2 { c = /^\trtw_mi_status\(adapter, &tmp_mstate\);/ ? 3 : -1; next } \
	      p && c == 3 { c = /^\t_rtw_memcpy\(iface_state, &tmp_mstate, sizeof\(struct mi_state\)\);/ ? 4 : -1; next } \
	      p && c == 4 { c = /^\t_exit_critical\(&dvobj->iface_state_lock, &irqL\);/ ? 5 : -1; next } \
	      p && c == 5 { c = /^\tif \(was_linking && !MSTATE_STA_LG_NUM\(&tmp_mstate\)\)/ ? 6 : -1; next } \
	      p && c == 6 { if (/^\t\trtw_mi_linking_done_xmit\(dvobj\);/) ok = 1; exit } \
	      p && /^}/ { exit } END { exit !ok }' $(CORE)/rtw_mi.c || \
		{ echo "restart-sites: rtw_mi_update_iface_status() does not read, count and store the interfaces' state as one step under iface_state_lock, or does not start the queued frames when the last linking station interface stops linking"; exit 1; }

# Source checks: the injected frames that wait in the driver are taken by the
# xmit tasklet, which every return of a management buffer or frame starts,
# and dropped at every stop after which they would not be sent. The model
# takes two things from the driver that it cannot test there: the walk that
# drops them keeps the tasklet out, and a frame is tested for a closing netdev
# under the lock that walk takes.
pend-sites: $(CORE)/rtw_xmit.c
	@k=$$(grep -c '^$(TAB)\{1,2\}rtw_mon_pend_kick(pxmitpriv);$$' $<); \
	 d=$$(grep -c '^$(TAB)rtw_mon_pend_drain(padapter);$$' $(HAL)/usb_ops_linux.c); \
	 u=$$(cat $(CORE)/rtw_xmit.c $(OSDEP)/ioctl_cfg80211.c $(OSDEP)/os_intfs.c $(OSDEP)/usb_intf.c | \
		grep -cE '^$(TAB)rtw_mon_pend_purge\(padapter, (NULL|ndev|pnetdev)\);$$'); \
	 [ "$$k" = 4 ] && [ "$$d" = 1 ] && [ "$$u" = 4 ] || \
		{ echo "pend-sites: $$k of 4 starts of the tasklet (two frees, one arrival, the tasklet's last look), $$d of 1 call from the xmit tasklet, $$u of 4 drops at a stop (vif close, netdev close, bus stop, free)"; exit 1; }
	@b=$$(awk '/^s32 rtw_free_xmitbuf_ext\(/ { p = 1 } p && /smp_mb\(\);/ { n++ } p && /^}/ { print n + 0; exit }' $<); \
	 f=$$(awk '/^s32 rtw_free_xmitframe\(/ { p = 1 } p && /smp_mb\(\);/ { n++ } p && /^}/ { print n + 0; exit }' $<); \
	 [ "$$b" = 1 ] && [ "$$f" = 1 ] || \
		{ echo "pend-sites: $$b full barriers in rtw_free_xmitbuf_ext() and $$f in rtw_free_xmitframe(), one each wanted: every management frame of every mode pays them"; exit 1; }
	@awk '/^void rtw_mon_pend_drain\(/ { p = 1 } \
	      p && /^\tWRITE_ONCE\(pxmitpriv->mon_draining, 0\);/ { c = 1; next } \
	      p && c == 1 { if (/^\tsmp_mb\(\);/) { c = 2; next } exit } \
	      p && c == 2 { if (/^\trtw_mon_pend_kick\(pxmitpriv\);/) ok = 1; exit } \
	      p && /^}/ { exit } END { exit !ok }' $< || \
		{ echo "pend-sites: rtw_mon_pend_drain() does not look at the frames that wait once more, behind a barrier, after it clears mon_draining"; exit 1; }
	@awk '/^void rtw_mon_pend_purge\(/ { p = 1 } \
	      p && /^\ttasklet_disable\(&pxmitpriv->xmit_tasklet\);/ && !c { c = 1; next } \
	      p && c == 1 && /^\tspin_lock_irqsave\(&q->lock, flags\);/ { c = 2; next } \
	      p && c == 2 && /^\tspin_unlock_irqrestore\(&q->lock, flags\);/ { c = 3; next } \
	      p && c == 3 { if (/^\ttasklet_enable\(&pxmitpriv->xmit_tasklet\);/) ok = 1; exit } \
	      p && /^}/ { exit } END { exit !ok }' $< || \
		{ echo "pend-sites: rtw_mon_pend_purge() walks the queue without keeping the xmit tasklet out (the model's m_purge() waits for the run that holds a frame)"; exit 1; }
	@awk '/^static netdev_tx_t rtw_mon_pend_add\(/ { p = 1 } \
	      p && /^\tspin_lock_irqsave\(&q->lock, flags\);/ { c = 1; next } \
	      p && c == 1 { if (/^\twait = rtw_mgnt_agg_pend_wait\(netif_running\(ndev\)\);/) ok = 1; exit } \
	      p && /^}/ { exit } END { exit !ok }' $< || \
		{ echo "pend-sites: rtw_mon_pend_add() does not test under the queue's lock whether the frame's netdev is closing"; exit 1; }

# Source check: a frame of the monitor vif that is not sent is counted from
# three contexts that share no lock, so none of them may count it in the
# netdev's own statistics.
vif-stats: $(CORE)/rtw_xmit.c $(OSDEP)/ioctl_cfg80211.c
	@n=$$(cat $^ | grep -cE 'stats\.tx_dropped *(\+\+|\+=)'); \
	 c=$$(cat $^ | grep -cE '^$(TAB)+rtw_mon_vif_tx_drop_inc\(&padapter->xmitpriv\);$$'); \
	 [ "$$n" = 0 ] && [ "$$c" = 1 ] || \
		{ echo "vif-stats: $$n increments of a netdev's own tx_dropped (0 wanted), $$c counts through rtw_mon_vif_tx_drop_inc() (1 wanted: rtw_mon_xmit_drop())"; exit 1; }

$(OUT): main.c $(INC)/rtw_mgnt_agg.h
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh mutants.sh
	sh restart-sites-neg.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.*

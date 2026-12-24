#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the checks can fail: take one rule at a time out of a scratch
# copy of the driver's source, and require "make check" on that copy to fail.
# A mutant that survives means the rule is not held by anything; a pattern
# that no longer matches the source is an error too.
#
# Each entry: name | file | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
drv=${DRV:-../..}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with a failure line the harness prints: main.c:22,
# mi_test.c:29 (FAIL <file>:<line>: ); cam_writers.awk:223-258 ("cam writers:
# "); wep_sites.awk:174-210 ("wiring: ")
# a sanitizer report counts too: the test is built with -fsanitize, and
# mutants here remove a bound, a check or a free
MV_FAIL='^FAIL [^ :]+:[0-9]+: |^cam writers: |^wiring: '
MV_FAIL=$MV_FAIL'|^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init
only=${MUTANT_ONLY:-}

scratch() {
	rm -rf "$tmp" && mkdir -p "$tmp/t" "$tmp/src" || exit 2
	cp Makefile main.c cam_shim.h mi_test.c mi_shim.h wep_sites.awk cam_writers.awk "$tmp/t/" || exit 2
	for d in core hal os_dep platform include; do
		cp -R "$drv/$d" "$tmp/src/" || exit 2
	done
}
passes() {
	make -s -C "$tmp/t" SRC=../src INC=../src/include CORE=../src/core OSDEP=../src/os_dep/linux check >"$tmp/run.log" 2>&1
}

# The scratch copy must pass before anything is taken out of it.
scratch
if ! passes; then
	echo "the scratch copy fails with nothing taken out (see $tmp/run.log)"
	exit 2
fi

mutant() {
	name=$1 file=$2 subst=$3
	case $name in *"$only"*) ;; *) return ;; esac
	scratch
	perl -0pi -e "$subst" "$tmp/src/$file"
	if cmp -s "$drv/$file" "$tmp/src/$file"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
		return
	fi
	passes
	rc=$?
	mv_judge "$name" "$rc" "$tmp/run.log" "$tmp/build.log"
}

# the list (selftest.sh puts a list of its own between this line and its end)
M=core/rtw_mlme.c
E=core/rtw_mlme_ext.c
U=core/rtw_wlan_util.c
H=include/rtw_security.h
S=core/rtw_security.c
O=os_dep/linux/ioctl_cfg80211.c

# the set-key request: an entry of the key the key ID holds, of its cipher, none from a key ID without one
mutant "set key: the entry takes the cipher of the interface again" $M \
	's/\tpsetkeyparm->algorithm = rtw_shared_key_cam_cipher\(psecuritypriv, keyid\);/\tpsetkeyparm->algorithm = psecuritypriv->dot11AuthAlgrthm == dot11AuthAlgrthm_8021X ? (u8)psecuritypriv->dot118021XGrpPrivacy : (u8)psecuritypriv->dot11PrivacyAlgrthm;/'
mutant "set key: a group key ID without a key gets the group cipher" $S \
	's/return \(sec->grp_key_in_place & BIT\(idx\)\) \? \(u8\)cipher : _NO_PRIVACY_;/return (u8)cipher;/'
mutant "set key: a WEP key ID without a key gets the WEP cipher" $S \
	's/(\t\t\treturn _WEP104_;\n)\t\treturn _NO_PRIVACY_;/$1\t\treturn (u8)cipher;/'
mutant "set key: a WEP key is typed by the default key" $S \
	's/\t\tif \(sec->dot11DefKeylen\[idx\] == 5\)\n\t\t\treturn _WEP40_;\n\t\tif \(sec->dot11DefKeylen\[idx\] == 13\)\n\t\t\treturn _WEP104_;/\t\tif (sec->dot11DefKeylen[idx] != 0)\n\t\t\treturn (u8)cipher;/'
mutant "set key: the group cipher names the key ID without 802.1X" $S \
	's/u32 cipher = sec->dot11AuthAlgrthm == dot11AuthAlgrthm_8021X \?/u32 cipher = 1 ?/'
mutant "set key: the interface's cipher names the key ID under 802.1X" $S \
	's/u32 cipher = sec->dot11AuthAlgrthm == dot11AuthAlgrthm_8021X \?/u32 cipher = 0 ?/'
mutant "set key: a management group key ID gets a CAM cipher" $S \
	's/(u8 rtw_shared_key_cam_cipher\(.*?\n)\tif \(idx >= WEP_KEYS\)\n\t\treturn _NO_PRIVACY_;\n/$1/s'

# a pairwise key's removal: its entry alone, by its cipher; every entry of a station that left
mutant "stakey: a pairwise none clears every entry under the address that is not a group entry" $E \
	's/rtw_camid_search_cipher\(padapter, pparm->addr, -1, 0, _FALSE\) :/rtw_camid_search(padapter, pparm->addr, -1, 0) :/'
mutant "stakey: a pairwise none clears the WEP entries and leaves the pairwise one" $E \
	's/rtw_camid_search_cipher\(padapter, pparm->addr, -1, 0, _FALSE\) :/rtw_camid_search_cipher(padapter, pparm->addr, -1, 0, _TRUE) :/'
mutant "stakey: a pairwise none clears every entry under the address" $E \
	's/\twhile \(\(cam_id = pparm->pairwise_only \?/\twhile ((cam_id = 0 ?/'
mutant "stakey: a station that left keeps all but its pairwise entry" $E \
	's/\twhile \(\(cam_id = pparm->pairwise_only \?/\twhile ((cam_id = 1 ?/'
mutant "stakey: a station that left keeps its group entries" $E \
	's/rtw_camid_search\(padapter, pparm->addr, -1, -1\)\) >= 0\) \{/rtw_camid_search(padapter, pparm->addr, -1, 0)) >= 0) {/'

# cfg80211's WEP key requests (wep_sites.awk)
mutant "wiring: a station joined under WPA or RSN takes a WEP key" $O \
	's/\t\t    rtw_wep_key_add_refused\(psecuritypriv\)\) \{/\t\t    0) {/'
mutant "wiring: an AP that is up under WPA or RSN takes a WEP key" $O \
	's/\t\tif \(padapter->mlmeextpriv\.bstart_bss && rtw_wep_key_add_refused\(psecuritypriv\)\) \{/\t\tif (0) {/'
mutant "wiring: a station refuses a WEP key after its cipher is switched" $O \
	's/(\t\tif \(check_fwstate\(pmlmepriv, _FW_LINKED \| _FW_UNDER_LINKING\) == _TRUE &&\n\t\t    rtw_wep_key_add_refused\(psecuritypriv\)\) \{\n\t\t\tret = -EOPNOTSUPP;\n\t\t\tgoto exit;\n\t\t\}\n)\n(\t\tif \(psecuritypriv->bWepDefaultKeyIdxSet == 0\) \{\n(?:.*\n)*?\t\t\}\n)/$2\n$1/'

# every writer of the security CAM is listed (cam_writers.awk): a direct write anywhere in the source fails
plant() {
	# plant <name> <file> <C statement>: a new function with the statement, appended to the file
	mutant "writers: $1" "$2" "s/\\z/\\nvoid cam_plant(_adapter *a, u8 *k)\\n{\\n\\t$3\\n}\\n/"
}
plant "a direct group key write in the AP code" core/rtw_ap.c 'write_cam(a, 1, 0, k, k);'
plant "a direct group key write in the security code" core/rtw_security.c 'write_cam(a, 1, 0, k, k);'
plant "a direct group key write in an ioctl handler" os_dep/linux/ioctl_linux.c 'write_cam(a, 1, 0, k, k);'
plant "a direct group key write in the HAL" hal/hal_com.c 'write_cam(a, 1, 0, k, k);'
plant "a direct group key write in a header" include/rtw_security.h 'write_cam(a, 1, 0, k, k);'
plant "a direct MAC CAM entry write" core/rtw_mlme.c 'rtw_sec_write_cam_ent(a, 1, 0, k, k);'
plant "a direct entry write from the cache outside the debug file" core/rtw_ioctl_set.c 'write_cam_from_cache(a, 1);'
plant "a second group key handler caller" core/rtw_ap.c 'setkey_hdl(a, k);'
plant "a second station key handler caller" core/rtw_mlme.c 'set_stakey_hdl(a, k);'
plant "a second producer of the group key command" core/rtw_ioctl_set.c 'void *c = (void *)_SetKey_CMD_; (void)c;'
plant "a second producer of the station key command" os_dep/linux/ioctl_cfg80211.c 'void *c = (void *)_SetStaKey_CMD_; (void)c;'
mutant "writers: a second group key write in the set-key handler itself" $E \
	's/\n\twrite_cam\(padapter, cam_id, ctrl, addr, pparm->key\);\n/\n\twrite_cam(padapter, cam_id, ctrl, addr, pparm->key);\n\twrite_cam(padapter, 0, ctrl, addr, pparm->key);\n/'
mutant "writers: the set-key handler no longer writes (the list names what is gone)" $E \
	's/\n\twrite_cam\(padapter, cam_id, ctrl, addr, pparm->key\);\n/\n\t(void)ctrl;\n/'
mutant "writers: rtw_set_key no longer builds the group key command (the list names what is gone)" $M \
	's/(\t\tpcmd->cmdcode = )_SetKey_CMD_;/$1_SetStaKey_CMD_;/'

# an AP's keys: rtw_set_key() writes them from what the key ID holds; the AP builds no command of its own
mutant "AP keys: the AP builds its own group key command again" core/rtw_ap.c \
	's/\z/\nstatic int rtw_ap_set_key(_adapter *a)\n{\n\treturn _SetKey_CMD_;\n}\n/'
mutant "AP keys: cfg80211's WEP key gets no entry" $O \
	's/\n\t\trtw_set_key\(padapter, psecuritypriv, wep_key_idx, 1, _TRUE\);\n/\n/'
mutant "AP keys: cfg80211's WEP key is not the transmit key" $O \
	's/(\t\trtw_set_key\(padapter, psecuritypriv, wep_key_idx, )1(, _TRUE\);)/${1}0$2/'
mutant "AP keys: cfg80211's WEP key is written before its slot holds it" $O \
	's{(\t\tpsecuritypriv->dot11DefKeylen\[wep_key_idx\] = wep_key_len;\n)(\n\t\t/\*[^\n]*\*/\n)(\t\trtw_set_key\(padapter, psecuritypriv, wep_key_idx, 1, _TRUE\);\n)}{$3$1$2}'
mutant "AP keys: cfg80211's group key gets no entry" $O \
	's/\n\t\t\trtw_set_key\(padapter, psecuritypriv, param->u\.crypt\.idx, 1, _TRUE\);\n/\n/'
mutant "AP keys: cfg80211's group key is written before the ciphers name it" $O \
	's{(\t\t\tpsecuritypriv->dot11PrivacyAlgrthm = psecuritypriv->dot118021XGrpPrivacy;/\* !!! \*/\n)(\n\t\t\t/\*[^\n]*\*/\n)(\t\t\trtw_set_key\(padapter, psecuritypriv, param->u\.crypt\.idx, 1, _TRUE\);\n)}{$3$1$2}'

# a group key writer around rtw_set_key() stands where no build reaches it, and none other is added
D=include/drv_conf.h
mutant "unbuilt: a build with CONFIG_WOWLAN no longer stops" $D \
	's/(#ifdef CONFIG_WOWLAN\n)\t#error "CONFIG_WOWLAN is not supported[^\n]*\n/$1/'
mutant "unbuilt: a build with CONFIG_RTW_MESH no longer stops" $D \
	's/(#ifdef CONFIG_RTW_MESH\n)\t#error "CONFIG_RTW_MESH is not supported[^\n]*\n/$1/'
mutant "unbuilt: the CONFIG_WOWLAN stop holds only under another option" $D \
	's/#ifdef CONFIG_WOWLAN\n(\t#error "CONFIG_WOWLAN is not supported[^\n]*\n)#endif\n/#ifdef CONFIG_USB_HCI\n#ifdef CONFIG_WOWLAN\n$1#endif\n#endif\n/'
mutant "unbuilt: a header sets CONFIG_WOWLAN" include/autoconf.h \
	's/\z/\n#define CONFIG_WOWLAN\n/'
mutant "unbuilt: the wake-up restore's group key write is built with CONFIG_AP_WOWLAN" hal/hal_com.c \
	's{#ifdef CONFIG_WOWLAN\n(/\*\n \* rtw_hal_check_wow_ctrl)}{#if defined(CONFIG_WOWLAN) || defined(CONFIG_AP_WOWLAN)\n$1}'
mutant "unbuilt: a mesh peer's group key is built without CONFIG_RTW_MESH" $O \
	's/\t\t\t#ifdef CONFIG_RTW_MESH\n(\t\t\trtw_ap_set_sta_key\()/\t\t\t#if 1\n$1/'
plant "a group key through the station key command" core/rtw_mlme.c 'rtw_setstakey_cmd(a, NULL, GROUP_KEY, 1);'
plant "a peer group key request outside the mesh" core/rtw_ap.c 'rtw_ap_set_sta_key(a, k, 0, k, 0, 1);'
plant "a direct CAM word write" core/rtw_wlan_util.c 'rtw_sec_write_cam(a, 0, 0);'
plant "a raw CAM content register write" hal/hal_com.c 'rtw_write32(a, REG_CAMWRITE, 0);'

# the request: what the key ID holds, each key for itself, not by the cipher of the interface
mutant "delete: a WEP key is in place only under a WEP cipher" $H \
	's/return idx < WEP_KEYS && sec->dot11DefKeylen\[idx\] != 0;/return idx < WEP_KEYS \&\& is_wep_enc(sec->dot11PrivacyAlgrthm) \&\& sec->dot11DefKeylen[idx] != 0;/'
mutant "delete: a WEP key leaves the table only under a WEP cipher" $S \
	's/\t\tif \(sec->dot11DefKeylen\[idx\] != 0\) \{\n(\t\t\tsec->dot11DefKeylen\[idx\] = 0;)/\t\tif (is_wep_enc(sec->dot11PrivacyAlgrthm) \&\& sec->dot11DefKeylen[idx] != 0) {\n$1/'
mutant "delete: the command does not say a WEP key goes" $M \
	's/(\tbool wep = )idx < WEP_KEYS && sec->dot11DefKeylen\[idx\] != 0;/$1false;/'
mutant "delete: the WEP key goes as the cipher of the interface" $M \
	's/\tbool wep = idx < WEP_KEYS && sec->dot11DefKeylen\[idx\] != 0;/\tbool wep = idx < WEP_KEYS \&\& is_wep_enc(sec->dot11PrivacyAlgrthm) \&\& sec->dot11DefKeylen[idx] != 0;/'
mutant "delete: the group key's cipher is named whatever the key ID holds" $M \
	's/u8 grp_alg = \(idx < WEP_KEYS && \(sec->grp_key_in_place & BIT\(idx\)\)\) \? \(u8\)sec->dot118021XGrpPrivacy : _NO_PRIVACY_;/u8 grp_alg = (u8)sec->dot118021XGrpPrivacy;/'
mutant "delete: the command carries no group key's cipher" $M \
	's/\tpsetkeyparm->algorithm = grp_algorithm;\n//'
mutant "delete: the command loses the WEP key" $M \
	's/\tpsetkeyparm->remove_wep = wep \? 1 : 0;\n//'

# the handler: each entry by the cipher it was written with
mutant "remove: a WEP key leaves the MAC's TX group key" $E \
	's/\tif \(grp && !grp_wep && pparm->keyid == sec->dot118021XGrpKeyid/\tif (!grp_wep \&\& pparm->keyid == sec->dot118021XGrpKeyid/'
mutant "remove: the group key's entry is cleared without a group key" $E \
	's/\twhile \(grp && \(cam_id = rtw_camid_search_cipher\(padapter, addr, pparm->keyid, 1, grp_wep\)\) >= 0\) \{/\twhile ((cam_id = rtw_camid_search_cipher(padapter, addr, pparm->keyid, 1, grp_wep)) >= 0) {/'
mutant "remove: the group key's entry stays" $E \
	's/\twhile \(grp && \(cam_id = rtw_camid_search_cipher\(padapter, addr, pparm->keyid, 1, grp_wep\)\) >= 0\) \{/\twhile (0 \&\& (cam_id = rtw_camid_search_cipher(padapter, addr, pparm->keyid, 1, grp_wep)) >= 0) {/'
mutant "remove: every group key of the interface is cleared" $E \
	's/rtw_camid_search_cipher\(padapter, addr, pparm->keyid, 1, grp_wep\)/rtw_camid_search_cipher(padapter, addr, -1, 1, grp_wep)/'
mutant "remove: the WEP key's group entry stays" $E \
	's/(\twhile \(\(cam_id = rtw_camid_search_cipher\(padapter, addr, pparm->keyid, 1, _TRUE\)\) >= 0\) \{\n(?:#ifdef CONFIG_CONCURRENT_MODE\n(?:.*\n)*?#endif\n)?\t\tRTW_PRINT\("clear WEP key camid:%d, kid:%u\\n", cam_id, pparm->keyid\);\n)\t\tclear_cam_entry\(padapter, cam_id\);\n/$1\t\tbreak;\n/'
mutant "remove: the WEP key's group entry is found by the search key alone" $E \
	's/rtw_camid_search_cipher\(padapter, addr, pparm->keyid, 1, _TRUE\)/rtw_camid_search(padapter, addr, pparm->keyid, 1)/'
mutant "remove: a station's second WEP entry stays" $E \
	's/\tif \(!own\) \{\n\t\twhile/\tif (0) {\n\t\twhile/'
mutant "remove: a station's second WEP entry is found by the search key alone (the pairwise entry goes)" $E \
	's/rtw_camid_search_cipher\(padapter, get_bssid\(&padapter->mlmepriv\), pparm->keyid, 0, _TRUE\)/rtw_camid_search(padapter, get_bssid(\&padapter->mlmepriv), pparm->keyid, 0)/'
mutant "remove: a station's WEP entries of every key ID are cleared" $E \
	's/rtw_camid_search_cipher\(padapter, get_bssid\(&padapter->mlmepriv\), pparm->keyid, 0, _TRUE\)/rtw_camid_search_cipher(padapter, get_bssid(\&padapter->mlmepriv), -1, 0, _TRUE)/'

# the search
mutant "search: the cipher of the entry is not looked at" $U \
	's/if \(cam_cache_chk\(adapter, i, addr, kid, gk\) && \(is_wep_enc\(type\) \? _TRUE : _FALSE\) == wep\) \{/if (cam_cache_chk(adapter, i, addr, kid, gk) \&\& ((void)type, _TRUE)) {/'
mutant "search: the cipher is read from the wrong bits" $U \
	's/u8 type = \(dvobj->cam_cache\[i\]\.ctrl >> 2\) & 0x07;/u8 type = dvobj->cam_cache[i].ctrl \& 0x07;/'
mutant "search: the lock stays held" $U \
	's/(\t\t\tbreak;\n\t\t\}\n\t\}\n)\t_exit_critical_bh\(&cam_ctl->lock, &irqL\);\n(\n\treturn cam_id;\n\}\n\n(?:\/\*\n(?: \*.*\n)*? \*\/\nstatic bool rtw_cam_full_log_ok\(void\)\n\{\n(?:.*\n)*?\}\n\n)?s16 rtw_get_camid\()/$1$2/'

# a CAM with no free entry
mutant "full CAM: a refused key gives a kernel warning" $U \
	's/(\t\t\/\* the caller keeps the key off the hardware \*\/\n)/$1\t\trtw_warn_on(1);\n/'
mutant "full CAM: the line is not rate limited" $U \
	's/return _DRV_ALWAYS_ <= rtw_drv_log_level && __ratelimit\(&rs\);/return _DRV_ALWAYS_ <= rtw_drv_log_level \&\& (__ratelimit(\&rs) || 1);/'
mutant "full CAM: a refusal is not told" $U \
	's/\t\tif \(rtw_cam_full_log_ok\(\)\)\n/\t\tif (0 \&\& rtw_cam_full_log_ok())\n/'
mutant "full CAM: the last free entry is not given" $U \
	's/(\tfor \(i = 0; i < cam_ctl->num)(; i\+\+\) \{\n\t\t\/\* bypass default key)/$1 - 1$2/'

# CONFIG_CONCURRENT_MODE (key_cam_mi_test): an interface's broadcast entry
A=core/rtw_ap.c
L=os_dep/linux/ioctl_linux.c
mutant "mi: an interface names CAM entry 0 as its broadcast entry before it has a broadcast station" $U \
	's/\t\tmacid_ctl->iface_bmc\[i\] = INVALID_SEC_MAC_CAM_ID;\n//'
mutant "mi: a free lets an interface's broadcast entry go while its station stays" $U \
	's/\t\tif \(macid_ctl->iface_bmc\[i\] == cam_id\)\n\t\t\treturn;\n/\t\tif (macid_ctl->iface_bmc[i] == cam_id)\n\t\t\tcontinue;\n/'
mutant "mi: a stopping AP's broadcast station takes an AP's own id and CAM entry" $U \
	's/\n\t\t    \|\| \(\(MLME_IS_AP\(padapter\) \|\| MLME_IS_MESH\(padapter\)\) && padapter->mlmeextpriv\.ap_stopping\)\)/)/'
mutant "mi: the broadcast station's release frees the entry before the interface lets it go" $A \
	's/(\t\trtw_iface_bcmc_id_set\(padapter, INVALID_SEC_MAC_CAM_ID\);\t\/\*init default value\*\/\n)(\t\trtw_camid_free\(padapter, cam_id\);\n)/$2$1/'
mutant "mi: an AP without a broadcast entry writes past the table" $E \
	's/\t\tif \(cam_id >= adapter_to_dvobj\(padapter\)->cam_ctl\.num\)\n\t\t\tcam_id = -1;\n//'
mutant "mi: every WEP key ID of an AP writes its broadcast entry" $E \
	's/\t\tif \(is_wep_enc\(pparm->algorithm\) && pparm->keyid != padapter->securitypriv\.dot11PrivacyKeyIndex\)\n\t\t\tgoto enable_mc;\n//'
mutant "mi: the TX key ID change writes nothing" $M \
	's/\t\trtw_set_key\(adapter, sec, idx, 1, _TRUE\);\n/\t\t(void)sec;\n/'
mutant "mi: a TX key ID without a key leaves the key before in the broadcast entry" $M \
	's/\tfor \(keyid = 0; keyid < WEP_KEYS; keyid\+\+\)\n\t\trtw_shared_key_cam_remove_cmd\(adapter, keyid, _NO_PRIVACY_, true\);\n/\t(void)keyid;\n/'
mutant "mi: a TX key ID without a key takes only that key ID's key out of the broadcast entry" $M \
	's/\tfor \(keyid = 0; keyid < WEP_KEYS; keyid\+\+\)\n\t\trtw_shared_key_cam_remove_cmd\(adapter, keyid, _NO_PRIVACY_, true\);\n/\trtw_shared_key_cam_remove_cmd(adapter, idx, _NO_PRIVACY_, true);\n\t(void)keyid;\n/'
mutant "mi: a TX key ID with a key has its key written, then taken out" $M \
	's/(\t\trtw_set_key\(adapter, sec, idx, 1, _TRUE\);\n)\t\treturn;\n/$1/'
mutant "mi: the broadcast entry's key goes and stays the hardware's key" $E \
	's/(\t\tif \(own && cam_id == rtw_iface_bcmc_id_get\(padapter\) && sec->group_key_in_hw == _TRUE\) \{\n(?:.*\n){1,2})\t\t\tsec->group_key_in_hw = _FALSE;\n/$1/'
mutant "mi: the broadcast entry's WEP key goes and the frames queued for the MAC still go out" $E \
	's/(\t\tif \(own && cam_id == rtw_iface_bcmc_id_get\(padapter\) && sec->group_key_in_hw == _TRUE\) \{\n(?:.*\n){3})\t\t\tif \(bcmc_sta\)\n\t\t\t\trtw_tx_key_group_leave_hw\(bcmc_sta\);\n/$1\t\t\t(void)bcmc_sta;\n/'
mutant "mi: the frames queued for the MAC are let go after the broadcast entry emptied" $E \
	's/(#ifdef CONFIG_CONCURRENT_MODE\n\t\t\/\*\n\t\t \* The one entry a BSS of our own sends its group-addressed\n(?:.*\n)*?#endif\n)(\t\tRTW_PRINT\("clear WEP key camid:%d, kid:%u\\n", cam_id, pparm->keyid\);\n\t\tclear_cam_entry\(padapter, cam_id\);\n)/$2$1/'
mutant "mi: a station's TX key ID change writes a key" $M \
	's/\tif \(\(\(pmlmeinfo->state & 0x03\) != WIFI_FW_AP_STATE\) && \(\(pmlmeinfo->state & 0x03\) != WIFI_FW_ADHOC_STATE\)\)\n\t\treturn;\n/\t(void)pmlmeinfo;\n/'
mutant "mi: cfg80211 sets the TX key ID without the AP's broadcast entry" $O \
	's/\n\t\t\/\* an AP.s group-addressed frames go out under the new TX key \*\/\n\t\trtw_wep_tx_key_refresh\(padapter\);\n//'
mutant "mi: wext sets the TX key ID without the AP's broadcast entry" $L \
	's/\t\t\t\/\* an AP.s group-addressed frames go out under the new TX key \*\/\n\t\t\trtw_wep_tx_key_refresh\(padapter\);\n\n//'

# 802.1X dynamic WEP: a WEP key of one station is refused; static WEP is not
mutant "dynamic WEP: cfg80211 takes a WEP key of one station" $O \
	's/\tif \(strcmp\(alg_name, "WEP"\) == 0 && param->u\.crypt\.set_tx == 1\) \{\n\t\tret = -EINVAL;\n\t\tgoto addkey_end;\n\t\}\n//'
mutant "dynamic WEP: cfg80211 refuses static WEP too" $O \
	's/\tif \(strcmp\(alg_name, "WEP"\) == 0 && param->u\.crypt\.set_tx == 1\) \{/\tif (strcmp(alg_name, "WEP") == 0) {/'
mutant "dynamic WEP: cfg80211 refuses it after the request is handed on" $O \
	's/(\tif \(strcmp\(alg_name, "WEP"\) == 0 && param->u\.crypt\.set_tx == 1\) \{\n\t\tret = -EINVAL;\n\t\tgoto addkey_end;\n\t\}\n)((?:.*\n)*?\t\tret = rtw_cfg80211_set_encryption\(ndev, param\);\n)/$2$1/'
mutant "dynamic WEP: WEXT takes a WEP key of one station" $L \
	's/\tif \(pext->alg == IW_ENCODE_ALG_WEP && !\(pext->ext_flags & IW_ENCODE_EXT_GROUP_KEY\) &&\n[^\n]*\n\t\treturn -EINVAL;\n//'
mutant "dynamic WEP: WEXT refuses a group WEP key too" $L \
	's/\tif \(pext->alg == IW_ENCODE_ALG_WEP && !\(pext->ext_flags & IW_ENCODE_EXT_GROUP_KEY\) &&/\tif (pext->alg == IW_ENCODE_ALG_WEP \&\&/'
mutant "dynamic WEP: the AP's private ioctl takes a WEP key of one station" $L \
	's/\tif \(strcmp\(param->u\.crypt\.alg, "WEP"\) == 0 && !is_broadcast_mac_addr\(param->sta_addr\)\) \{\n\t\tret = -EINVAL;\n\t\tgoto exit;\n\t\}\n//'
mutant "dynamic WEP: the AP's private ioctl refuses static WEP too" $L \
	's/\tif \(strcmp\(param->u\.crypt\.alg, "WEP"\) == 0 && !is_broadcast_mac_addr\(param->sta_addr\)\) \{/\tif (strcmp(param->u.crypt.alg, "WEP") == 0) {/'
mutant "dynamic WEP: the AP's private ioctl refuses it after the station lookup (an unknown station ends with 0)" $L \
	's/(\tif \(strcmp\(param->u\.crypt\.alg, "WEP"\) == 0 && !is_broadcast_mac_addr\(param->sta_addr\)\) \{\n\t\tret = -EINVAL;\n\t\tgoto exit;\n\t\}\n\n)((?:.*\n)*?\t\tpsta = rtw_get_stainfo_session\(pstapriv, param->sta_addr, &sta_session\);\n(?:.*\n)*?\t\t\}\n\t\}\n)/$2$1/'
mutant "dynamic WEP: cfg80211 refuses it with -EOPNOTSUPP (a WEXT client falls back to SIOCSIWENCODE)" $O \
	's/(\tif \(strcmp\(alg_name, "WEP"\) == 0 && param->u\.crypt\.set_tx == 1\) \{\n\t\tret = )-EINVAL;/$1-EOPNOTSUPP;/'
mutant "dynamic WEP: WEXT refuses it with -EOPNOTSUPP (the client falls back to SIOCSIWENCODE)" $L \
	's/(\t    !is_broadcast_mac_addr\(\(u8 \*\)pext->addr\.sa_data\) && !is_zero_mac_addr\(\(u8 \*\)pext->addr\.sa_data\)\)\n\t\treturn )-EINVAL;/$1-EOPNOTSUPP;/'
mutant "dynamic WEP: the AP's private ioctl refuses it with -EOPNOTSUPP" $L \
	's/(\tif \(strcmp\(param->u\.crypt\.alg, "WEP"\) == 0 && !is_broadcast_mac_addr\(param->sta_addr\)\) \{\n\t\tret = )-EINVAL;/$1-EOPNOTSUPP;/'

# the WEXT supplicant interface: a WEP key on a WPA or RSN link is refused before a setting is begun
mutant "WPA link: wpa_set_encryption() takes a WEP key" $L \
	's/\t\tif \(rtw_wx_wep_refused\(padapter\)\) \{\n\t\t\tret = -EOPNOTSUPP;\n\t\t\tgoto exit;\n\t\t\}\n//'
mutant "WPA link: wpa_set_encryption() refuses a WEP key after it began a setting" $L \
	's/(\t\tif \(rtw_wx_wep_refused\(padapter\)\) \{\n\t\t\tret = -EOPNOTSUPP;\n\t\t\tgoto exit;\n\t\t\}\n)((?:.*\n)*?\t\trtw_sec_next_setting\(padapter\);\n)/$2$1/'

# the id table's pointer to a station entry and the entry's id (test_macid_unlink_release())
mutant "id table: rtw_macid_unlink() leaves the pointer" $U \
	's/\tif \(macid_ctl->sta\[id\] == psta\)\n\t\tmacid_ctl->sta\[id\] = NULL;\n//'
mutant "id table: rtw_macid_unlink() takes the pointer to whichever entry holds the id" $U \
	's/\tif \(macid_ctl->sta\[id\] == psta\)\n(\t\tmacid_ctl->sta\[id\] = NULL;\n)/$1/'
mutant "id table: rtw_release_macid() keeps the id in use" $U \
	's/(\tif \(!ifbmp\) \{ \/\* only used by self \*\/\n)\t\trtw_macid_map_clr\(&macid_ctl->used, psta->cmn\.mac_id\);\n/$1/'
mutant "id table: rtw_release_macid() goes on for the entry of the device's own address" $U \
	's/(void rtw_release_macid\((?:.*\n)*?)\tif \(_rtw_memcmp\(psta->cmn\.mac_addr, adapter_mac_addr\(padapter\), ETH_ALEN\)\)\n\t\tgoto exit;\n/$1/'
# the end of the list
rm -rf "$tmp"
mv_summary

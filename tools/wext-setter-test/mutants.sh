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
only=${MUTANT_ONLY:-}
# a kill counts only with a failure line of "make check":
#  - the test's (main.c:40 prints "<file>:<line>: <check>: ...");
#  - its source rule (Makefile:60 prints "sources: rtw_set_encryption() can
#    refuse a WEP key ..."); "setters_extract.h: ... not found" is not a kill;
#  - a sanitizer report: the test is built with -fsanitize (Makefile:38), and
#    mutants here take out bounds (an element past the end, a key index past
#    the four keys, a WEP copy past the bytes handed over), which only the
#    address sanitizer may see
MV_FAIL='^main\.c:[0-9]+: |^sources: rtw_set_encryption\(\) can refuse |^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init

scratch() {
	rm -rf "$tmp" && mkdir -p "$tmp/t" "$tmp/rxp" "$tmp/src/core" "$tmp/src/os_dep/linux" || exit 2
	cp Makefile main.c wext_shim.h "$tmp/t/" || exit 2
	cp ../rx-parser-test/Makefile ../rx-parser-test/getters_shim.h ../rx-parser-test/rxparse_host.h "$tmp/rxp/" || exit 2
	cp "$drv"/core/*.c "$tmp/src/core/" || exit 2
	cp "$drv"/os_dep/linux/*.c "$tmp/src/os_dep/linux/" || exit 2
	cp -R "$drv"/include "$tmp/src/" || exit 2
}
passes() {
	make -s -C "$tmp/t" INC=../src/include CORE=../src/core OSDEP=../src/os_dep/linux RXP=../rxp check \
		>"$tmp/run.log" 2>&1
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
	# one "make check" builds and runs: a compile error has no failure line
	passes
	mv_judge "$name" "$?" "$tmp/run.log"
}

L=os_dep/linux/ioctl_linux.c
I=include/rtw_rx_ie.h

mutant "set_wpa_ie: a run that is not whole elements is taken" $L \
	's/ \|\| !rtw_ies_whole\(\(u8 \*\)pie, ielen\)\)\)\n\t\treturn -EINVAL;/))\n\t\treturn -EINVAL;/'
mutant "set_wpa_ie: the refusal comes after the setting is begun" $L \
	's/ \|\| !rtw_ies_whole\(\(u8 \*\)pie, ielen\)\)\)\n\t\treturn -EINVAL;/))\n\t\treturn -EINVAL;/; s/(\t\trtw_sec_next_setting\(padapter\);\n)/$1\t\tif (!rtw_ies_whole((u8 *)pie, ielen)) {\n\t\t\tret = -EINVAL;\n\t\t\tgoto exit;\n\t\t}\n/'
mutant "set_wpa_ie: the log line reads eight bytes a row" $L \
	's/\t\tRTW_INFO_DUMP\(NULL, buf, ielen\);\n/\t\t{\n\t\t\tint i;\n\t\t\tfor (i = 0; i < ielen; i = i + 8)\n\t\t\t\tRTW_INFO("%x %x %x %x %x %x %x %x\\n", buf[i], buf[i + 1], buf[i + 2], buf[i + 3], buf[i + 4], buf[i + 5], buf[i + 6], buf[i + 7]);\n\t\t}\n/'
mutant "set_wpa_ie: the WPS element is copied by its length byte from a match of the OUI" $L \
	's/(u8 \*wps_ie = rtw_get_wps_ie\(buf, ielen, NULL, &wps_ielen\);\n)/$1\t\t\tif (buf[0] == 0xdd \&\& !memcmp(buf + 2, "\\x00\\x50\\xf2\\x04", 4)) { wps_ie = buf; wps_ielen = buf[1] + 2; }\n/'
mutant "set_wpa_ie: a WPS element is kept short" $L \
	's/(padapter->securitypriv\.wps_ie_len = wps_ielen < MAX_WPS_IE_LEN \? wps_ielen)( : MAX_WPS_IE_LEN;)/$1 - 1$2/'
mutant "ies_whole: bytes left behind the last element pass" $I \
	's/(\twhile \(rtw_ie_next\(&it, &ie\)\)\n\t\t;\n)\treturn it\.remain == 0;/$1\treturn it.remain < 2;/'
mutant "ies_whole: an element past the end passes" $I \
	's/(\twhile \(rtw_ie_next\(&it, &ie\)\)\n\t\t;\n)\treturn it\.remain == 0;/${1}\treturn 1;/'

mutant "set_wpa_ie: a request shorter than an element and its version is read" $L \
	's/\tif \(ielen && \(ielen < RSN_HEADER_LEN \|\| !rtw_ies_whole/\tif (ielen && (!rtw_ies_whole/'
mutant "set_wpa_ie: the setting is begun before the MFP check" $L \
	's/(\t\tif \(mfp_opt == MFP_INVALID\) \{\n)(.*?)\t\t\/\* the element is taken: it is a setting of the next association \*\/\n\t\trtw_sec_next_setting\(padapter\);\n/\t\trtw_sec_next_setting(padapter);\n$1$2/s'
mutant "set_wpa_ie: the setting is written before the MFP check" $L \
	's/(\t\tif \(mfp_opt == MFP_INVALID\) \{\n)/\t\tpadapter->securitypriv.mfp_opt = mfp_opt;\n$1/'
mutant "set_wpa_ie: the RSN element is parsed as the whole run" $L \
	's/rtw_parse_wpa2_ie\(prsn, rsn_ielen \+ 2, /rtw_parse_wpa2_ie(buf, ielen, /'
mutant "set_wpa_ie: the WPA element is parsed as the whole run" $L \
	's/rtw_parse_wpa_ie\(pwpa, wpa_ielen \+ 2, /rtw_parse_wpa_ie(buf, ielen, /'
mutant "set_wpa_ie: the WPA element is in force over the RSN element" $L \
	's/\t\tif \(rsn\) \{\n(\t\t\tpadapter->securitypriv\.dot11AuthAlgrthm = dot11AuthAlgrthm_8021X;\n\t\t\tpadapter->securitypriv\.ndisauthtype = Ndis802_11AuthModeWPA2PSK;)/\t\tif (rsn \&\& !wpa) {\n$1/'
mutant "set_wpa_ie: the RSN element is kept with the run behind it" $L \
	's/_rtw_memcpy\(padapter->securitypriv\.supplicant_ie, prsn, rsn_ielen \+ 2\);/_rtw_memcpy(padapter->securitypriv.supplicant_ie, prsn, ielen - (prsn - buf));/'
mutant "set_wpa_ie: the WPA element is kept with the run behind it" $L \
	's/_rtw_memcpy\(padapter->securitypriv\.supplicant_ie, pwpa, wpa_ielen \+ 2\);/_rtw_memcpy(padapter->securitypriv.supplicant_ie, pwpa, ielen - (pwpa - buf));/'
mutant "set_wpa_ie: an RSN element is kept over the tail of a longer one before it" $L \
	's/(\t\t\tpadapter->securitypriv\.ndisauthtype = Ndis802_11AuthModeWPA2PSK;\n)\t\t\t_rtw_memset\(padapter->securitypriv\.supplicant_ie, 0, sizeof\(padapter->securitypriv\.supplicant_ie\)\);\n/$1/'
mutant "set_wpa_ie: a WPA element is kept over the tail of a longer one before it" $L \
	's/(\t\t\tpadapter->securitypriv\.ndisauthtype = Ndis802_11AuthModeWPAPSK;\n)\t\t\t_rtw_memset\(padapter->securitypriv\.supplicant_ie, 0, sizeof\(padapter->securitypriv\.supplicant_ie\)\);\n/$1/'
mutant "set_wpa_ie: the ciphers in force are the WPA element's when both are there" $L \
	's/\t\t\tgroup_cipher = rsn_group;\n\t\t\tpairwise_cipher = rsn_pairwise;\n/\t\t\tgroup_cipher = wpa ? wpa_group : rsn_group;\n\t\t\tpairwise_cipher = wpa ? wpa_pairwise : rsn_pairwise;\n/'
mutant "set_wpa_ie: the WPA element's ciphers are not taken" $L \
	's/\t\t\tgroup_cipher = wpa_group;\n\t\t\tpairwise_cipher = wpa_pairwise;\n//'
mutant "set_wpa_ie: the RSN element's MFP setting is not read" $L \
	's/(rtw_parse_wpa2_ie\(prsn, rsn_ielen \+ 2, &rsn_group, &rsn_pairwise, NULL, )&mfp_opt\)/$1NULL)/'
mutant "auth_algs: no algorithm it knows begins the setting" $L \
	's/\tif \(!\(value & \(AUTH_ALG_SHARED_KEY \| AUTH_ALG_OPEN_SYSTEM \| AUTH_ALG_LEAP\)\)\) \{\n\t\tRTW_INFO\("wpa_set_auth_algs, error!\\n"\);\n\t\treturn -EINVAL;\n\t\}\n//'
mutant "set_enc: a key index past the four keys begins the setting" $L \
	's/(\tif \(!\(erq->flags & IW_ENCODE_DISABLED\) && key > WEP_KEYS\)\n\t\treturn -EINVAL;\n)(.*?\trtw_sec_next_setting\(padapter\);\n)/$2$1/s'
mutant "set_enc: a key ID given alone does not refresh the TX key" $L \
	's/\t\t\t\/\* an AP.s group-addressed frames go out under the new TX key \*\/\n\t\t\trtw_wep_tx_key_refresh\(padapter\);\n\n//'
mutant "set_enc: the TX key is refreshed before the cipher is set" $L \
	's/\t\t\t\/\* an AP.s group-addressed frames go out under the new TX key \*\/\n\t\t\trtw_wep_tx_key_refresh\(padapter\);\n\n//; s/(\t\t\tswitch \(padapter->securitypriv\.dot11DefKeylen\[key\]\) \{)/\t\t\trtw_wep_tx_key_refresh(padapter);\n$1/'
mutant "set_encryption: a key-less WEP key is refused after the begin" $L \
	's/(\t\/\* a default WEP key with no key bytes: refused before a setting is begun, so nothing waits for the start \*\/\n\tif \(!psta && strcmp\(param->u\.crypt\.alg, "WEP"\) == 0 && param->u\.crypt\.key_len == 0\) \{\n\t\tret = -EINVAL;\n\t\tgoto exit;\n\t\}\n\n)(.*?strcmp\(param->u\.crypt\.alg, "WEP"\) == 0\)\n\t\trtw_sec_next_setting\(padapter\);\n)/$2$1/s'
mutant "set_encryption: the key is allocated after the begin" $L \
	's/\t\tpwep = &wep;\n/\t\tpwep = rtw_malloc(sizeof(wep));\n/'
# the clear of a default key (alg "none", broadcast address): rtw_shared_key_delete() of core/rtw_mlme.c
mutant "set_encryption: the clear leaves the key in place" $L \
	's/\t\tret = rtw_shared_key_delete\(padapter, param->u\.crypt\.idx,\n\t\t\t\t\t    check_fwstate\(pmlmepriv, WIFI_AP_STATE\) == _TRUE, up\);\n//'
mutant "set_encryption: the clear of a BSS that is up writes its ciphers" $L \
	's/\t\tif \(ret \|\| up\)\n\t\t\tgoto exit;/\t\tif (ret)\n\t\t\tgoto exit;/'
mutant "set_encryption: a clear that fails begins the setting" $L \
	's/(\t\tret = rtw_shared_key_delete\(padapter, param->u\.crypt\.idx,\n)/\t\tif (!up)\n\t\t\trtw_sec_next_setting(padapter);\n$1/'
mutant "set_encryption: the ciphers are open with WEP keys left" $L \
	's/\t\t\tif \(is_wep_enc\(psecuritypriv->dot11PrivacyAlgrthm\) && psecuritypriv->dot11DefKeylen\[i\] != 0\)\n\t\t\t\tgoto exit;\n//'
mutant "set_encryption: a BSS that is up loses the key it transmits with" $L \
	's/check_fwstate\(pmlmepriv, WIFI_AP_STATE\) == _TRUE, up\);/check_fwstate(pmlmepriv, WIFI_AP_STATE) == _TRUE, false);/'
mutant "set_encryption: the transmit key of a BSS that is not up stays" $L \
	's/check_fwstate\(pmlmepriv, WIFI_AP_STATE\) == _TRUE, up\);/check_fwstate(pmlmepriv, WIFI_AP_STATE) == _TRUE, true);/'
mutant "set_encryption: an AP's current group key is cleared as a station's" $L \
	's/check_fwstate\(pmlmepriv, WIFI_AP_STATE\) == _TRUE, up\);/false, up);/'
mutant "shared_key_delete: the table keeps the key" core/rtw_mlme.c \
	's/\trtw_rx_shared_key_remove\(adapter, idx\);\n(\treturn 0;\n\}\n)/$1/'
mutant "shared_key_delete: the CAM keeps the key" core/rtw_mlme.c \
	's/\tif \(idx < WEP_KEYS && (rtw_shared_key_cam_remove_cmd\(adapter, idx, grp_alg, wep\) != _SUCCESS\))/\tif (idx >= WEP_KEYS && $1/'
mutant "shared_key_delete: a CAM command not made is answered 0" core/rtw_mlme.c \
	's/(\tif \(idx < WEP_KEYS && rtw_shared_key_cam_remove_cmd\(adapter, idx, grp_alg, wep\) != _SUCCESS\)\n)\t\treturn -EAGAIN;/$1\t\treturn 0;/'
mutant "shared_key_delete: the table goes before the CAM command is made" core/rtw_mlme.c \
	's/(\tif \(idx < WEP_KEYS && rtw_shared_key_cam_remove_cmd\(adapter, idx, grp_alg, wep\) != _SUCCESS\)\n\t\treturn -EAGAIN;\n)(\trtw_rx_shared_key_remove\(adapter, idx\);\n)/$2$1/'
mutant "shared_key_delete: the key in use is taken away" core/rtw_mlme.c \
	's/\tif \(live && rtw_shared_key_tx_in_use\(sec, idx, ap\)\)\n\t\treturn -EOPNOTSUPP;\n//'
mutant "shared_key_delete: the key in use is refused while nothing transmits" core/rtw_mlme.c \
	's/\tif \(live && rtw_shared_key_tx_in_use\(sec, idx, ap\)\)/\tif (rtw_shared_key_tx_in_use(sec, idx, ap))/'

mutant "wps_process: fewer bytes than the fixed fields are walked" $L \
	's/\tif \(pnetwork->network\.IELength < ie_offset\)\n\t\treturn start;\n\n//'
mutant "wps_process: an element is handed out with a byte behind it" $L \
	's/\t\tiwe->u\.data\.length = 2 \+ ie\.len;\n/\t\tiwe->u.data.length = 3 + ie.len;\n/'
mutant "wps_process: the OUI is compared past a short element" $L \
	's/!rtw_ie_body_starts\(ie\.data, ie\.len, wps_oui, sizeof\(wps_oui\)\)/memcmp(ie.data, wps_oui, sizeof(wps_oui))/'

# a WEP key for a WPA or RSN BSS that is up (rtw_wep_key_add_refused())
H=include/rtw_security.h
mutant "WEP add: a WEP cipher counts as WPA or RSN" $H \
	's/return cipher != _NO_PRIVACY_ && !is_wep_enc\(cipher\);/return cipher != _NO_PRIVACY_;/'
mutant "WEP add: no cipher counts as WPA or RSN" $H \
	's/return cipher != _NO_PRIVACY_ && !is_wep_enc\(cipher\);/return !is_wep_enc(cipher);/'
mutant "WEP add: the pairwise key's cipher is not looked at" $H \
	's/return rtw_cipher_rsn\(sec->dot11PrivacyAlgrthm\) \|\|/return 0 ||/'
mutant "WEP add: the group key's cipher is not looked at" $H \
	's/rtw_cipher_rsn\(sec->dot118021XGrpPrivacy\) \|\|/0 ||/'
mutant "WEP add: the WPA element's group cipher is not looked at" $H \
	's/rtw_cipher_rsn\(sec->wpa_group_cipher\) \|\|/0 ||/'
mutant "WEP add: the RSN element's group cipher is not looked at" $H \
	's/rtw_cipher_rsn\(sec->wpa2_group_cipher\) \|\|/0 ||/'
mutant "WEP add: the WPA element's pairwise cipher is not looked at" $H \
	's/rtw_cipher_rsn\(sec->wpa_pairwise_cipher\) \|\|/0 ||/'
mutant "WEP add: the RSN element's pairwise cipher is not looked at" $H \
	's/rtw_cipher_rsn\(sec->wpa2_pairwise_cipher\);/0;/'
mutant "WEP add: an AP that is up takes a WEP key under WPA or RSN" $L \
	's/\tif \(!psta && padapter->mlmeextpriv\.bstart_bss && strcmp\(param->u\.crypt\.alg, "WEP"\) == 0 &&\n\t    rtw_wep_key_add_refused\(psecuritypriv\)\) \{/\tif (0) {/'
mutant "WEP add: an AP about to start refuses a WEP key under the last ciphers" $L \
	's/\tif \(!psta && padapter->mlmeextpriv\.bstart_bss && strcmp\(param->u\.crypt\.alg, "WEP"\) == 0 &&/\tif (!psta \&\& strcmp(param->u.crypt.alg, "WEP") == 0 \&\&/'

# an AP's keys: rtw_set_key() writes what each key ID holds, the WEP transmit key last
mutant "AP keys: a WEP key given before the transmit key gets no entry" $L \
	's/\t\t\t\tif \(i != wep_key_idx && psecuritypriv->dot11DefKeylen\[i\] != 0\)\n/\t\t\t\tif (0)\n/'
mutant "AP keys: the transmit key's key ID is written twice" $L \
	's/\t\t\t\tif \(i != wep_key_idx && psecuritypriv->dot11DefKeylen\[i\] != 0\)\n/\t\t\t\tif (psecuritypriv->dot11DefKeylen[i] != 0)\n/'
mutant "AP keys: the transmit key is written before the keys given earlier" $L \
	's/(\t\t\tfor \(i = 0; i < WEP_KEYS; i\+\+\) \{\n(?:[^\n]*\n){3})(\t\t\trtw_set_key\(padapter, psecuritypriv, wep_key_idx, 1, _TRUE\);\n)/$2$1/'
mutant "AP keys: the WEP transmit key is written without set_tx" $L \
	's/(\t\t\trtw_set_key\(padapter, psecuritypriv, wep_key_idx, )1(, _TRUE\);)/${1}0$2/'
mutant "AP keys: a WEP key given after the transmit key gets no entry" $L \
	's/\n\t\t\trtw_set_key\(padapter, psecuritypriv, wep_key_idx, 0, _TRUE\);\n/\n/'
mutant "AP keys: the group key gets no entry" $L \
	's/\n\t\t\trtw_set_key\(padapter, psecuritypriv, param->u\.crypt\.idx, 1, _TRUE\);\n/\n/'

# the AP's group transmit number: the request's sequence value, written under the key lock
mutant "group PN: the helper writes no number" core/rtw_xmit.c \
	's/(void rtw_tx_key_group_pn_set\(struct sta_info \*bcmc_sta, u64 pn\)\n\{\n(?:[^\n]*\n)*?)\tbcmc_sta->dot11txpn\.val = pn;\n/$1/'
mutant "group PN: the helper writes the number outside the key lock" core/rtw_xmit.c \
	's/(void rtw_tx_key_group_pn_set\(struct sta_info \*bcmc_sta, u64 pn\)\n\{\n(?:[^\n]*\n)*?)\tspin_lock_irqsave\(&sx->tx_key_lock, flags\);\n(\tbcmc_sta->dot11txpn\.val = pn;\n)\tspin_unlock_irqrestore\(&sx->tx_key_lock, flags\);\n/$1\t(void)sx;\n\t(void)flags;\n$2/'
mutant "group PN: the setter leaves the number out" $L \
	's/\t\t\t\trtw_tx_key_group_pn_set\(pbcmc_sta, RTW_GET_LE64\(param->u\.crypt\.seq\)\);\n//'

# 802.1X dynamic WEP: a WEP key of one station is refused with -EINVAL before the station is looked up
mutant "dynamic WEP: the AP's private ioctl looks the station up first (one not there ends with 0)" $L \
	's/(\tif \(strcmp\(param->u\.crypt\.alg, "WEP"\) == 0 && )!is_broadcast_mac_addr\(param->sta_addr\)\) \{/${1}psta) {/'
mutant "dynamic WEP: the AP's private ioctl refuses it with -EOPNOTSUPP" $L \
	's/(\tif \(strcmp\(param->u\.crypt\.alg, "WEP"\) == 0 && !is_broadcast_mac_addr\(param->sta_addr\)\) \{\n\t\tret = )-EINVAL;/$1-EOPNOTSUPP;/'

# rtw_wx_set_enc() on a WPA or RSN link: refused whatever the request, before a setting is begun
mutant "WPA link: rtw_wx_set_enc() takes its request" $L \
	's/\tif \(rtw_wx_wep_refused\(padapter\)\)\n\t\treturn -EOPNOTSUPP;\n/\t(void)rtw_wx_wep_refused(padapter);\n/'
mutant "WPA link: rtw_wx_set_enc() refuses after it began a setting" $L \
	's/(\tif \(rtw_wx_wep_refused\(padapter\)\)\n\t\treturn -EOPNOTSUPP;\n)((?:.*\n)*?\trtw_sec_next_setting\(padapter\);\n)/$2$1/'
mutant "WPA link: a link being joined is not looked at" $L \
	's/check_fwstate\(&padapter->mlmepriv, _FW_LINKED \| _FW_UNDER_LINKING\)/check_fwstate(\&padapter->mlmepriv, _FW_LINKED)/'
mutant "WPA link: a joined link is not looked at" $L \
	's/check_fwstate\(&padapter->mlmepriv, _FW_LINKED \| _FW_UNDER_LINKING\)/check_fwstate(\&padapter->mlmepriv, _FW_UNDER_LINKING)/'
mutant "WPA link: a BSS that is up is not looked at" $L \
	's/ \|\|\n\t\tpadapter->mlmeextpriv\.bstart_bss\) &&/) \&\&/'
mutant "WPA link: a WEP link refuses too" $L \
	's/\) &&\n\t       rtw_wep_key_add_refused\(&padapter->securitypriv\);/);/'

# a WEP key shorter than its stored length (rtw_wep_key_copy())
mutant "WEP copy: the stored length is read, past the bytes handed over" $H \
	's/_rtw_memcpy\(slot, key, key_len < len \? key_len : len\);/_rtw_memcpy(slot, key, len);/'
mutant "setenc: the WEP key is read for its stored length" $L \
	's/rtw_wep_key_copy\(pwep->KeyMaterial, param->u\.crypt\.key, param->u\.crypt\.key_len\);/_rtw_memcpy(pwep->KeyMaterial, param->u.crypt.key, pwep->KeyLength);/'

rm -rf "$tmp"
mv_summary

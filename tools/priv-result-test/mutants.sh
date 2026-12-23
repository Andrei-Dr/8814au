#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: take one rule at a time out of a scratch
# copy of the source, rebuild, and require the test run to fail. A mutant
# that survives means that rule is not tested; a pattern that no longer
# matches the source is an error too, so this list cannot silently rot.
#
# Each entry, a perl substitution applied to the whole file: name | perl substitution | the file, os_dep/linux/ioctl_linux.c
# unless a third field names core/rtw_mlme.c or core/rtw_mlme_ext.c.
set -u
cd "$(dirname "$0")" || exit 2
src=../..
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with a failure line the harness prints: main.c:147;
# Makefile:41
# a sanitizer report counts too: the test is built with -fsanitize, and
# mutants here remove a bound, a check or a free
MV_FAIL='^FAIL [^ :]+:[0-9]+: '
MV_FAIL=$MV_FAIL'|^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
# or the data race the thread-sanitized build reports (Makefile:42 and :57):
# the lock mutants are caught only there
MV_FAIL=$MV_FAIL'|^WARNING: ThreadSanitizer: data race'
. ../lib/mutant-verdict.sh
mv_init

# the binaries by a path from here: the Makefile runs them as ./$(OUT)
runs() {
	rel=${tmp#"$PWD"/}
	make -s OSDEP="$tmp/os_dep/linux" CORE="$tmp/core" GEN="$tmp/gen" OUT="$rel/t" OUT_MP="$rel/m" OUT_TSAN="$rel/s" \
		check >"$tmp/run.log" 2>&1
}

scratch() {
	rm -rf "$tmp" && mkdir -p "$tmp/os_dep/linux" "$tmp/core" || exit 2
	cp "$src/os_dep/linux/ioctl_linux.c" "$tmp/os_dep/linux"/
	cp "$src/core/rtw_mlme.c" "$src/core/rtw_mlme_ext.c" "$tmp/core"/
}

mutant() {
	name=$1 subst=$2 file=${3:-os_dep/linux/ioctl_linux.c}
	scratch
	perl -0pi -e "$subst" "$tmp/$file"
	if cmp -s "$src/$file" "$tmp/$file"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
		return
	fi
	runs
	rc=$?
	mv_judge "$name" "$rc" "$tmp/run.log" "$tmp/build.log"
}

# The scratch copy must pass before any rule is removed: a harness that
# fails by itself would report every mutant killed.
scratch
if ! runs; then
	echo "the scratch copy fails with no rule removed (see $tmp/run.log)"
	exit 2
fi

mutant "read: an error ends in 0" \
	's/(static int rtw_wx_read32\([\s\S]*?\nexit:\n\trtw_mfree\(ptmp, len \+ 1\);\n\n\treturn )ret;/${1}0;/'
mutant "read: the block freed one byte short" \
	's/\trtw_mfree\(ptmp, len \+ 1\);\n\n\treturn ret;/\trtw_mfree(ptmp, len);\n\n\treturn ret;/'
mutant "wps_start: the int read from user memory at the address it makes" \
	's/\t_rtw_memcpy\(&u32wps_start, extra, sizeof\(u32wps_start\)\);\n/\tif (copy_from_user((void *) &u32wps_start, pdata->pointer, 4))\n\t\tu32wps_start = *extra;\n/'
mutant "wps_start: the int's low byte only" \
	's/\t_rtw_memcpy\(&u32wps_start, extra, sizeof\(u32wps_start\)\);\n/\tu32wps_start = *extra;\n/'
mutant "p2p_set: setDN's answer dropped" \
	's/\t\tret = rtw_p2p_setDN\(dev, info, wrqu, &extra\[6\]\);/\t\trtw_p2p_setDN(dev, info, wrqu, &extra[6]);/'
mutant "p2p_set: invite's answer dropped" \
	's/\t\tret = rtw_p2p_invite_req\(dev, info, wrqu, &extra\[7\]\);/\t\trtw_p2p_invite_req(dev, info, wrqu, &extra[7]);/'
mutant "test: a parameter error frees the block one byte short" \
	's/(\t\trtw_mfree\(pbuf, len) \+ 1\);(\n\t\tRTW_INFO\("%s: parameter error\(level 1\)!)/$1);$2/'
mutant "test: the h2c parameter error frees the block one byte short" \
	's/(\t\t\trtw_mfree\(pbuf, len) \+ 1\);(\n\t\t\tRTW_INFO\("%s: parameter error\(level 2\)!\\n", __func__\);\n\t\t\treturn -EINVAL;\n\t\t\}\n\n\t\tret = rtw_test_h2c_cmd)/$1);$2/'
mutant "test: the end frees the block one byte short" \
	's/free_buf:\n\trtw_mfree\(pbuf, len \+ 1\);/free_buf:\n\trtw_mfree(pbuf, len);/'
mutant "p2p_set: enable's answer dropped" \
	's/\t\tret = rtw_wext_p2p_enable\(/\t\trtw_wext_p2p_enable(/'
mutant "p2p_set: profilefound's answer dropped" \
	's/\t\tret = rtw_p2p_profilefound\(/\t\trtw_p2p_profilefound(/'
mutant "p2p_set: prov_disc's answer dropped" \
	's/\t\tret = rtw_p2p_prov_disc\(/\t\trtw_p2p_prov_disc(/'
mutant "p2p_set: nego's answer dropped" \
	's/\t\tret = rtw_p2p_connect\(/\t\trtw_p2p_connect(/'
mutant "p2p_set: intent's answer dropped" \
	's/\t\tret = rtw_p2p_set_intent\(/\t\trtw_p2p_set_intent(/'
mutant "p2p_set: got_wpsinfo's answer dropped" \
	's/\t\tret = rtw_p2p_got_wpsinfo\(/\t\trtw_p2p_got_wpsinfo(/'
mutant "p2p_set: listen_ch's answer dropped" \
	's/\t\tret = rtw_p2p_set_listen_ch\(/\t\trtw_p2p_set_listen_ch(/'
mutant "p2p_set: op_ch's answer dropped" \
	's/\t\tret = rtw_p2p_set_op_ch\(/\t\trtw_p2p_set_op_ch(/'
mutant "p2p_set: persistent's answer dropped" \
	's/\t\tret = rtw_p2p_set_persistent\(/\t\trtw_p2p_set_persistent(/'
mutant "p2p_set: sa's answer dropped" \
	's/\t\t\tret = rtw_p2p_set_sa\(/\t\t\trtw_p2p_set_sa(/'
mutant "p2p_set: pc's answer dropped" \
	's/\t\t\tret = rtw_p2p_set_pc\(/\t\t\trtw_p2p_set_pc(/'
mutant "p2p_set: wfd_type's answer dropped" \
	's/\t\t\tret = rtw_p2p_set_wfd_device_type\(/\t\t\trtw_p2p_set_wfd_device_type(/'
mutant "p2p_set: wfd_enable's answer dropped" \
	's/\t\t\tret = rtw_p2p_set_wfd_enable\(/\t\t\trtw_p2p_set_wfd_enable(/'
mutant "p2p_set: driver_iface's answer dropped" \
	's/\t\t\tret = rtw_p2p_set_driver_iface\(/\t\t\trtw_p2p_set_driver_iface(/'
mutant "intent: a value over 15 taken as success" \
	's/(rtw_p2p_set_intent\([\s\S]*?\t\tret = )-EINVAL;/${1}0;/'
mutant "listen_ch: a channel other than 1, 6, 11 taken as success" \
	's/(rtw_p2p_set_listen_ch\([\s\S]*?\t\tret = )-EINVAL;/${1}0;/'
mutant "op_ch: channel 0 taken as success" \
	's/(rtw_p2p_set_op_ch\([\s\S]*?\t\tret = )-EINVAL;/${1}0;/'
mutant "profilefound: a full table taken as success" \
	's/\t\t\t\tret = -ENOSPC;/\t\t\t\tret = 0;/'
mutant "profilefound: P2P off taken as success" \
	's/\t\} else \{\n\t\tret = -ENETDOWN;\n\t\}\n/\t}\n/'
mutant "priv_set: WoWLAN enable's answer dropped" \
	's/\t\treturn rtw_wowlan_ctrl\(dev, info, wdata, extra\);/\t\trtw_wowlan_ctrl(dev, info, wdata, extra);\n\t\tbreak;/'
mutant "priv_set: the WoWLAN pattern's answer dropped" \
	's/\t\treturn rtw_wowlan_set_pattern\(dev, info, wdata, extra\);/\t\trtw_wowlan_set_pattern(dev, info, wdata, extra);\n\t\tbreak;/'
mutant "priv_set: AP WoWLAN's answer dropped" \
	's/\t\treturn rtw_ap_wowlan_ctrl\(dev, info, wdata, extra\);/\t\trtw_ap_wowlan_ctrl(dev, info, wdata, extra);\n\t\tbreak;/'
mutant "priv_get: the indirect SDIO read's answer dropped" \
	's/\t\t\t\treturn rtw_mp_sd_iread\(dev, info, wrqu, extra\);/\t\t\t\trtw_mp_sd_iread(dev, info, wrqu, extra);\n\t\t\t\tbreak;/'
mutant "priv_get: the indirect SDIO write's answer dropped" \
	's/\t\t\t\treturn rtw_mp_sd_iwrite\(dev, info, wrqu, extra\);/\t\t\t\trtw_mp_sd_iwrite(dev, info, wrqu, extra);\n\t\t\t\tbreak;/'
mutant "test: a first-word error answered as a fault" \
	's/(parameter error\(level 1\)!\\n", __func__\);\n\t\treturn )-EINVAL;/${1}-EFAULT;/'
mutant "test: an h2c parameter error answered as a fault" \
	's/(parameter error\(level 2\)!\\n", __func__\);\n\t\t\treturn )-EINVAL;(\n\t\t\}\n\n\t\tret = rtw_test_h2c_cmd)/${1}-EFAULT;$2/'
mutant "priv_set: the MP handler's answer dropped" \
	's/\t\treturn rtw_priv_mp_set\(dev, info, wdata, extra\);/\t\trtw_priv_mp_set(dev, info, wdata, extra);\n\t\treturn 0;/'
mutant "priv_set: an MP command in a build without MP done as nothing" \
	's/(rtw_priv_mp_set\(dev, info, wdata, extra\);\n#else\n\t\treturn )-EOPNOTSUPP;/${1}0;/'
mutant "priv_get: the MP handler's answer dropped" \
	's/\t\treturn ret;\n(#else\n\t\treturn -EOPNOTSUPP;\n#endif\n\t\} else \{)/\t\treturn 0;\n$1/'
mutant "priv_get: an MP command in a build without MP done as nothing" \
	's/(\t\treturn ret;\n#else\n\t\treturn )-EOPNOTSUPP;/${1}0;/'

mutant "vendor_ie_set: success answered with sscanf's count" \
	's/(\trtw_vendor_ie_publish\(pmlmepriv, vendor_ie_num, ie, ie_len, vendor_ie_mask\);\n\n\treturn )0;/${1}2;/'
mutant "vendor_ie_set: a clear answered as a fault" \
	's/(Clear vendor_ie_num[^\n]*\n[^\n]*\n\t\treturn )0;/${1}-EFAULT;/'
mutant "vendor_ie_publish: a clear zeroes four times the slot" \
	's/sizeof\(mlme->vendor_ie\[num\]\)\);/sizeof(u32) * WLAN_MAX_VENDOR_IE_LEN);/' core/rtw_mlme.c
mutant "vendor_ie_publish: a clear leaves the element's bytes" \
	's/\t\t_rtw_memset\(mlme->vendor_ie\[num\], 0, sizeof\(mlme->vendor_ie\[num\]\)\);\n//' core/rtw_mlme.c
mutant "vendor_ie_set: a clear never published" \
	's/\t\trtw_vendor_ie_publish\(pmlmepriv, vendor_ie_num, NULL, 0, 0\);\n//'
mutant "vendor_ie_publish: a slot written outside its lock" \
	's/(void rtw_vendor_ie_publish\([^\n]*\n\{\n\t_irqL irqL;\n\n)\t_enter_critical\(&mlme->vendor_ie_lock, &irqL\);\n([\s\S]*?)\t_exit_critical\(&mlme->vendor_ie_lock, &irqL\);\n/$1$2/' core/rtw_mlme.c
mutant "vendor_ie_publish: the length set before the bytes, the bytes after the lock" \
	's/(\t\t_rtw_memcpy\(mlme->vendor_ie\[num\], ie, ie_len\);\n)(\t\tmlme->vendor_ielen\[num\] = ie_len;\n)([\s\S]*?\t_exit_critical\(&mlme->vendor_ie_lock, &irqL\);\n)/$2$3$1/' core/rtw_mlme.c
mutant "vendor_ie_copy: a slot read outside its lock" \
	's/(u32 rtw_vendor_ie_copy\([^\n]*\n\{\n\t_irqL irqL;\n\tu32 len;\n\n)\t_enter_critical\(&mlme->vendor_ie_lock, &irqL\);\n([\s\S]*?)\t_exit_critical\(&mlme->vendor_ie_lock, &irqL\);\n/$1$2/' core/rtw_mlme.c
mutant "vendor_ie_copy: the mask read after the lock" \
	's/(\t\*mask = mlme->vendor_ie_mask\[num\];\n)(\t_exit_critical\(&mlme->vendor_ie_lock, &irqL\);\n)/$2$1/' core/rtw_mlme.c
mutant "vendor_ie_append: the slots read outside their lock" \
	's/(u32 rtw_vendor_ie_append\([^\n]*\n\{\n\t_irqL irqL;\n\tu32 num, len, total = 0;\n\tu32 room = [^\n]*;\n\n)\t_enter_critical\(&mlme->vendor_ie_lock, &irqL\);\n([\s\S]*?)\t_exit_critical\(&mlme->vendor_ie_lock, &irqL\);\n/$1$2/' core/rtw_mlme.c
mutant "vendor_ie_append: a slot for other frames appended" \
	's/if \(len && \(mlme->vendor_ie_mask\[num\] & frame_bit\) && /if (len && /' core/rtw_mlme.c
mutant "vendor_ie_append: the frame pointer left where it was" \
	's/\t\t\t\*pframe \+= len;\n//' core/rtw_mlme.c
mutant "vendor_ie_append: a slot that does not fit appended" \
	's/ && len <= room - total\) \{/) {/' core/rtw_mlme.c
mutant "vendor_ie_append: a slot one byte longer than the room appended" \
	's/ && len <= room - total\) \{/ \&\& len <= room - total + 1) {/' core/rtw_mlme.c
mutant "vendor_ie_append: the slots after one that does not fit left out" \
	's/(\t\t\ttotal \+= len;\n\t\t\})\n/$1 else if (len \&\& (mlme->vendor_ie_mask[num] \& frame_bit)) {\n\t\t\tbreak;\n\t\t}\n/' core/rtw_mlme.c
mutant "vendor_ie_append: a frame past the end gets the whole room" \
	's/u32 room = \*pframe < end \? end - \*pframe : 0;/u32 room = *pframe < end ? end - *pframe : WLAN_MAX_VENDOR_IE_NUM * WLAN_MAX_VENDOR_IE_LEN;/' core/rtw_mlme.c
mutant "build_vendor_ie: the room one byte past the buffer" \
	's/\(u8 \*\)pmgntframe->buf_addr \+ XMIT_EXTBUF_ALLOC_SZ;/(u8 *)pmgntframe->buf_addr + XMIT_EXTBUF_ALLOC_SZ + 1;/' core/rtw_mlme_ext.c
mutant "build_vendor_ie: the room counted from the frame, not its buffer" \
	's/\(u8 \*\)pmgntframe->buf_addr \+ XMIT_EXTBUF_ALLOC_SZ;/*pframe + XMIT_EXTBUF_ALLOC_SZ;/' core/rtw_mlme_ext.c
mutant "build_vendor_ie: the frame bit not handed on" \
	's/\(&padapter->mlmepriv, pframe, end, mgmt_frame_tyte\);/(&padapter->mlmepriv, pframe, end, 0x7f);/' core/rtw_mlme_ext.c
mutant "build_vendor_ie: a beacon given its whole xmit buffer" \
	's/\tif \(mgmt_frame_tyte == WIFI_BEACON_VENDOR_IE_BIT\)\n\t\tend = [^\n]*\n//' core/rtw_mlme_ext.c
mutant "build_vendor_ie: every frame given the beacon's room" \
	's/if \(mgmt_frame_tyte == WIFI_BEACON_VENDOR_IE_BIT\)/if (mgmt_frame_tyte)/' core/rtw_mlme_ext.c
mutant "build_vendor_ie: the beacon's room one byte past MAX_BEACON_LEN" \
	's/MAX_BEACON_LEN - TXDESC_SIZE;/MAX_BEACON_LEN - TXDESC_SIZE + 1;/' core/rtw_mlme_ext.c
mutant "build_vendor_ie: the beacon's TX descriptor left out of MAX_BEACON_LEN" \
	's/MAX_BEACON_LEN - TXDESC_SIZE;/MAX_BEACON_LEN;/' core/rtw_mlme_ext.c
mutant "build_vendor_ie: the beacon's room counted from buf_addr, not its frame" \
	's/buf_addr \+ TXDESC_OFFSET \+ MAX_BEACON_LEN/buf_addr + MAX_BEACON_LEN/' core/rtw_mlme_ext.c
mutant "vendor_ie_set: slot WLAN_MAX_VENDOR_IE_NUM taken" \
	's/if \(vendor_ie_num >= WLAN_MAX_VENDOR_IE_NUM\) \{\n(\t\tRTW_INFO\("\[%s\] Fail, only support)/if (vendor_ie_num > WLAN_MAX_VENDOR_IE_NUM) {\n$1/'
mutant "vendor_ie_set: no such slot answered as a fault" \
	's/(Fail, only support %d vendor ie\\n", __func__ , WLAN_MAX_VENDOR_IE_NUM\);\n\t\treturn )-EINVAL;/${1}-EFAULT;/'
mutant "vendor_ie: a number that is not one taken (kstrtou32's answer dropped)" \
	's/\treturn kstrtou32\(num, base, val\) \? -EINVAL : 0;/\tkstrtou32(num, base, val);\n\treturn 0;/'
mutant "vendor_ie: more digits than the number's buffer copied" \
	's/if \(len == 0 \|\| len >= sizeof\(num\)\)/if (len == 0 || len > sizeof(num))/'
mutant "vendor_ie_set: the slot wrapped by sscanf" \
	's/rtw_vendor_ie_u32\(extra, comma - extra, 10, &vendor_ie_num\)/sscanf(extra, "%u", &vendor_ie_num) != 1/'
mutant "vendor_ie_set: the slot read in hex" \
	's/rtw_vendor_ie_u32\(extra, comma - extra, 10, &vendor_ie_num\)/rtw_vendor_ie_u32(extra, comma - extra, 16, &vendor_ie_num)/'
mutant "vendor_ie_set: the mask wrapped by sscanf" \
	's/rtw_vendor_ie_u32\(mask, \(comma \? comma : hex\) - mask, 16, &vendor_ie_mask\)/sscanf(mask, "%x", &vendor_ie_mask) != 1/'
mutant "vendor_ie_set: the mask read in decimal" \
	's/(rtw_vendor_ie_u32\(mask, \(comma \? comma : hex\) - mask, )16,/${1}10,/'
mutant "vendor_ie_get: the slot wrapped by sscanf" \
	's/rtw_vendor_ie_u32\(\(char \*\)ptmp, strlen\(\(char \*\)ptmp\), 10, &vendor_ie_num\)/sscanf((char *)ptmp, "%u", &vendor_ie_num) != 1/'
mutant "vendor_ie_set: no limit on the element's digits" \
	's/\tif \(hex_len > WLAN_MAX_VENDOR_IE_LEN\) \{/\tif (0) {/'
mutant "vendor_ie_set: a mask over the frames it has taken" \
	's/\tif \(vendor_ie_mask > vendor_ie_mask_max\) \{/\tif (0) {/'
mutant "vendor_ie_set: an odd count of digits taken" \
	's/\tif \(hex_len % 2 != 0\) \{/\tif (0) {/'
mutant "vendor_ie_set: digits that are not hex taken" \
	's/\tif \(hex2bin\(ie, hex, ie_len\)\) \{/\tif (hex2bin(ie, hex, ie_len) && 0) {/'
mutant "vendor_ie_set: an element that is not vendor specific taken" \
	's/ie_len < 2 \|\| ie\[0\] != WLAN_EID_VENDOR_SPECIFIC/ie_len < 2/'
mutant "vendor_ie_set: a length the bytes do not match taken" \
	's/\tif \(ie\[1\] != ie_len - 2\) \{/\tif (0) {/'
mutant "vendor_ie_set: an element with no room for an OUI taken" \
	's/\tif \(ie\[1\] < 3\) \{/\tif (0) {/'
mutant "priv_set: the vendor IE set's answer dropped" \
	's/\t\treturn rtw_vendor_ie_set\(dev, info, wdata, extra\);\n\t\}/\t\trtw_vendor_ie_set(dev, info, wdata, extra);\n\t\tbreak;\n\t}/'
mutant "priv_set: the vendor IE command not ended within its length" \
	's/\t\tif \(ret\)\n\t\t\treturn ret;\n(\t\treturn rtw_vendor_ie_set\()/$1/'
mutant "vendor_ie_get: an error ends in 0" \
	's/(\trtw_mfree\(ptmp, cmdlen \+ 1\);\n\n\treturn )ret;/${1}0;/'
mutant "vendor_ie_get: slot WLAN_MAX_VENDOR_IE_NUM read" \
	's/vendor_ie_num >= WLAN_MAX_VENDOR_IE_NUM\) \{\n\t\tret = -EINVAL;/vendor_ie_num > WLAN_MAX_VENDOR_IE_NUM) {\n\t\tret = -EINVAL;/'
mutant "vendor_ie_get: no such slot answered as a fault" \
	's/(vendor_ie_num >= WLAN_MAX_VENDOR_IE_NUM\) \{\n\t\tret = )-EINVAL;/${1}-EFAULT;/'
mutant "vendor_ie_get: the number read with no terminator after it" \
	's/rtw_zmalloc\(cmdlen \+ 1\)/rtw_zmalloc(cmdlen)/; s/rtw_mfree\(ptmp, cmdlen \+ 1\)/rtw_mfree(ptmp, cmdlen)/'
mutant "vendor_ie_get: the block freed one byte short" \
	's/rtw_mfree\(ptmp, cmdlen \+ 1\)/rtw_mfree(ptmp, cmdlen)/'
mutant "priv_get: the vendor IE get's answer dropped" \
	's/\t\t\t\treturn rtw_vendor_ie_get\(dev, info, wdata, extra\);/\t\t\t\trtw_vendor_ie_get(dev, info, wdata, extra);\n\t\t\t\tbreak;/'
mutant "vendor_ie_get_raw_data: no room kept for the terminator" \
	's/(vendor_ie_num, vendor_ie_mask\) \+ 2 \* ie_len) \+ 1\) \{/$1) {/'
mutant "vendor_ie_get_raw_data: no such slot answered as a fault" \
	's/(\[%s\] only support %d vendor ie\\n", __func__ ,\n\t\t\t\t WLAN_MAX_VENDOR_IE_NUM\);\n\t\treturn )-EINVAL;/${1}-EFAULT;/'
mutant "vendor_ie_get_raw_data: an empty slot answered as a fault" \
	's/\t\treturn -ENODATA;/\t\treturn -EFAULT;/'
mutant "vendor_ie_get_raw_data: a short buffer answered as a fault" \
	's/(buffer size is too small\\n", __func__\);\n\t\treturn )-ENOSPC;/${1}-EFAULT;/'

rm -rf "$tmp"
mv_summary

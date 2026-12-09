#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: take one rule at a time out of a scratch
# copy of ioctl_linux.c, rebuild, and require the test run to fail. A mutant
# that survives means that rule is not tested; a pattern that no longer
# matches the source is an error too, so this list cannot silently rot.
#
# Each entry: name | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
osdep=${OSDEP:-../../os_dep/linux}
file=ioctl_linux.c
tmp=mutant.tmp
fail=0 total=0

runs() {
	make -s OSDEP="$tmp/osdep" GEN="$tmp/gen" OUT="$tmp/t" OUT_MP="$tmp/m" check >"$tmp/run.log" 2>&1
}

mutant() {
	name=$1 subst=$2
	total=$((total + 1))
	rm -rf "$tmp" && mkdir -p "$tmp/osdep" || exit 2
	cp "$osdep/$file" "$tmp/osdep"/
	perl -0pi -e "$subst" "$tmp/osdep/$file"
	if cmp -s "$osdep/$file" "$tmp/osdep/$file"; then
		echo "STALE    $name: the pattern does not match $file"
		fail=$((fail + 1))
		return
	fi
	if runs; then
		echo "SURVIVED $name"
		fail=$((fail + 1))
	else
		echo "killed   $name"
	fi
}

# The scratch copy must pass before any rule is removed: a harness that
# fails by itself would report every mutant killed.
rm -rf "$tmp" && mkdir -p "$tmp/osdep" || exit 2
cp "$osdep/$file" "$tmp/osdep"/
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

echo "$((total - fail)) of $total mutants killed"
rm -rf "$tmp"
[ "$fail" -eq 0 ]

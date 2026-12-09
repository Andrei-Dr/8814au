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
	's/(\t\t\trtw_mfree\(pbuf, len) \+ 1\);(\n\t\t\tRTW_INFO\("%s: parameter error\(level 2\)!\\n", __func__\);\n\t\t\treturn -EFAULT;\n\t\t\}\n\n\t\tret = rtw_test_h2c_cmd)/$1);$2/'
mutant "test: the end frees the block one byte short" \
	's/free_buf:\n\trtw_mfree\(pbuf, len \+ 1\);/free_buf:\n\trtw_mfree(pbuf, len);/'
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

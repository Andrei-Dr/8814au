#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the restart-sites check can fail on the release of a pending
# switch's hold (rtw_csa_hold_release() in core/rtw_wlan_util.c): each entry
# breaks one thing it must hold in a scratch copy of core/, and the check must
# fail with its message. The unchanged copy must pass first.
#
# Each entry: name | perl substitution applied to core/rtw_wlan_util.c.
set -u
cd "$(dirname "$0")" || exit 2
core=${CORE:-../../core}
f=rtw_wlan_util.c
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
trap 'rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
fail=0 total=0

fresh() {
	rm -rf "$tmp/core" && mkdir "$tmp/core" && cp "$core"/*.c "$tmp/core"/ || exit 2
}

fresh
if ! make -s restart-sites CORE="$tmp/core" >"$tmp/run.log" 2>&1; then
	echo "the unchanged copy fails restart-sites:"; cat "$tmp/run.log"; exit 2
fi

neg() {
	name=$1 subst=$2
	total=$((total + 1))
	fresh
	perl -0pi -e "$subst" "$tmp/core/$f"
	if cmp -s "$core/$f" "$tmp/core/$f"; then
		echo "STALE    $name: the pattern does not match $f"; fail=$((fail + 1)); return
	fi
	if make -s restart-sites CORE="$tmp/core" >"$tmp/run.log" 2>&1; then
		echo "SURVIVED $name"; fail=$((fail + 1))
	elif line=$(grep -m1 '^restart-sites: ' "$tmp/run.log"); then
		echo "killed   $name: $(printf '%s' "$line" | cut -c1-90)"
	else
		echo "NOLINE   $name: the check failed without its message"; fail=$((fail + 1))
	fi
}

neg "the switch's feed does not start the queue after letting go" \
	's/\n\tif \(kick\)\n\t\trtw_mi_os_xmit_schedule\(padapter\);\n(\tif \(op\.act\))/\n$1/'
neg "the end of a pending switch does not start the queue after letting go" \
	's/\n\n\tif \(kick\)\n\t\trtw_mi_os_xmit_schedule\(padapter\);\n\}\n#endif \/\* CONFIG_DFS \*\//\n}\n#endif \/* CONFIG_DFS *\//'
neg "the queue is started under the lock" \
	's/(\tkick = rtw_csa_hold_release\(adapter_to_rfctl[^\n]*\n)(\t_exit_critical_bh\(&pmlmepriv->lock, &irqL\);\n)\n(\tif \(kick\)\n\t\trtw_mi_os_xmit_schedule\(padapter\);\n)/$1$3$2/'
neg "the release lets go and tells no one" \
	's/(\t\trfctl->csa_ch = 0;\n\t\t)return 1;/${1}return 0;/'
neg "the release lets go of a hold that is not its own" \
	's/(\t\treturn 1;\n\t\}\n)\treturn 0;/$1\trfctl->csa_ch = 0;\n\treturn 0;/'
neg "a way out between letting go and starting the queue" \
	's/(\tkick = rtw_csa_hold_release\(rfctl, op\.release\);\n)/$1\tif (op.act_owned)\n\t\treturn;\n/'
neg "a release whose answer is dropped" \
	's/\tkick = (rtw_csa_hold_release\(adapter_to_rfctl)/\tkick = 0;\n\t$1/'

echo "$((total - fail)) of $total restart-sites negatives caught"
[ "$fail" = 0 ]

#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Fail when a *.c or *.h file of the driver prints an SSID buffer with a plain
# "%s" (audit.pl says which buffers and why: they hold up to 32 bytes and no
# terminator, so "%s" reads on into the fields behind them). Files under
# tools/ do not count.
#
#   sh audit.sh              the audit of the tree (ROOT, default ../..)
#   sh audit.sh --selftest   the negative tests: each case below, alone in a
#                            scratch file, must fail the audit or pass it as
#                            it says
set -u
LC_ALL=C
export LC_ALL

here=$(cd "$(dirname "$0")" && pwd) || exit 2

audit() {
	(cd "$1" && find . \( -path ./tools -o -name .git \) -prune -o \
		-type f \( -name '*.c' -o -name '*.h' \) -print | sed 's|^\./||' | sort |
		xargs perl "$here/audit.pl")
}

if [ "${1-}" != "--selftest" ]; then
	if ! audit "${ROOT:-$here/../..}"; then
		echo "ssid-print-audit: the calls above print an SSID buffer with \"%s\"; print it by its length, \"%.*s\""
		exit 1
	fi
	echo "ssid-print-audit: no SSID buffer printed with \"%s\""
	exit 0
fi

tmp=$(mktemp -d "${TMPDIR:-/tmp}/ssid-print-audit.XXXXXX") || exit 2
trap 'rm -rf "$tmp"' EXIT
fails=0
n=0

# case <fail|pass> <name> <C source>
case_() {
	n=$((n + 1))
	mkdir -p "$tmp/$n/core" && printf '%s\n' "$3" > "$tmp/$n/core/x.c"
	if audit "$tmp/$n" > "$tmp/$n.out" 2>&1; then got=pass; else got=fail; fi
	if [ "$got" != "$1" ]; then
		echo "ssid-print-audit selftest: $2: expected $1, got $got"
		sed 's/^/  /' "$tmp/$n.out"
		fails=$((fails + 1))
	fi
}

case_ fail 'NDIS SSID by %s' 'void f(void) { RTW_INFO("RM: Found %d matched %s\n", n, prm->q.opt.bcn.ssid.Ssid); }'
case_ fail 'NDIS SSID by %s through a pointer' 'void f(void) { RTW_PRINT("set ssid [%s] fw_state=0x%08x\n", ssid->Ssid, s); }'
case_ fail 'SSID after a MAC_FMT' 'void f(void) { RTW_INFO("ch %u " MAC_FMT " %s\n", ch, MAC_ARG(a), pbss->Ssid.Ssid); }'
case_ fail 'SSID after a FUNC_ADPT_FMT' 'void f(void) { RTW_INFO(FUNC_ADPT_FMT" %s,%d\n", FUNC_ADPT_ARG(a), pbss->Ssid.Ssid, l); }'
case_ fail 'SSID after a "*" width' 'void f(void) { RTW_PRINT_SEL(m, "%-*s = %s\n", w, "BSSID", cur->network.Ssid.Ssid); }'
case_ fail 'SSID behind a cast' 'void f(void) { sprintf(ext, "%s rssi %d", (char *)pcur->network.Ssid.Ssid, r); }'
case_ fail 'SSID in a ternary' 'void f(void) { RTW_PRINT_SEL(m, "%s\n", mesh ? n->mesh_id.Ssid : n->Ssid.Ssid); }'
case_ fail 'P2P group ID SSID' 'void f(void) { sprintf(extra, "%s", pwdinfo->groupid_info.ssid); }'
case_ fail 'iw_scan_req essid' 'void f(void) { RTW_INFO("ssid=%s, len=%d\n", req->essid, req->essid_len); }'
case_ fail 'cfg80211 scan request SSID' 'void f(void) { RTW_INFO("ssid=%s, len=%d\n", ssids[i].ssid, ssids[i].ssid_len); }'
case_ fail 'cfg80211 AP settings SSID' 'void f(void) { RTW_INFO("(%s,%zu)\n", settings->ssid, settings->ssid_len); }'
case_ fail 'cfg80211 mesh ID' 'void f(void) { RTW_PRINT_SEL(sel, "mesh_id:\"%s\", len:%u\n", setup->mesh_id, setup->mesh_id_len); }'
case_ fail 'call spread over lines' 'void f(void)
{
	snprintf(buf, sz,
		"%s"
		" %d",
		bss->Ssid.Ssid, 1);
}'
case_ fail 'more conversions than arguments' 'void f(void) { RTW_INFO("%s %s\n", a); }'
case_ pass 'SSID by its length' 'void f(void) { RTW_INFO("RM: Found %d matched %.*s\n", n, (int)p->ssid.SsidLength, p->ssid.Ssid); }'
case_ pass 'SSID with a fixed precision' 'void f(void) { RTW_INFO("%.32s\n", bss->Ssid.Ssid); }'
case_ pass 'SSID length by %d' 'void f(void) { RTW_INFO("%s len %d\n", __func__, bss->Ssid.SsidLength); }'
case_ pass 'a terminated local ssid' 'void f(void) { RTW_INFO("%s\n", ssid); }'
case_ pass 'in a comment' 'void f(void) { /* RTW_INFO("%s\n", bss->Ssid.Ssid); */ }'
case_ pass 'under #if 0' '#if 0
void f(void) { RTW_INFO("%s\n", bss->Ssid.Ssid); }
#endif'
case_ pass 'a conditional FMT macro with its own comma' 'void f(void) { RTW_INFO("%s: x=%d"LPS_1T1R_FMT"\n", __func__, x LPS_1T1R_ARG); }'

# the tree itself, with one of its sites put back to "%s": the beacon
# report's SSID in retrieve_scan_result()
n=$((n + 1))
root=${ROOT:-$here/../..}
mkdir -p "$tmp/$n/core"
if ! perl -0pe '$c = s/(matched )%\.\*s(\\n", matched_network,\s*)\(int\)prm->q\.opt\.bcn\.ssid\.SsidLength, /$1%s$2/; END { exit($c == 1 ? 0 : 1) }' \
	"$root/core/rtw_rm.c" > "$tmp/$n/core/rtw_rm.c"; then
	echo "ssid-print-audit selftest: the retrieve_scan_result() SSID print is not in core/rtw_rm.c as this test knows it"
	fails=$((fails + 1))
elif audit "$tmp/$n" > "$tmp/$n.out" 2>&1; then
	echo "ssid-print-audit selftest: core/rtw_rm.c with its beacon report SSID put back to \"%s\": expected fail, got pass"
	fails=$((fails + 1))
fi

if [ "$fails" -ne 0 ]; then
	echo "ssid-print-audit selftest: $fails of $n cases wrong"
	exit 1
fi
echo "ssid-print-audit selftest: $n of $n cases right"

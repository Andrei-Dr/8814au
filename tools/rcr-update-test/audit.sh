#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Fail when the driver's copy of the receive configuration register
# (hal->ReceiveConfig, which main.c tests the functions of) can fall out of
# step with the register: every line of code in core/, os_dep/, hal/ and
# include/ that writes REG_RCR (by its name, 0x608 or phydm's R_0x608) or
# assigns the copy, by file and function, must be one of the known ones:
#   - hw_var_rcr_config() (hal/hal_com.c), the HW_VAR_RCR write, which keeps
#     the copy;
#   - not in the module's build, each with why the copy holds:
#     core/rtw_mp.c (CONFIG_MP_INCLUDED): SetPacketRx() sets the copy and
#     writes it, MPT_InitializeAdapter() writes 0 before it;
#     core/efuse/rtw_efuse.c: an eFuse write saves the register, writes 1
#     (efuse_PreUpdateAction()) and puts the saved value back
#     (efuse_PostUpdateAction()) (MP and the
#     iwpriv eFuse requests);
#     os_dep/linux/ioctl_mp.c (CONFIG_MP_INCLUDED);
#     hal/hal_com.c rtw_reset_mac_rx_counters(): other chips only;
#     hal/phydm/phydm_soml.c, phydm_antdiv.c: CONFIG_ADAPTIVE_SOML (not for
#     the 8814A) and the EVM antenna diversity (CONFIG_ANTENNA_DIVERSITY off).
# The chips' own directories other than the 8814A's are not read.
#
#   sh audit.sh               audit the tree (ROOT, default ../..)
#   sh audit.sh --selftest    each negative test must fail the audit
set -u
LC_ALL=C
export LC_ALL

here=$(cd "$(dirname "$0")" && pwd) || exit 2

audit() {
	root=$1
	want="core/efuse/rtw_efuse.c:efuse_PreUpdateAction core/efuse/rtw_efuse.c:efuse_PostUpdateAction core/rtw_mp.c:MPT_InitializeAdapter core/rtw_mp.c:SetPacketRx core/rtw_mp.c:SetPacketRx core/rtw_mp.c:SetPacketRx core/rtw_mp.c:SetPacketRx core/rtw_mp.c:SetPacketRx core/rtw_mp.c:SetPacketRx core/rtw_mp.c:SetPacketRx core/rtw_mp.c:SetPacketRx core/rtw_mp.c:SetPacketRx core/rtw_mp.c:SetPacketRx hal/hal_com.c:hw_var_rcr_config hal/hal_com.c:hw_var_rcr_config hal/hal_com.c:rtw_reset_mac_rx_counters hal/phydm/phydm_antdiv.c:odm_evm_fast_ant_reset hal/phydm/phydm_antdiv.c:odm_evm_enhance_ant_div hal/phydm/phydm_antdiv.c:odm_evm_enhance_ant_div hal/phydm/phydm_soml.c:phydm_adsl_init_state hal/phydm/phydm_soml.c:phydm_adsl_decision_state os_dep/linux/ioctl_mp.c:_rtw_mp_arx "
	got=$(find "$root/core" "$root/os_dep" "$root/hal" "$root/include" -name '*.[ch]' 2>/dev/null |
		grep -Ev '/hal/(rtl8[0-9]+[a-z]*|phydm/rtl8[0-9]+[a-z]*|phydm/halrf/rtl8[0-9]+[a-z]*|halmac)/' |
		grep -Ev '/hal/(phydm/(halrf/)?)?rtl8814a/' | sort | while read -r f; do
		awk -v f="${f#"$root"/}" '
		     /^[A-Za-z_][A-Za-z0-9_ \t*]*\(/ && !/;[ \t]*$/ { s = $0; sub(/\(.*/, "", s); n = split(s, w, /[ \t*]+/); fn = w[n] }
		     /^}/ { fn = "" }
		     /^[ \t]*(\/\*|\*)/ { next }
		     (/(REG_RCR|R_0x608|0x0?608)[^0-9A-Za-z_]/ && /(write(8|16|32)|_set_mac_reg|EFIOWrite)/) ||
		     /ReceiveConfig[ \t]*([|&]?=[^=])/ { print f ":" (fn == "" ? "-" : fn) }' "$f"
	done | tr '\n' ' ')
	[ "$got" = "$want" ] || {
		echo "REG_RCR or its copy is written in a place this audit does not know:"
		echo " got:  $got"
		echo " want: $want"
		return 1
	}
	return 0
}

if [ "${1:-}" != --selftest ]; then
	audit "${ROOT:-$here/../..}" || exit 1
	echo "rcr-update-test audit: every write of REG_RCR and of its copy is a known one"
	exit 0
fi

# negative tests: a scratch copy of one file with a writer added, which the audit must catch
src=$(cd "$here/../.." && pwd) || exit 2
t=$here/audit.tmp
fail=0
neg() {
	rm -rf "$t" && mkdir -p "$t" && (cd "$src" && tar cf - core os_dep hal include) | (cd "$t" && tar xf -) || exit 2
	perl -0pi -e "$3" "$t/$2"
	if cmp -s "$src/$2" "$t/$2"; then
		echo "STALE    $1: the pattern does not match $2"; fail=$((fail + 1)); return
	fi
	# caught only with the audit's own failure line; any other failure is ABORTED and fails the selftest
	out=$(audit "$t" 2>&1); rc=$?
	if [ "$rc" = 0 ]; then
		echo "SURVIVED $1"; fail=$((fail + 1))
	elif printf '%s\n' "$out" | grep -q '^REG_RCR or its copy is written in a place this audit does not know:$'; then
		echo "killed   $1"
	else
		echo "ABORTED  $1 (rc $rc, no failure line of the audit: $(printf '%s\n' "$out" | head -1))"; fail=$((fail + 1))
	fi
}
# the unchanged scratch copy must pass, or every negative test would look caught
rm -rf "$t" && mkdir -p "$t" && (cd "$src" && tar cf - core os_dep hal include) | (cd "$t" && tar xf -) || exit 2
audit "$t" >/dev/null 2>&1 || { echo "the unchanged scratch copy fails the audit"; rm -rf "$t"; exit 2; }
neg "a write of REG_RCR beside HW_VAR_RCR" hal/hal_intf.c 's/(\nuint rtw_hal_init\(_adapter \*padapter\)\n\{\n)/$1\trtw_write32(padapter, REG_RCR, 0);\n/'
neg "a write of 0x608 by its number" core/rtw_cmd.c 's/(\nu8 rtw_setopmode_cmd\(_adapter  \*adapter, NDIS_802_11_NETWORK_INFRASTRUCTURE networktype, u8 flags\)\n\{\n)/$1\trtw_write16(adapter, 0x608, 0);\n/'
neg "a write of the copy outside hw_var_rcr_config()" hal/hal_com.c 's/(\tif \(rcr\)\n\t\t\*rcr = v32;\n)/$1\tGET_HAL_DATA(adapter)->ReceiveConfig = v32;\n/'
neg "the copy changed bit by bit" hal/hal_com.c 's/(\trcr \|= add;\n)/$1\thal->ReceiveConfig |= add;\n/'
neg "a phydm write of R_0x608 in a new place" hal/phydm/phydm_dig.c 's/(\nvoid phydm_write_dig_reg\([^\n]*\n\{\n)/$1\todm_set_mac_reg(dm, R_0x608, BIT(8), 1);\n/'
rm -rf "$t"
[ "$fail" -eq 0 ] && echo "rcr-update-test audit: every negative test fails the audit"
[ "$fail" -eq 0 ]

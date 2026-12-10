#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# The PMKSA cache is read and written under security_key_mutex only, and a
# join decides every step by its one copy of the cache (rtw_pmksa.h). The
# lock is a spinlock: nothing that runs while it is held takes it again.
# These checks read the driver's source; each failure names the rule it
# found broken. Usage: wiring.sh [source root, default ../..]
set -u
cd "$(dirname "$0")" || exit 2
root=${1:-../..}
fail=0

no() {
	echo "wiring: $1"
	fail=1
}

# 1. PMKIDList and join_pmksa are touched only inside the wrappers in
#    rtw_mlme.c, between taking security_key_mutex and letting it go. Outside
#    them a line may name PMKIDList only to keep it out of a zeroing
#    (RTW_SEC_KEEP) or in a comment.
for f in $(find "$root/core" "$root/os_dep" "$root/hal" "$root/platform" -name '*.c' 2>/dev/null) ; do
	case $f in */core/rtw_mlme.c) continue ;; esac
	awk -v f="$f" '
		/^[ \t]*(\/\*|\*)/ { next }
		/PMKIDList|[.>]join_pmksa([^_]|$)/ && !/RTW_SEC_KEEP\(PMKIDList\)/ { print f ":" FNR ": " $0; bad = 1 }
		END { exit bad }' "$f" || no "the PMKSA cache or a join copy touched outside the locked wrappers (above)"
done
awk '
	/^[ \t]*(\/\*|\*)/ { next }
	/_enter_critical_bh\(&adapter->security_key_mutex, &irqL\);/ { held = 1; next }
	/_exit_critical_bh\(&adapter->security_key_mutex, &irqL\);/ { held = 0; next }
	/PMKIDList|[.>]join_pmksa([^_]|$)/ { n++; if (!held) { print "rtw_mlme.c:" FNR ": " $0; bad = 1 } }
	END { exit bad || n < 6 }' "$root/core/rtw_mlme.c" ||
	no "rtw_mlme.c touches the PMKSA cache or the join copy without security_key_mutex (or the wrappers are gone)"

# 2. Every zeroing of the security state keeps the cache out of it: what
#    empties the cache is rtw_sec_pmksa_flush(), under the lock.
for f in "$root/core/rtw_ap.c" "$root/os_dep/linux/mlme_linux.c"; do
	awk '
		/^[a-z].*\(/ { fn = $0; keep = 0 }
		/RTW_SEC_KEEP\(PMKIDList\)/ { keep = 1 }
		/rtw_zero_keep\((&padapter->securitypriv|sec), / { n++; if (!keep) { print fn; bad = 1 } }
		END { exit bad || n < 1 }' "$f" ||
		no "a zeroing of the security state in $f writes the PMKSA cache without its lock"
done
awk '/^void stop_ap_mode\(/ { p = 1 } p && /rtw_sec_pmksa_flush\(padapter\);/ { fl = 1 }
	p && /rtw_zero_keep\(&padapter->securitypriv/ { ok = fl; exit } END { exit !ok }' "$root/core/rtw_ap.c" ||
	no "stop_ap_mode() does not empty the PMKSA cache under its lock before it zeroes the security state"

# 3. A join takes its copy before its RSN element is built from it.
awk '/^u8 rtw_joinbss_cmd\(/ { p = 1 }
	p && /^\trtw_join_pmksa_take\(padapter, pnetwork->network\.MacAddress\);$/ { t = 1 }
	p && /rtw_restruct_sec_ie\(/ { ok = t; exit } END { exit !ok }' "$root/core/rtw_cmd.c" ||
	no "rtw_joinbss_cmd() does not take the join's copy of the PMKSA cache before rtw_restruct_sec_ie()"

# 4. The steps of a join ask the join's copy, never the cache.
chk_join() {
	file=$1 fn=$2
	awk -v fn="$fn" '
		!/;$/ && (index($0, "void " fn "(") == 1 || index($0, "unsigned int " fn "(") == 1 || index($0, "sint " fn "(") == 1) { p = 1 }
		p && /rtw_join_pmksa_get\(/ { g++ }
		p && /rtw_sec_pmksa_cached\(|rtw_pmksa_find\(|rtw_pmksa_snap_get\(/ { bad = 1 }
		p && /^}/ { exit }
		END { exit !(g == 1 && !bad) }' "$file" ||
		no "$fn() does not decide by the join's copy of the PMKSA cache (rtw_join_pmksa_get(), once)"
}
chk_join "$root/core/rtw_mlme.c" rtw_restruct_sec_ie
chk_join "$root/core/rtw_mlme_ext.c" start_clnt_auth
chk_join "$root/core/rtw_mlme_ext.c" _issue_assocreq
# The authentication frames a join receives go by what start_clnt_auth()
# decided from the join's copy (extauth_asked), not by another look.
awk '
	index($0, "unsigned int OnAuthClient(") == 1 { p = 1 }
	p && /rtw_join_pmksa_get\(|rtw_sec_pmksa_cached\(|rtw_pmksa_find\(|rtw_pmksa_snap_get\(/ { bad = 1 }
	p && /^}/ { exit }
	END { exit bad }' "$root/core/rtw_mlme_ext.c" ||
	no "OnAuthClient() looks at the PMKSA cache again instead of going by the join's decision (extauth_asked)"

# 5. The unlocked lookup is gone.
if grep -rnE 'rtw_cached_pmkid|SecIsInPMKIDList' "$root/core" "$root/os_dep" "$root/include" "$root/hal" >/dev/null 2>&1; then
	no "the unlocked lookup (rtw_cached_pmkid(), SecIsInPMKIDList()) is still there"
fi

# 6. The lock is a spinlock: nothing called while it is held takes it again,
#    itself or through what it calls (../lock-reach.awk). The wrappers of rule 1
#    take it themselves, so the cache is emptied, read or written from
#    outside every section of the lock.
srcs=$(find "$root/core" "$root/os_dep" "$root/hal" "$root/platform" "$root/include" \( -name '*.c' -o -name '*.h' \) -print 2>/dev/null | sort)
# one awk for the whole tree: xargs would hand a long list over in parts
[ -n "$srcs" ] && awk -v lock=security_key_mutex -v floor=20 -v wrap='^rtw_(sec|join)_pmksa_[a-z_]+$' \
	-f ../strip-comments.awk -f ../lock-reach.awk $srcs 2>&1 >/dev/null ||
	no "security_key_mutex is taken, or may be, by what runs while it is held (above)"

[ "$fail" -eq 0 ] && echo "pmksa wiring: ok"
exit "$fail"

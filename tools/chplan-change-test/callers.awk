# SPDX-License-Identifier: GPL-2.0
#
# The functions of the given C files that reach the function TARGET by direct
# calls (TARGET's callers, their callers, and so on), and which of them
# takes RTNL itself, one line each:
#
#   caller <function>
#   rtnl <function>      a caller whose body names rtnl_lock() or rtnl_trylock()
#
# A function that takes RTNL and calls TARGET would stop the work that takes
# RTNL (cancel_work_sync() in rtw_regd_flags_stop()) with RTNL held: the work
# waits for the lock, the stop waits for the work. Calls through function
# pointers (the ops of cfg80211 and of the net device) are not followed: the
# audit holds the ones that matter (the ops that hold RTNL) by name.
#
# Comments and string contents are cut out first (../strip-comments.awk is
# put in front of this file).
# Every adapter has its own wiphy in this build: RTW_SINGLE_WIPHY is defined
# nowhere (include/drv_types.h tests !defined(RTW_SINGLE_WIPHY) for the built
# side; only the RTD299X_LG and Android platform blocks of the Makefile turn
# RTW_P2P_GROUP_INTERFACE on). So what is under "!defined(RTW_SINGLE_WIPHY)" or
# "ifndef RTW_SINGLE_WIPHY" is built, and what is under "defined(RTW_SINGLE_WIPHY)"
# or "ifdef RTW_SINGLE_WIPHY" is not built and is not looked at (a condition with
# "||" is not read: both branches are).
/^[ \t]*#[ \t]*(if|ifdef|ifndef)[ \t(]/ {
	d++
	kind[d] = ""
	if ($0 !~ /\|\|/) {
		if ($0 ~ /![ \t]*defined[ \t]*\([ \t]*RTW_SINGLE_WIPHY[ \t]*\)/ || $0 ~ /^[ \t]*#[ \t]*ifndef[ \t]+RTW_SINGLE_WIPHY[ \t]*$/)
			kind[d] = "built"
		else if ($0 ~ /defined[ \t]*\([ \t]*RTW_SINGLE_WIPHY[ \t]*\)/ || $0 ~ /^[ \t]*#[ \t]*ifdef[ \t]+RTW_SINGLE_WIPHY[ \t]*$/)
			kind[d] = "single"
	}
	off[d] = kind[d] == "single"
	next
}
/^[ \t]*#[ \t]*(else|elif)/ { if (d > 0 && kind[d] != "") off[d] = (kind[d] == "built"); next }
/^[ \t]*#[ \t]*endif/ { if (d > 0) d--; next }
function skipped(    i) {
	for (i = 1; i <= d; i++)
		if (off[i])
			return 1
	return 0
}
/^[A-Za-z_][A-Za-z0-9_ \t\*]*\(/ && !/;[ \t]*$/ && !/^(if|for|while|switch|return|else)[ \t(]/ && fn == "" {
	fn = $0
	sub(/\(.*/, "", fn)
	sub(/^.*[ \t\*]/, "", fn)
	defined[fn] = 1
	next
}
/^\}/ { fn = ""; next }
fn != "" && !skipped() {
	if ($0 ~ /(^|[^A-Za-z0-9_])rtnl_(try)?lock[ \t]*\(/)
		takes[fn] = 1
	s = $0
	while (match(s, /[A-Za-z_][A-Za-z0-9_]*[ \t]*\(/)) {
		callee = substr(s, RSTART, RLENGTH)
		sub(/[ \t]*\($/, "", callee)
		s = substr(s, RSTART + RLENGTH)
		if (callee != fn)
			calls[callee, fn] = 1
	}
}
END {
	todo[1] = TARGET
	n = 1
	seen[TARGET] = 1
	for (i = 1; i <= n; i++) {
		t = todo[i]
		for (k in calls) {
			split(k, p, SUBSEP)
			if (p[1] == t && !(p[2] in seen) && (p[2] in defined)) {
				seen[p[2]] = 1
				todo[++n] = p[2]
			}
		}
	}
	for (i = 2; i <= n; i++) {
		print "caller", todo[i]
		if (todo[i] in takes)
			print "rtnl", todo[i]
	}
}

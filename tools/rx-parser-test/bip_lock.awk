# SPDX-License-Identifier: GPL-2.0
#
# The management group key (BIP) an interface signs group-addressed robust
# management frames with is read where such a frame is built, in
# rtw_mgmt_xmitframe_coalesce(), which holds security_key_mutex from before
# it asks whether the key is installed until after it has signed. So every
# write of that key's state holds the same lock: the key bytes, its key ID,
# its packet numbers, that it is installed, and the mark of the same-key
# guard (rtw_bip_key_reinstall()). A frame is then signed with one key,
# whole, and carries that key's ID, never zeroes or half of a key being
# replaced.
#
# Run once per function by "make wiring":
#   awk -v fn=<function> -v lock=<lock expression> [-v extra=<text>] -f bip_lock.awk <file>
# fn: the function whose writes are checked; lock: the lock as the function
# names it (padapter->security_key_mutex); extra: one more call that writes
# the state wholesale (rtw_zero_keep(), rtw_shared_key_remove()) and counts
# as a write.
# Passes when the function is found, writes at least once, every write lies
# between an _enter_critical_bh() and an _exit_critical_bh() of the lock,
# and the lock is not left held at the end of the function.

BEGIN {
	enter = "_enter_critical_bh(&" lock ", "
	leave = "_exit_critical_bh(&" lock ", "
}

!p && $0 ~ ("^[a-z].*[ \t*]" fn "\\(") && $0 !~ /;[ \t]*$/ { p = 1; found = 1; next }

p && /^}/ { p = 0; next }

p && index($0, enter) { held++; next }
p && index($0, leave) { held--; next }

p {
	w = 0
	if ($0 ~ /dot11wBIPKey\[/ && $0 !~ /^[ \t]*(\/\*|\*)/)
		w = 1
	if ($0 ~ /dot11wBIPKeyid[ \t]*=[^=]|binstallBIPkey[ \t]*=[^=]|dot11wBIP[rt]xpn\.val[ \t]*=[^=]/)
		w = 1
	if (index($0, "rtw_bip_key_reinstall("))
		w = 1
	if (extra != "" && index($0, extra))
		w = 1
	if (w) {
		writes++
		if (held < 1) {
			printf "bip_lock.awk: %s:%d (%s) writes the management group key without %s held\n", FILENAME, FNR, fn, lock > "/dev/stderr"
			bad = 1
		}
	}
}

END {
	if (!found)
		printf "bip_lock.awk: %s not found in %s\n", fn, FILENAME > "/dev/stderr"
	else if (!writes)
		printf "bip_lock.awk: %s writes no management group key\n", fn > "/dev/stderr"
	else if (held != 0)
		printf "bip_lock.awk: %s leaves %s held\n", fn, lock > "/dev/stderr"
	exit !(found && writes && !bad && held == 0)
}

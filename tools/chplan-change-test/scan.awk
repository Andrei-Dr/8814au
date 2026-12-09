# SPDX-License-Identifier: GPL-2.0
#
# Every function of the given C files that names the adapter's channel set,
# its count, the P2P channel list made from it or the word of its plan
# (struct rf_ctl_t: channel_set, max_chan_nums, channel_list, reg_plan;
# adapter_to_chset()), one line each:
#
#   <file> <function> <state>
#
# state: locked    every such line lies between an enter and an exit of
#                  chset_lock, and nothing in between prints, allocates,
#                  sleeps or takes another lock
#        unlocked  none does
#        mixed     some do, or a locked section does one of those things
#
# A line outside every function (a macro, an initializer) is reported for the
# function "(file-level)", unlocked: nothing says who runs it.
#
# A line that only hands the set to one of the non-occupancy helpers
# (rtw_chset_*non_ocp*(), CH_IS_NON_OCP()) is not counted: without
# CONFIG_DFS_MASTER those are macros that drop their argument, and the audit
# holds that symbol to "not defined". Comments are cut out before a line is
# looked at, so a statement that starts with a dereference is one.
function flush() {
	if (fn != "" && (in_lock_lines + out_lock_lines) > 0) {
		state = "mixed"
		if (out_lock_lines == 0 && !dirty)
			state = "locked"
		else if (in_lock_lines == 0 && !dirty)
			state = "unlocked"
		print last_file, fn, state
	}
	fn = ""; in_lock_lines = 0; out_lock_lines = 0; dirty = 0; locked = 0
}
# the line without its comments; in_comment carries a block comment over lines
function code(s,    out, i, k) {
	out = ""
	while (s != "") {
		if (in_comment) {
			i = index(s, "*/")
			if (!i)
				return out
			s = substr(s, i + 2)
			in_comment = 0
			continue
		}
		i = index(s, "/*")
		k = index(s, "//")
		if (k && (!i || k < i))
			return out substr(s, 1, k - 1)
		if (!i)
			return out s
		out = out substr(s, 1, i - 1)
		s = substr(s, i + 2)
		in_comment = 1
	}
	return out
}
function file_end() {
	flush()
	if (file_level)
		print last_file, "(file-level)", "unlocked"
	file_level = 0
}
FNR == 1 { file_end(); in_comment = 0; last_file = FILENAME }
{ $0 = code($0) }
/^[A-Za-z_][A-Za-z0-9_ \t\*]*\(/ && !/;[ \t]*$/ && !/^(if|for|while|switch|return|else)[ \t(]/ && fn == "" {
	fn = $0
	sub(/\(.*/, "", fn)
	sub(/^.*[ \t\*]/, "", fn)
	next
}
/^\}/ { flush(); next }
/_enter_critical_bh\(&[^,]*chset_lock/ { locked = 1; next }
/_exit_critical_bh\(&[^,]*chset_lock/ { locked = 0; next }
locked && /RTW_INFO|RTW_PRINT|RTW_WARN|RTW_ERR|RTW_DBG|printk|rtw_malloc|rtw_zmalloc|rtw_vmalloc|rtw_mfree|kmalloc|kzalloc|kfree|msleep|rtw_msleep_os|schedule|_enter_critical|mutex_lock|spin_lock|rtnl_lock|rtw_warn_on|WARN_ON/ { dirty = 1 }
/->channel_set[^A-Za-z0-9_]|->max_chan_nums[^A-Za-z0-9_]|adapter_to_chset\(|->channel_list[^A-Za-z0-9_]|->reg_plan[^A-Za-z0-9_]/ {
	if ($0 ~ /non_ocp|NON_OCP/)
		next
	if (fn == "") {
		file_level++
		next
	}
	if (locked)
		in_lock_lines++
	else
		out_lock_lines++
}
END { file_end() }

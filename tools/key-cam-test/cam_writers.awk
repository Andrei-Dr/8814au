# SPDX-License-Identifier: GPL-2.0
#
# Every way a key reaches the security CAM, enumerated: the functions that
# write an entry, and the ones that hand a key to a writer. A group key or a
# WEP default key reaches the CAM only through the set-key command that
# rtw_set_key() builds from what the key ID holds (its own cipher, no command
# for a key ID without a key), a station's and an AP's alike, or through the
# other writers listed here, each for what it is: the removal of a key, the
# station keys, WAPI's table, the wake-up restore of the group key, a debug
# swap.
#
# A call of one of these names from a function that is not listed fails, and
# so does one call more than the list allows from a listed one (one each, the
# swap writes two entries); so does a listed function that no longer calls it
# (a rename or a removal must change this list on purpose). A new direct CAM
# write cannot slip in.
#
# A writer that goes around rtw_set_key() with a group key is listed only
# where no build reaches it: each of its calls stands inside "#ifdef <option>"
# (not in its #else), and include/drv_conf.h stops a build that sets the
# option with an #error right under its own "#ifdef <option>". The wake-up
# restore of the group key the firmware changed (CONFIG_WOWLAN) and a mesh
# peer's group key (CONFIG_RTW_MESH) are such writers.
#
#   awk -f cam_writers.awk <source files>           check
#   awk -v list=1 -f cam_writers.awk <source files> print the writers found
#
# Calls are read from code lines (comments dropped); a function is the last
# definition that starts in column 0.

function allow(name, file, fnm, max, guard) {
	ok[name, file, fnm] = 1
	mx[name, file, fnm] = max ? max : 1
	listed[name, file, fnm] = 1
	order[++n_ord] = name SUBSEP file SUBSEP fnm
	if (guard != "") {
		gd[name, file, fnm] = guard
		guards[guard] = 1
	}
}

# whether the line being read stands in the "#ifdef <opt>" branch of an enclosing conditional
function under(opt, i) {
	for (i = 1; i <= depth; i++)
		if (!neg[i] && cond[i] ~ ("^[ \t]*#[ \t]*ifdef[ \t]+" opt "[ \t]*$"))
			return 1
	return 0
}

# whether the line being read stands in no conditional but a header's include guard
function in_guard_only(i) {
	for (i = 1; i <= depth; i++)
		if (neg[i] || cond[i] !~ /^[ \t]*#[ \t]*ifndef[ \t]+[A-Za-z0-9_]*_H_*[ \t]*$/)
			return 0
	return 1
}

BEGIN {
	# names matched as words (the rest as calls)
	word["_SetKey_CMD_"] = word["_SetStaKey_CMD_"] = word["HW_VAR_CAM_EMPTY_ENTRY"] = 1

	# the MAC's CAM register: one word of an entry, its content written by register
	names["rtw_sec_write_cam"] = 1
	allow("rtw_sec_write_cam", "hal/hal_com.c", "rtw_sec_write_cam_ent", 2)
	allow("rtw_sec_write_cam", "hal/hal_com.c", "rtw_sec_clr_cam_ent")
	names["REG_CAMWRITE"] = 1
	word["REG_CAMWRITE"] = 1
	allow("REG_CAMWRITE", "hal/hal_com.c", "rtw_sec_write_cam")
	allow("REG_CAMWRITE", "hal/hal_com.c", "GetHwReg")

	# the MAC's CAM, one entry
	names["rtw_sec_write_cam_ent"] = 1
	allow("rtw_sec_write_cam_ent", "core/rtw_wlan_util.c", "_clear_cam_entry")
	allow("rtw_sec_write_cam_ent", "core/rtw_wlan_util.c", "write_cam")
	allow("rtw_sec_write_cam_ent", "core/rtw_wlan_util.c", "write_cam_from_cache")

	# an entry with its cache: the set-key handlers, WAPI's table, the swap
	names["write_cam"] = 1
	allow("write_cam", "core/rtw_mlme_ext.c", "setkey_hdl")
	allow("write_cam", "core/rtw_mlme_ext.c", "set_stakey_hdl")
	allow("write_cam", "core/rtw_wapi.c", "WapiWriteOneCamEntry")
	allow("write_cam", "core/rtw_wlan_util.c", "rtw_sec_cam_swap", 2)

	# an entry back from its cache (the debug proc file)
	names["write_cam_from_cache"] = 1
	allow("write_cam_from_cache", "os_dep/linux/rtw_proc.c", "proc_set_sec_cam")

	# the group key and WEP default key handler: the request of rtw_set_key(),
	# the wake-up restore of the group key the firmware changed (no build has it)
	names["setkey_hdl"] = 1
	allow("setkey_hdl", "core/rtw_mlme.c", "rtw_set_key")
	allow("setkey_hdl", "hal/hal_com.c", "rtw_hal_update_gtk_offload_info", 1, "CONFIG_WOWLAN")

	# the command that carries a group key or WEP default key to that handler:
	# rtw_set_key() (an AP's keys too: it builds no command of its own), the
	# removal
	names["_SetKey_CMD_"] = 1
	allow("_SetKey_CMD_", "core/rtw_mlme.c", "rtw_set_key")
	allow("_SetKey_CMD_", "core/rtw_mlme.c", "rtw_shared_key_cam_remove_cmd")
	allow("_SetKey_CMD_", "core/rtw_cmd.c", "rtw_cmd_not_run")

	# the station key handler (pairwise keys, and the AP's per-station keys)
	names["set_stakey_hdl"] = 1
	allow("set_stakey_hdl", "core/rtw_mlme_ext.c", "setkey_hdl")
	allow("set_stakey_hdl", "core/rtw_mlme_ext.c", "rtw_ap_wep_pk_setting")
	allow("set_stakey_hdl", "core/rtw_cmd.c", "rtw_setstakey_cmd")

	# the command that carries a station key to it
	names["_SetStaKey_CMD_"] = 1
	allow("_SetStaKey_CMD_", "core/rtw_ap.c", "ap_set_sta_key")
	allow("_SetStaKey_CMD_", "core/rtw_cmd.c", "rtw_setstakey_cmd")
	allow("_SetStaKey_CMD_", "core/rtw_cmd.c", "rtw_setstakey_cmd_session")
	allow("_SetStaKey_CMD_", "core/rtw_cmd.c", "rtw_clearstakey_cmd")
	allow("_SetStaKey_CMD_", "core/rtw_cmd.c", "rtw_cmd_not_run")

	# a group key handed to the station key command: rtw_setstakey_cmd() takes
	# GROUP_KEY, and no caller names it; a mesh peer's group key, which the
	# AP's request hands over (no build has it)
	names["GROUP_KEY"] = 1
	word["GROUP_KEY"] = 1
	allow("GROUP_KEY", "core/rtw_cmd.c", "rtw_setstakey_cmd", 2)
	allow("GROUP_KEY", "include/rtw_cmd.h", "")
	names["rtw_ap_set_sta_key"] = 1
	allow("rtw_ap_set_sta_key", "os_dep/linux/ioctl_cfg80211.c", "rtw_cfg80211_ap_set_encryption", 1, "CONFIG_RTW_MESH")

	# WAPI's own write of one entry, by the hardware variable
	names["HW_VAR_CAM_EMPTY_ENTRY"] = 1
	allow("HW_VAR_CAM_EMPTY_ENTRY", "core/rtw_wapi.c", "CAM_empty_entry")
	allow("HW_VAR_CAM_EMPTY_ENTRY", "hal/hal_com.c", "GetHwReg")
	allow("HW_VAR_CAM_EMPTY_ENTRY", "include/hal_intf.h", "")
}

function relname(f, k) {
	# the path from the source root: core/, hal/, include/, os_dep/, platform/
	k = match(f, /(^|\/)(core|hal|include|os_dep|platform)\//)
	if (k == 0)
		return f
	return substr(f, RSTART + (substr(f, RSTART, 1) == "/" ? 1 : 0))
}

FNR == 1 {
	file = relname(FILENAME)
	curfn = ""
	incom = 0
	depth = 0
	pend = ""
}

{
	line = $0
	# comments: block ones (across lines), then // to the end
	out = ""
	while (length(line)) {
		if (incom) {
			k = index(line, "*/")
			if (!k) { line = ""; break }
			line = substr(line, k + 2)
			incom = 0
			continue
		}
		a = index(line, "/*")
		b = index(line, "//")
		if (b && (!a || b < a)) {
			out = out substr(line, 1, b - 1)
			line = ""
			break
		}
		if (a) {
			out = out substr(line, 1, a - 1)
			line = substr(line, a + 2)
			incom = 1
			continue
		}
		out = out line
		line = ""
	}
	code = out
}

# include/drv_conf.h: an option whose "#ifdef" (inside the include guard alone) is followed by an #error stops every
# build that sets it
pend != "" && code ~ /[^ \t]/ {
	if (code ~ /^[ \t]*#[ \t]*error[ \t]/)
		stops[pend] = 1
	pend = ""
}
file == "include/drv_conf.h" && in_guard_only() && code ~ /^[ \t]*#[ \t]*ifdef[ \t]+[A-Za-z0-9_]+[ \t]*$/ {
	pend = code
	sub(/^[ \t]*#[ \t]*ifdef[ \t]+/, "", pend)
	sub(/[ \t]*$/, "", pend)
}

# the conditionals the line stands in, and whether in their first branch
code ~ /^[ \t]*#[ \t]*if/ { cond[++depth] = code; neg[depth] = 0; next }
code ~ /^[ \t]*#[ \t]*(else|elif)/ { if (depth) neg[depth] = 1; next }
code ~ /^[ \t]*#[ \t]*endif/ { if (depth) depth--; next }

# a definition or a declaration starts in column 0; its name is what stands
# before the first "(" ; a line with a call at column 0 does not exist
code ~ /^[A-Za-z_]/ && code !~ /^(typedef|struct|enum|union|static_assert)[ \t]/ {
	head = code
	if (head !~ /^#/) {
		p = index(head, "(")
		if (p) {
			head = substr(head, 1, p - 1)
			sub(/[ \t]+$/, "", head)
			sub(/^.*[^A-Za-z0-9_]/, "", head)
			if (head != "" && code !~ /;[ \t]*$/)
				curfn = head
		}
	}
	next
}

code ~ /^}/ { curfn = ""; next }

code ~ /^[ \t]*#[ \t]*(define|undef)/ {
	# an option that drv_conf.h stops a build with is set by no source
	d = code
	sub(/^[ \t]*#[ \t]*define[ \t]+/, "", d)
	sub(/[^A-Za-z0-9_].*$/, "", d)
	if (code ~ /^[ \t]*#[ \t]*define/ && (d in guards)) {
		printf "cam writers: %s:%d: %s is defined: its writes around rtw_set_key() are built\n", file, FNR, d
		bad = 1
	}
	next
}

{
	for (nm in names) {
		re = (nm in word) ? "(^|[^A-Za-z0-9_])" nm "([^A-Za-z0-9_]|$)" : "(^|[^A-Za-z0-9_.>])" nm "[ \t]*[(]"
		if (code ~ re) {
			seen[nm, file, curfn]++
			if (!((nm, file, curfn) in ok)) {
				printf "cam writers: %s:%d: %s is used in %s(), which is not a listed writer\n", file, FNR, nm, (curfn == "" ? "(file scope)" : curfn)
				bad = 1
			} else if (((nm, file, curfn) in gd) && !under(gd[nm, file, curfn])) {
				printf "cam writers: %s:%d: %s in %s() stands outside \"#ifdef %s\": a build reaches this write around rtw_set_key()\n", file, FNR, nm, curfn, gd[nm, file, curfn]
				bad = 1
			}
		}
	}
}

END {
	for (g in guards) {
		if (!(g in stops)) {
			printf "cam writers: include/drv_conf.h no longer stops a build with %s (\"#ifdef %s\", then #error): its writes around rtw_set_key() are built\n", g, g
			bad = 1
		}
	}
	for (i = 1; i <= n_ord; i++) {
		split(order[i], kv, SUBSEP)
		if (((kv[1], kv[2], kv[3]) in seen) && seen[kv[1], kv[2], kv[3]] > mx[kv[1], kv[2], kv[3]]) {
			printf "cam writers: %s uses %s %d times in %s(): the list allows %d: another one is a new write\n", kv[2], kv[1], seen[kv[1], kv[2], kv[3]], kv[3], mx[kv[1], kv[2], kv[3]]
			bad = 1
		} else if (!((kv[1], kv[2], kv[3]) in seen)) {
			printf "cam writers: %s no longer uses %s in %s(): update the list on purpose\n", kv[2], kv[1], kv[3]
			bad = 1
		} else if (list)
			printf "%s %s %s\n", kv[1], kv[2], kv[3]
	}
	exit bad
}

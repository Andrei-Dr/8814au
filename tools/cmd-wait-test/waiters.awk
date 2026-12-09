# SPDX-License-Identifier: GPL-2.0
#
# Every function of the given C files that queues a command with a submit
# context on its stack ("X->sctx = &sctx;" for a struct cmd_obj *X), and how
# it waits. Prints one line per such function:
#   ok <function>                      it waits by rtw_cmd_wait() as it must
#   bad <function> <reason>            it does not
# and "bad <function> context-cleared" for any function that clears the
# context of a command ("X->sctx = NULL;"), which leaves a late command queued;
# rtw_cmd_run_here() is the one that may: the waiter is the command thread,
# which runs the command there (audit.sh pins it).
function flush() {
	if (fn == "")
		return
	if (nnull && fn != "rtw_cmd_run_here")
		print "bad", fn, "context-cleared"
	if (!nsctx)
		return
	if (nsctx != 1) { print "bad", fn, "two-contexts"; return }
	if (nwait != 1) { print "bad", fn, "not-waited-by-rtw_cmd_wait"; return }
	if (wobj != sobj) { print "bad", fn, "waits-for-another-command"; return }
	if (!(wobj in enq)) { print "bad", fn, "not-queued-by-rtw_enqueue_cmd"; return }
	if (cp[enq[wobj]] != wad) { print "bad", fn, "queued-to-another-adapter"; return }
	if (nsw || nmut) { print "bad", fn, "waits-by-hand"; return }
	if (wtb != "&taken_back" && nres != 1) { print "bad", fn, "verdict-not-reported"; return }
	print "ok", fn
}
function reset() {
	nsctx = nwait = nnull = nsw = nmut = nres = 0
	sobj = wobj = wad = wtb = ""
	split("", objs); split("", cp); split("", enq)
}
FNR == 1 { flush(); fn = ""; reset() }
/^[A-Za-z_]/ {
	if ($0 ~ /^(if|else|return|typedef|do|while|for|switch)[^A-Za-z0-9_]/ || $0 ~ /;[ \t]*$/ || $0 !~ /\(/)
		next
	flush()
	reset()
	line = $0
	sub(/\(.*/, "", line)
	fn = ""
	if (match(line, /[A-Za-z_][A-Za-z0-9_]*[ \t]*$/)) {
		fn = substr(line, RSTART, RLENGTH)
		sub(/[ \t]+$/, "", fn)
	}
	next
}
/^[ \t]/ {
	if (fn == "" || $0 ~ /^[ \t]*(\/\*|\*([ \t\/]|$)|\/\/)/)
		next
	line = $0
	while (match(line, /struct cmd_obj[ \t]*\*[ \t]*[A-Za-z_][A-Za-z0-9_]*/)) {
		v = substr(line, RSTART, RLENGTH)
		sub(/.*\*[ \t]*/, "", v)
		objs[v] = 1
		line = substr(line, RSTART + RLENGTH)
	}
	if (match($0, /[A-Za-z_][A-Za-z0-9_]*->sctx = &sctx;/)) {
		v = substr($0, RSTART, RLENGTH); sub(/->.*/, "", v)
		if (v in objs) { nsctx++; sobj = v }
	}
	if (match($0, /[A-Za-z_][A-Za-z0-9_]*->sctx = NULL;/)) {
		v = substr($0, RSTART, RLENGTH); sub(/->.*/, "", v)
		if (v in objs) nnull++
	}
	if (match($0, /struct cmd_priv[ \t]*\*[ \t]*[A-Za-z_][A-Za-z0-9_]*[ \t]*=[ \t]*&\(?[A-Za-z_][A-Za-z0-9_]*->cmdpriv\)?;/)) {
		d = substr($0, RSTART, RLENGTH)
		v = d; sub(/[ \t]*=.*/, "", v); sub(/.*[ \t*]/, "", v)
		a = d; sub(/.*&\(?/, "", a); sub(/->cmdpriv.*/, "", a)
		cp[v] = a
	}
	if (match($0, /rtw_enqueue_cmd\([A-Za-z_][A-Za-z0-9_]*, [A-Za-z_][A-Za-z0-9_]*\)/)) {
		d = substr($0, RSTART + 16, RLENGTH - 17)
		split(d, part, ", ")
		enq[part[2]] = part[1]
	}
	if (match($0, /rtw_cmd_wait\([A-Za-z_][A-Za-z0-9_]*, [A-Za-z_][A-Za-z0-9_]*, &sctx, (NULL|&taken_back)\)/)) {
		d = substr($0, RSTART + 13, RLENGTH - 14)
		split(d, part, ", ")
		wad = part[1]; wobj = part[2]; wtb = part[4]
		nwait++
	}
	if ($0 ~ /^\t+res = rtw_cmd_wait\([^)]*\) == RTW_CMD_MADE \? _SUCCESS : _FAIL;$/)
		nres++
	if ($0 ~ /rtw_sctx_wait\(/)
		nsw++
	if ($0 ~ /sctx_mutex/)
		nmut++
}
END { flush() }

# SPDX-License-Identifier: GPL-2.0
#
# The steps of the RX walk hold, as os_dep/linux/usb_ops_linux.c takes them,
# for the model (model.c): one line per function, "name: step step ...", in
# the order the source has them. Read the source with its comments cut out
# (../strip-comments.awk). A step is a call the hold protocol is made of,
# named after what it does to which bit:
#   SH CH        set_bit / clear_bit of RTW_RX_URB_HOLD
#   SW CW CWP    set_bit / clear_bit_unlock / clear_bit of RTW_RX_URB_WALKING
#   CHU          clear_bit_unlock of RTW_RX_URB_HOLD
#   TW NTW       test_and_set_bit(RTW_RX_URB_WALKING), without and with "!"
#   TH NTH       test_bit(RTW_RX_URB_HOLD), without and with "!"
#   TWK NTWK     test_bit(RTW_RX_URB_WALKING), without and with "!"
#   MB           smp_mb(), smp_mb__after_atomic(): a full barrier where it is
#   MBB          smp_mb__before_atomic(): orders what comes before the next atomic
#   WK           wake_up(&precvpriv->rx_walk_wq)   WKX: a wake of another queue
#   WH           wait_event_hrtimeout(precvpriv->rx_walk_wq, ...)   WTX: another queue
#                WT: wait_event_timeout() of it (bounded in jiffies), WTU: wait_event() (no timeout)
#   BND BNDX     the bound of a wait: RTW_RX_WALK_WAIT_NS; MAX_SCHEDULE_TIMEOUT or KTIME_MAX
# One more line, "usb_rx_walk_bound:", for the #define of RTW_RX_WALK_WAIT_NS:
# BND for (N * NSEC_PER_MSEC) or (N * NSEC_PER_USEC) from above 0 up to 2 ms, BNDL for a
# longer one, BNDX for MAX_SCHEDULE_TIMEOUT or KTIME_MAX, BND? for anything else, nothing
# if the define is gone.
#   WQA NWQA     waitqueue_active(&precvpriv->rx_walk_wq), without and with "!"
#                (wq_has_sleeper(): MB WQA, MB NWQA)   WQX: another queue
#   END          usb_rx_walk_end()
#   DQ QE KK RET skb_dequeue / skb_queue_empty of rx_skb_queue, a kick, return
#   BD BE        local_bh_disable / local_bh_enable
#   SLP          a sleep: rtw_msleep_os(), msleep(), usleep_range()
# Everything else is left out.
BEGIN { want["usb_rx_walk_end"] = want["usb_rx_walk_hold"] = want["usb_rx_walk_release"] = 1
	want["usb_recv_poll"] = want["usb_recv_tasklet"] = 1 }

function arg1(s, i,    t) {
	t = substr(s, i)
	sub(/[,)].*/, "", t)
	return t
}

function bitof(a) {
	if (a ~ /RTW_RX_URB_HOLD/)
		return "H"
	if (a ~ /RTW_RX_URB_WALKING/)
		return "W"
	return "?"
}

function emit(t) { out = out " " t }

function step(id, s, after, neg,    a, b) {
	a = arg1(s, after)
	b = bitof(a)
	if (id == "set_bit") emit(b == "H" ? "SH" : b == "W" ? "SW" : "S?")
	else if (id == "clear_bit") emit(b == "H" ? "CH" : b == "W" ? "CWP" : "C?")
	else if (id == "clear_bit_unlock") emit(b == "W" ? "CW" : b == "H" ? "CHU" : "C?")
	else if (id == "test_and_set_bit") emit((neg ? "N" : "") (b == "W" ? "TW" : "T?"))
	else if (id == "test_bit") emit((neg ? "N" : "") (b == "H" ? "TH" : b == "W" ? "TWK" : "T?"))
	else if (id == "smp_mb" || id == "smp_mb__after_atomic") emit("MB")
	else if (id == "smp_mb__before_atomic") emit("MBB")
	else if (id == "wake_up" || id == "wake_up_all") emit(a ~ /^&precvpriv->rx_walk_wq$/ ? "WK" : "WKX")
	else if (id == "waitqueue_active" || id == "wq_has_sleeper") emit(a ~ /^&precvpriv->rx_walk_wq$/ ? (id == "wq_has_sleeper" ? "MB " : "") (neg ? "N" : "") "WQA" : "WQX")
	else if (id == "wait_event_hrtimeout") emit(a ~ /^precvpriv->rx_walk_wq$/ ? "WH" : "WTX")
	else if (id == "wait_event_timeout") emit(a ~ /^precvpriv->rx_walk_wq$/ ? "WT" : "WTX")
	else if (id == "wait_event") emit(a ~ /^precvpriv->rx_walk_wq$/ ? "WTU" : "WTX")
	else if (id == "usb_rx_walk_end") emit("END")
	else if (id == "skb_dequeue" && a ~ /rx_skb_queue/) emit("DQ")
	else if (id == "skb_queue_empty" && a ~ /rx_skb_queue/) emit("QE")
	else if (id == "usb_rx_kick" || id == "tasklet_schedule" || id == "napi_schedule") emit("KK")
	else if (id == "local_bh_disable") emit("BD")
	else if (id == "local_bh_enable") emit("BE")
	else if (id == "rtw_msleep_os" || id == "msleep" || id == "usleep_range" || id == "rtw_usleep_os") emit("SLP")
}

/^#define[ \t]+RTW_RX_WALK_WAIT_NS[ \t]/ {
	e = $0
	sub(/^#define[ \t]+[A-Za-z_0-9]+[ \t]+/, "", e)
	sub(/[ \t]+$/, "", e)
	if (e ~ /MAX_SCHEDULE_TIMEOUT|KTIME_MAX/)
		bound = "BNDX"
	else if (e ~ /^\([ \t]*[0-9]+[ \t]*\*[ \t]*NSEC_PER_[MU]SEC[ \t]*\)$/) {
		ns = e
		gsub(/[^0-9]/, "", ns)
		ns = (ns + 0) * (e ~ /MSEC/ ? 1000000 : 1000)
		bound = ns <= 0 ? "BND?" : ns <= 2000000 ? "BND" : "BNDL"
	} else
		bound = "BND?"
}
/^#define RTW_RX_URB_HOLD/ { d = 1 }
d && fn == "" && match($0, /^(static )?(void|int|bool) [a-z_]+\(/) {
	name = substr($0, 1, RLENGTH - 1)
	sub(/.* /, "", name)
	if (name in want && $0 !~ /;$/) { fn = name; out = ""; next }
}
fn != "" && /^}/ { print fn ":" out; seen[fn] = 1; fn = ""; next }
fn != "" {
	s = $0
	while (match(s, /[A-Za-z_][A-Za-z_0-9]*/)) {
		id = substr(s, RSTART, RLENGTH)
		pre = substr(s, 1, RSTART - 1)
		rest = substr(s, RSTART + RLENGTH)
		neg = pre ~ /![ \t]*$/
		if (id == "return")
			emit("RET")
		else if (match(rest, /^[ \t]*\(/))
			step(id, rest, RLENGTH + 1, neg)
		else if (id == "RTW_RX_WALK_WAIT_NS")
			emit("BND")
		else if (id == "MAX_SCHEDULE_TIMEOUT" || id == "KTIME_MAX")
			emit("BNDX")
		s = rest
	}
}
# usb_rx_walk_end() is a step of the walks only where they call it (END)
END { print "usb_rx_walk_bound: " bound
      for (f in want) if (!(f in seen)) { if (f == "usb_rx_walk_end") { print f ":"; continue }
		print "extract: no function " f > "/dev/stderr"; bad = 1 }
      exit bad }

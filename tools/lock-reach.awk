# SPDX-License-Identifier: GPL-2.0
#
# A spinlock taken with the bottom halves off: a function that holds it and
# calls one that takes it never comes back, on the CPU it runs on. So nothing
# called between an _enter_critical_bh() and the _exit_critical_bh() of that
# lock takes it, itself or through what it calls, however deep. And where the
# driver takes another lock first and this one inside it (the outer lock),
# nothing called inside a section of this one takes that other lock: two CPUs
# that take the two in both orders wait for each other.
#
# Run over every .c and .h of the driver, behind ../strip-comments.awk in the
# same awk (whose rule cuts the comments out of each line before the rules
# here read it, and prints the line: the caller drops that output, and what
# this file finds goes to stderr):
#   awk -v lock=<member> -v floor=<n> [-v wrap=<regex>] \
#       [-v outer=<regex> -v outer_name=<text> -v outer_floor=<n>] \
#       -f ../strip-comments.awk -f ../lock-reach.awk <files> >/dev/null
#
#   lock         the lock's member name (security_key_mutex, asoc_list_lock);
#                a statement takes it as "[_]enter_critical_bh(&p->lock[, &irqL]);"
#   floor        how many functions take it at least (fewer: the patterns here
#                no longer match the source)
#   wrap         functions that take the lock themselves, whether or not their
#                definition is read (a call of one inside a section fails)
#   outer        a statement that takes the outer lock (a regex, matched
#                against the line); outer_name names it in what is printed;
#                outer_floor is how many functions take it at least
#   cut          calls not followed, "from>to" separated by spaces: each one
#                a call its caller makes only for some values of an argument
#                (report_del_sta_event() runs the event itself only when it
#                is not to queue it), which gate pins
#   gate         "name:n:values" separated by spaces: every call of name
#                passes as its argument n one of values (alternatives with
#                "|", read as an extended regex), the values for which the
#                cut calls are not made. A call that passes anything else
#                (or that does not end on its line) inside a section fails;
#                one outside a section marks its function, and a section
#                that calls a marked function, or reaches one, fails. A gate
#                function passes its own argument on: its calls of gate
#                functions are not checked (its callers are)
#
# It reads the source as text, less what "#if 0" leaves out (up to its
# "#else", "#elif" or "#endif"). A function is a definition that starts in the
# first column, with its "{" in the first column of a later line or behind
# its parameters; a function-like macro is one too. A call is a name followed
# by "(", string contents left out. Functions of the same name in two files
# are one. A call through a pointer cannot be followed, so a section that
# makes one fails: no section does.
#
# Fails on:
# - a section that calls a function which takes the lock, or one that
#   reaches such a function through its own calls (the chain is printed);
# - a section that calls a wrap function;
# - a section that takes the outer lock, or calls a function that takes it
#   or reaches one that does;
# - a section that calls through a pointer;
# - a gate call with another argument in a section, or a section that
#   reaches a function which makes one;
# - the lock taken a second time inside a section, let go outside one, a
#   section still open where its function ends, a section outside a function;
# - the lock named in a statement that is none of the forms read here
#   (taken or let go another way, which the checks above would not see);
# - fewer functions that take the lock, or the outer lock, than the floor.

function calls_of(line, out,    n, id) {
	n = 0
	gsub(/"([^"\\]|\\.)*"/, "\"\"", line)
	while (match(line, /[A-Za-z_][A-Za-z0-9_]*[ \t]*\(/)) {
		id = substr(line, RSTART, RLENGTH)
		sub(/[ \t]*\($/, "", id)
		out[++n] = id
		line = substr(line, RSTART + RLENGTH)
	}
	return n
}

# argument k of the call that starts at the "(" at line[p]; "" when the call
# does not end on the line or has fewer arguments
function arg_of(line, p, k,    d, c, i, a, cur) {
	d = 0
	a = 1
	cur = ""
	for (i = p + 1; i <= length(line); i++) {
		c = substr(line, i, 1)
		if (c == "(" || c == "[" || c == "{")
			d++
		else if (c == ")" || c == "]" || c == "}") {
			if (d == 0) {
				if (a != k)
					return ""
				gsub(/^[ \t]+|[ \t]+$/, "", cur)
				return cur
			}
			d--
		} else if (c == "," && d == 0) {
			if (a == k) {
				gsub(/^[ \t]+|[ \t]+$/, "", cur)
				return cur
			}
			a++
			cur = ""
			continue
		}
		if (a == k)
			cur = cur c
	}
	return ""
}

# the gate calls on a line of from
function gates(from, line,    g, rest, off, v) {
	if (from in gate_n)
		return
	gsub(/"([^"\\]|\\.)*"/, "\"\"", line)
	for (g in gate_n) {
		rest = line
		off = 0
		while (match(rest, "(^|[^A-Za-z0-9_])" g "[ \t]*\\(")) {
			off += RSTART + RLENGTH - 1
			v = arg_of(line, off, gate_n[g])
			rest = substr(line, off + 1)
			if (v ~ gate_ok[g])
				continue
			if (held)
				fail(FILENAME ":" FNR " (" from "): " g "() is called with \"" v "\" as its argument " gate_n[g] " while " lock " is held: the rule does not follow " gate_cuts " only for " gate_vals[g])
			else if (!(from in unsafe))
				unsafe[from] = FILENAME ":" FNR ": " g "() with \"" v "\""
		}
	}
}

function edges(from, line,    n, i, ids) {
	if (gate != "")
		gates(from, line)
	n = calls_of(line, ids)
	for (i = 1; i <= n; i++) {
		if (ids[i] != from && !((from SUBSEP ids[i]) in seen) && !((from SUBSEP ids[i]) in cutset)) {
			seen[from SUBSEP ids[i]] = 1
			callers[ids[i]] = callers[ids[i]] " " from
		}
	}
}

function gate_list(    g, s) {
	s = ""
	for (g in gate_n)
		s = s (s == "" ? "" : ", ") g "() argument " gate_n[g] " " gate_vals[g]
	return s
}

function fail(msg) {
	print "lock-reach.awk: " msg > "/dev/stderr"
	bad = 1
}

function function_ends() {
	if (held)
		fail(held_at " (" held_fn "): " lock " is still held where the function ends")
	held = 0
	body = 0
	fn = ""
}

# every function that reaches one of set (a function's own name included),
# with its next step on the way there in step[]
function reach_of(set, r, step,    qh, qt, q, t, u, n, i, c) {
	qh = 1
	qt = 0
	for (t in set) {
		r[t] = 1
		q[++qt] = t
	}
	while (qh <= qt) {
		u = q[qh++]
		n = split(callers[u], c, " ")
		for (i = 1; i <= n; i++) {
			if (!(c[i] in r)) {
				r[c[i]] = 1
				step[c[i]] = u
				q[++qt] = c[i]
			}
		}
	}
}

function chain(id, step,    path, v) {
	path = id
	for (v = id; v in step; v = step[v])
		path = path "() -> " step[v]
	last = v
	return path
}

BEGIN {
	if (lock !~ /^[A-Za-z_][A-Za-z0-9_]*$/) {
		print "lock-reach.awk: no lock given (-v lock=<member name>)" > "/dev/stderr"
		nolock = 1
		exit 2
	}
	named = "(^|[^A-Za-z0-9_])" lock "([^A-Za-z0-9_]|$)"
	take = "^[ \t]*_?enter_critical_bh\\(&[A-Za-z_][A-Za-z0-9_]*->" lock "(, &[A-Za-z_][A-Za-z0-9_]*)?\\);$"
	give = "^[ \t]*_?exit_critical_bh\\(&[A-Za-z_][A-Za-z0-9_]*->" lock "(, &[A-Za-z_][A-Za-z0-9_]*)?\\);$"
	other = "^[ \t]*_rtw_spinlock_(init|free)\\(&[A-Za-z_][A-Za-z0-9_]*->" lock "\\);$|^[ \t]*_lock[ \t]+" lock ";$"
	if (outer_name == "")
		outer_name = "the outer lock"
	n = split(cut, cw, " ")
	for (i = 1; i <= n; i++) {
		if (split(cw[i], cp, ">") != 2 || cp[1] !~ /^[A-Za-z_][A-Za-z0-9_]*$/ || cp[2] !~ /^[A-Za-z_][A-Za-z0-9_]*$/) {
			print "lock-reach.awk: a cut is \"from>to\": " cw[i] > "/dev/stderr"
			nolock = 1
			exit 2
		}
		cutset[cp[1] SUBSEP cp[2]] = 1
		gate_cuts = gate_cuts (gate_cuts == "" ? "" : ", ") cp[1] "() -> " cp[2] "()"
	}
	n = split(gate, gw, " ")
	for (i = 1; i <= n; i++) {
		if (split(gw[i], gp, ":") != 3 || gp[1] !~ /^[A-Za-z_][A-Za-z0-9_]*$/ || gp[2] !~ /^[1-9]$/ || gp[3] == "") {
			print "lock-reach.awk: a gate is \"name:n:values\": " gw[i] > "/dev/stderr"
			nolock = 1
			exit 2
		}
		gate_n[gp[1]] = gp[2]
		gate_ok[gp[1]] = "^(" gp[3] ")$"
		gate_vals[gp[1]] = gp[3]
	}
	if ((cut == "") != (gate == "")) {
		print "lock-reach.awk: a cut needs a gate, and a gate a cut" > "/dev/stderr"
		nolock = 1
		exit 2
	}
}

FNR == 1 {
	function_ends()
	mac = 0
	pend = ""
	skip = 0
}

# "#if 0": nothing up to its "#else", "#elif" or "#endif" is compiled
skip {
	if ($0 ~ /^#[ \t]*if/)
		skip++
	else if ($0 ~ /^#[ \t]*endif/)
		skip--
	else if (skip == 1 && $0 ~ /^#[ \t]*(else|elif)/)
		skip = 0
	next
}
/^#[ \t]*if[ \t]+0[ \t]*$/ {
	skip = 1
	next
}

# a function-like macro: its body is the rest of the line and the lines it continues on
/^#[ \t]*define[ \t]+[A-Za-z_][A-Za-z0-9_]*\(/ {
	s = $0
	sub(/^#[ \t]*define[ \t]+/, "", s)
	rest = s
	sub(/\(.*/, "", s)
	mfn = s
	sub(/^[A-Za-z_][A-Za-z0-9_]*\([^)]*\)/, "", rest)
	edges(mfn, rest)
	mac = ($0 ~ /\\$/)
	next
}
mac {
	edges(mfn, $0)
	mac = ($0 ~ /\\$/)
	next
}
/^#/ { next }

# a definition: the last name ahead of the first "("; a prototype ends in ";"
!body && /;$/ { pend = "" }
!body && /^[A-Za-z_]/ && /\(/ && !/;$/ {
	s = $0
	sub(/\(.*/, "", s)
	n = split(s, w, /[ \t*]+/)
	if (w[n] ~ /^[A-Za-z_][A-Za-z0-9_]*$/) {
		pend = w[n]
		i = index($0, "{")
		if (i) {
			fn = pend
			pend = ""
			edges(fn, substr($0, i + 1))
			if ($0 ~ /\}$/)
				fn = ""
			else
				body = 1
		}
	}
	next
}
!body && /^\{/ {
	if (pend != "") {
		fn = pend
		body = 1
		pend = ""
	}
	next
}
body && /^\}/ {
	function_ends()
	next
}

$0 ~ named {
	if ($0 ~ take) {
		if (!body)
			fail(FILENAME ":" FNR ": " lock " is taken outside any function this rule reads")
		else if (held)
			fail(FILENAME ":" FNR " (" fn "): " lock " is taken again while it is held (since " held_at ")")
		if (body && !(fn in taker)) {
			taker[fn] = FILENAME ":" FNR
			takers++
		}
		held = 1
		held_at = FILENAME ":" FNR
		held_fn = fn
		next
	}
	if ($0 ~ give) {
		if (!held)
			fail(FILENAME ":" FNR " (" fn "): " lock " is let go while it is not held")
		held = 0
		next
	}
	if ($0 !~ other)
		fail(FILENAME ":" FNR ": " lock " is named in a statement this rule does not read: " $0)
}

body && outer != "" && $0 ~ outer {
	if (!(fn in otaker)) {
		otaker[fn] = FILENAME ":" FNR
		otakers++
	}
	if (held)
		fail(FILENAME ":" FNR " (" fn "): " outer_name " is taken while " lock " is held (since " held_at "): the driver takes them in the other order")
}

body {
	edges(fn, $0)
	if (held) {
		line = $0
		gsub(/"([^"\\]|\\.)*"/, "\"\"", line)
		if (line ~ /\(\*[^()]*\)[ \t]*\(|(->|\.)[A-Za-z_][A-Za-z0-9_]*[ \t]*\(/)
			fail(FILENAME ":" FNR " (" fn "): a call through a pointer while " lock " is held cannot be followed: " $0)
		nc = calls_of($0, ids)
		for (i = 1; i <= nc; i++) {
			site_id[++sites] = ids[i]
			site_at[sites] = FILENAME ":" FNR " (" fn ")"
		}
	}
}

END {
	if (nolock)
		exit 2
	function_ends()
	if (takers < floor)
		fail("only " (takers + 0) " functions take " lock ": the driver has more (the patterns here do not match its source)")
	if (outer != "" && otakers < outer_floor)
		fail("only " (otakers + 0) " functions take " outer_name ": the driver has more (the patterns here do not match its source)")

	reach_of(taker, reach, via)
	if (outer != "")
		reach_of(otaker, oreach, ovia)
	reach_of(unsafe, ureach, uvia)

	for (k = 1; k <= sites; k++) {
		id = site_id[k]
		if (id in reach) {
			path = chain(id, via)
			fail(site_at[k] " calls " path "(), which takes " lock " (" taker[last] "), while it holds it")
		} else if (wrap != "" && id ~ wrap)
			fail(site_at[k] " calls " id "(), which takes " lock " itself, while it holds it")
		if (outer != "" && id in oreach) {
			path = chain(id, ovia)
			fail(site_at[k] " calls " path "(), which takes " outer_name " (" otaker[last] "), while it holds " lock ": the driver takes them in the other order")
		}
		if (id in ureach) {
			path = chain(id, uvia)
			fail(site_at[k] " calls " path "(), which calls " unsafe[last] ", while it holds " lock ": the rule does not follow " gate_cuts " only for " gate_list())
		}
	}
	exit bad
}

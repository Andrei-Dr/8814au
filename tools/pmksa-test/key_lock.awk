# SPDX-License-Identifier: GPL-2.0
#
# security_key_mutex is a spinlock, taken with the bottom halves off: a
# function that holds it and calls one that takes it never comes back, on
# the CPU it runs on. So nothing called between an _enter_critical_bh() and
# the _exit_critical_bh() of that lock takes it, itself or through what it
# calls, however deep.
#
# Run by wiring.sh over every .c and .h of the driver, behind
# ../strip-comments.awk in the same awk (whose rule cuts the comments out of
# each line before the rules here read it, and prints the line: the caller
# drops that output, and what this file finds goes to stderr):
#   awk -f ../strip-comments.awk -f key_lock.awk <files> >/dev/null
#
# It reads the source as text. A function is a definition that starts in the
# first column, with its "{" in the first column of a later line or behind
# its parameters; a function-like macro is one too. A call is a name followed
# by "(", string contents left out. Functions of the same name in two files
# are one. A call through a pointer cannot be followed, so a section that
# makes one fails: no section does.
#
# Fails on:
# - a section that calls a function which takes the lock, or one that
#   reaches such a function through its own calls (the chain is printed);
# - a section that calls a PMKSA wrapper (rtw_sec_pmksa_*(), rtw_join_pmksa_*()),
#   whether or not its definition was found: each takes the lock itself;
# - a section that calls through a pointer;
# - the lock taken a second time inside a section, let go outside one, a
#   section still open where its function ends, a section outside a function;
# - the lock named in a statement that is none of the forms read here
#   (taken or let go another way, which the checks above would not see);
# - fewer functions that take the lock than the driver has (the patterns
#   here no longer match its source).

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

function edges(from, line,    n, i, ids) {
	n = calls_of(line, ids)
	for (i = 1; i <= n; i++) {
		if (ids[i] != from && !((from SUBSEP ids[i]) in seen)) {
			seen[from SUBSEP ids[i]] = 1
			callers[ids[i]] = callers[ids[i]] " " from
		}
	}
}

function fail(msg) {
	print "key_lock.awk: " msg > "/dev/stderr"
	bad = 1
}

function function_ends() {
	if (held)
		fail(held_at " (" held_fn "): security_key_mutex is still held where the function ends")
	held = 0
	body = 0
	fn = ""
}

FNR == 1 {
	function_ends()
	mac = 0
	pend = ""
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

/security_key_mutex/ {
	if ($0 ~ /^[ \t]*_enter_critical_bh\(&[A-Za-z_][A-Za-z0-9_]*->security_key_mutex, &[A-Za-z_][A-Za-z0-9_]*\);$/) {
		if (!body)
			fail(FILENAME ":" FNR ": security_key_mutex is taken outside any function this rule reads")
		else if (held)
			fail(FILENAME ":" FNR " (" fn "): security_key_mutex is taken again while it is held (since " held_at ")")
		if (body && !(fn in taker)) {
			taker[fn] = FILENAME ":" FNR
			takers++
		}
		held = 1
		held_at = FILENAME ":" FNR
		held_fn = fn
		next
	}
	if ($0 ~ /^[ \t]*_exit_critical_bh\(&[A-Za-z_][A-Za-z0-9_]*->security_key_mutex, &[A-Za-z_][A-Za-z0-9_]*\);$/) {
		if (!held)
			fail(FILENAME ":" FNR " (" fn "): security_key_mutex is let go while it is not held")
		held = 0
		next
	}
	if ($0 !~ /^[ \t]*_rtw_spinlock_(init|free)\(&[A-Za-z_][A-Za-z0-9_]*->security_key_mutex\);$/ &&
	    $0 !~ /^[ \t]*_lock[ \t]+security_key_mutex;$/)
		fail(FILENAME ":" FNR ": security_key_mutex is named in a statement this rule does not read: " $0)
}

body {
	edges(fn, $0)
	if (held) {
		line = $0
		gsub(/"([^"\\]|\\.)*"/, "\"\"", line)
		if (line ~ /\(\*[^()]*\)[ \t]*\(|(->|\.)[A-Za-z_][A-Za-z0-9_]*[ \t]*\(/)
			fail(FILENAME ":" FNR " (" fn "): a call through a pointer while security_key_mutex is held cannot be followed: " $0)
		nc = calls_of($0, ids)
		for (i = 1; i <= nc; i++) {
			site_id[++sites] = ids[i]
			site_at[sites] = FILENAME ":" FNR " (" fn ")"
		}
	}
}

END {
	function_ends()
	if (takers < 20)
		fail("only " (takers + 0) " functions take security_key_mutex: the driver has more (the patterns here do not match its source)")

	# every function that reaches one that takes the lock, with its next step on the way there
	qh = 1
	qt = 0
	for (t in taker) {
		reach[t] = 1
		q[++qt] = t
	}
	while (qh <= qt) {
		u = q[qh++]
		n = split(callers[u], c, " ")
		for (i = 1; i <= n; i++) {
			if (!(c[i] in reach)) {
				reach[c[i]] = 1
				via[c[i]] = u
				q[++qt] = c[i]
			}
		}
	}

	for (k = 1; k <= sites; k++) {
		id = site_id[k]
		if (id in reach) {
			path = id
			for (v = id; v in via; v = via[v])
				path = path "() -> " via[v]
			fail(site_at[k] " calls " path "(), which takes security_key_mutex (" taker[v] "), while it holds it")
		} else if (id ~ /^rtw_(sec|join)_pmksa_[a-z_]+$/)
			fail(site_at[k] " calls " id "(), a PMKSA wrapper that takes security_key_mutex itself, while it holds it")
	}
	exit bad
}

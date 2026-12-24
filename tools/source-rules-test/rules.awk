# SPDX-License-Identifier: GPL-2.0
#
# Tripwires on driver source that no host test can compile: a handler of an
# ioctl, a proc file, a parameter file or the teardown, whose behavior rests
# on a check the module must keep, with what the check does when it trips,
# ahead of what it protects. They catch accidental regressions; they are not
# proofs (see the Makefile for the classes they must catch).
#
#   awk -f rules.awk <file>.rules...         check the rules (SRC: the tree,
#                                            default ../..; OVERLAY: a
#                                            directory whose files replace
#                                            the tree's; ONLY: check only the
#                                            rules on that file)
#   GEN=1 awk -f rules.awk <file>.rules...   print the mutants that prove the
#                                            rules (mutants.sh applies them)
#
# The source is read as statements: lines joined up to ";", "{" or "}",
# comments dropped (outside string literals); an if/while/for/switch header
# is a statement of its own (up to its closing parenthesis), so "if (x)
# return;" is two. Preprocessor lines: "#if 0" regions (and the dead branch
# of "#if 1") are dropped; a statement under "#if X" or "#ifdef X" carries
# that condition, one under an #elif or #else the negation of each earlier
# branch too; a directive inside a statement is left out of it; braces
# count from one branch of an #if/#else. Patterns match the statement text
# with its whitespace squeezed to single spaces; patterns marked ^$ below are
# anchored at both ends, the others match anywhere in a statement.
#
# Patterns are POSIX extended regular expressions, as awk reads them. POSIX
# leaves a backslash before an ordinary character undefined; awk reads \b as
# a backspace and \B \d \D \s \S \w \W \y \< \> as the plain character,
# where GNU, BSD and Perl read an operator (a word boundary, a class). So a
# check whose text holds one of these eleven escapes (outside a doubled
# backslash) is refused at once, with its file and line, as a failure of
# the pass: it does not say what its author meant. Write the operator out
# ([^A-Za-z0-9_] for the end of a word, [[:space:]] for \s).
#
# A rule file holds records; a record starts at "rule" and its checks follow:
#
#   rule <what the driver does, as one sentence>
#   in <file> [<function>]   the statements the next checks look at: those of
#                            every definition of <function> in <file>, or of
#                            the whole file
#   guard <C> => <R> [=> <R2>...] [before <O>]
#                            every header matching ^if \(...\)$ = <C> (one at
#                            least; "\{" at its end tells one with braces) is
#                            live (not the body of another header), has the
#                            statements ^<R>$, ^<R2>$... of its own in its
#                            body (not under a nested if or else) and no
#                            if (0) there; with "before", EVERY statement
#                            matching <O> comes after it, inside the block it
#                            sits in and under the same #if conditions ("ahead"
#                            instead of "before": after it, wherever); and it
#                            sits under no CONFIG_ symbol that no build sets
#   then <C> => <S1> [=> <S2>]
#                            the statements right behind the body of the
#                            header ^<C>$ are ^<S1>$ (then ^<S2>$)
#   call <S> [inside <H>] [before <O>]
#                            a statement ^<S>$ is there, live, under no #if
#                            condition its block does not have. It stands on
#                            the unconditional path of its function: not the
#                            body of an if, else or loop, not in a block one
#                            opens, and never under if (0). "inside <H>" says
#                            which header ^<H>$ it stands under (the body of a
#                            braceless one, or in the block of one with
#                            braces), and then it need not stand on the
#                            unconditional path. A call with neither "inside"
#                            nor "before" also stands behind no return or
#                            goto of that path (one that always leaves the
#                            function; a label in between makes the code
#                            reachable again). With "before", every
#                            statement matching <O> comes after it, inside
#                            its block, under its conditions
#   order <S1> => <S2> [=> <S3>...]
#                            statements ^<S1>$, ^<S2>$... in that order, the
#                            later ones inside the block of the first and
#                            under its conditions, and no statement matching
#                            another of them between two neighbors (a lock
#                            pair that is let go and taken again around the
#                            middle one breaks the order)
#   need <P>                 some statement matches <P>
#   never <P>                no statement matches <P>
#   count <n> <P>            exactly n statements match <P>
#   only <P> => <Q>          every statement matching <P> also matches <Q>
#   each <P> => <Q>          every statement matching <P>, in any function (a
#                            new one included), has a live ^<Q>$ ahead of it
#                            in its function whose block and #if conditions
#                            enclose it
#   held <S> => <L> => <U>   every statement ^<S>$ has, in its function, a
#                            live ^<L>$ (not the body of an if) before it and
#                            a ^<U>$ after it with neither between, the lock's
#                            block enclosing both (a lock pair around each
#                            site, however many sites there are)
#
# "in <file> [<function>] under CONFIG_X !CONFIG_Y" says the checks hold code
# of a build that sets X and not Y: an optional feature the module's build
# (known.sh) leaves out. Otherwise a checked statement under an #if the
# module's build does not set fails, and so does a guard whose consequence
# is not under every #if of its header. A condition on LINUX_VERSION_CODE,
# or on a kernel symbol only some of the shipped kernels set (known.sh's
# "CONFIG_X@6.12"), is worked out for each kernel the module ships for
# (KERNELS, default "6.1.0 6.12.0"), and one that is false for any of them
# counts as not set: a check that a shipped kernel does not build is not a
# check it has. A symbol named in "under" may also be one of the module's own
# probe macros (an RTW_ name known.sh cannot tell, read from the target's
# headers at build time): the line assumes its value, for every shipped
# kernel, and cond_false works the conditions that name it out from there.
#
# A function or file that is not found fails its rule, and so does a rule
# without checks: a rule cannot pass because what it names was renamed.
#
# The mutants (GEN=1), one or more per check, each of which must fail the
# rules: a guard's condition made false or the guard put under if (0), its
# bound changed by one, each consequence emptied or put under if (0), the
# guard or call wrapped in #if 0, in an #ifdef the build never sets (one of a
# kernel symbol no shipped kernel sets included), in an #ifndef of a kernel
# symbol one shipped kernel sets, in an #if of an old kernel,
# in an #elif or #else that an earlier branch of its chain leaves dead, put
# inside an unrelated block, moved behind what it protects (a call or guard with a "before" or "ahead"), or taken out, and
# what it protects copied ahead of it; a call also put under if (0) and under
# an unrelated if, and a call that names nothing it stands under or before put
# behind a return and behind a goto; an ordered statement taken out or
# moved past its neighbor, and the first one let go and taken again around
# the middle one; the statement a then, need or count check stands on taken
# out, its constant changed by one, a counted statement doubled.

function slurp(file,    n, line, path) {
	if (file in nlines)
		return nlines[file] >= 0
	path = src "/" file
	if (overlay != "" && (getline line < (overlay "/" file)) >= 0) {
		close(overlay "/" file)
		path = overlay "/" file
	}
	n = 0
	# read as plain ASCII (a byte outside it becomes "?"): awk in a UTF-8
	# locale stops on the odd Latin-1 byte of a vendor comment
	cmd = "LC_ALL=C tr -c '\\11\\12\\40-\\176' '?' < '" path "' 2>/dev/null"
	while ((cmd | getline line) > 0)
		lines[file, ++n] = line
	close(cmd)
	nlines[file] = n ? n : -1
	return n > 0
}

# the lines of file that may open a definition (a name at the start of the
# line, no ";" at its end, not a directive or a comment) into
# defl[file, 1..ndefl[file]], and the lines that close one (a "}" at the
# start) into endl[file, 1..nendl[file]]: once per file, for every select()
function index_defs(file,    i, n, l, nd, ne) {
	n = nlines[file]
	nd = ne = 0
	for (i = 1; i <= n; i++) {
		l = lines[file, i]
		if (l ~ /^[A-Za-z_]/ && l !~ /;[ \t]*$/ && l !~ /^(#|\/\*| \*)/)
			defl[file, ++nd] = i
		if (l ~ /^}/)
			endl[file, ++ne] = i
	}
	ndefl[file] = nd
	nendl[file] = ne
}

# the lines of every definition of fn in file (all of the file for ""), with
# their line numbers, into body[1..nbody] and bline[]: a definition runs from
# a line index_defs() keeps that names fn ahead of a "(", through the next
# line that starts with "}" (or the end of the file); the search goes on
# behind it
function select(file, fn,    i, n, l, start, plain, d, nd, e, ne, last, j) {
	nbody = 0
	if (!slurp(file))
		return "file " file " not found"
	n = nlines[file]
	if (fn == "") {
		for (i = 1; i <= n; i++) {
			body[++nbody] = lines[file, i]
			bline[nbody] = i
		}
		return nbody ? "" : "no definition of " fn "() in " file
	}
	if (!(file in ndefl))
		index_defs(file)
	start = "(^|[^A-Za-z0-9_])" fn "[ \t]*\\("
	# a plain name is in every line the pattern matches: index() first
	plain = fn ~ /^[A-Za-z0-9_]+$/
	nd = ndefl[file]
	ne = nendl[file]
	e = 1
	last = 0
	for (d = 1; d <= nd; d++) {
		i = defl[file, d]
		if (i <= last)
			continue
		l = lines[file, i]
		if (plain && !index(l, fn) || l !~ start)
			continue
		while (e <= ne && endl[file, e] <= i)
			e++
		last = e <= ne ? endl[file, e] : n
		for (j = i; j <= last; j++) {
			body[++nbody] = lines[file, j]
			bline[nbody] = j
		}
	}
	return nbody ? "" : "no definition of " fn "() in " file
}

# code with the insides of string and character literals blanked out, at
# the same length (for counting brackets and finding the ";" of a statement)
function bare(s,    out, lit) {
	if (s !~ /["']/)
		return s
	out = ""
	while (match(s, /"([^"\\]|\\.)*"|'([^'\\]|\\.)*'/)) {
		lit = substr(s, RSTART + 1, RLENGTH - 2)
		gsub(/./, "_", lit)
		out = out substr(s, 1, RSTART) lit substr(s, RSTART + RLENGTH - 1, 1)
		s = substr(s, RSTART + RLENGTH)
	}
	return out s
}

function parens(s,    t, a, b) {
	t = bare(s)
	a = gsub(/\(/, "", t)
	b = gsub(/\)/, "", t)
	return a - b
}

# the position of the parenthesis that closes the first "(" of s, 0 if none
function closing(s,    b, t, p, off, pre, a, c) {
	b = bare(s)
	t = b
	off = 0
	while ((p = index(t, ")"))) {
		off += p
		pre = substr(b, 1, off)
		a = gsub(/\(/, "", pre)
		c = gsub(/\)/, "", pre)
		if (a && a == c)
			return off
		t = substr(t, p + 1)
	}
	return 0
}

# the block stack: a list of block ids, the innermost last
function btop(    n, f) {
	n = split(bstack, f, " ")
	return f[n]
}

function bpush(k) {
	nblk++
	bparent[nblk] = btop()
	bopen[nblk] = k
	bstack = bstack " " nblk
}

function bpop() {
	if (bstack ~ / /)
		sub(/ [0-9]+$/, "", bstack)
}

# does block a enclose block b (or is it b)
function encloses(a, b) {
	while (b) {
		if (b == a)
			return 1
		b = bparent[b]
	}
	return 0
}

# the #if conditions in force, outermost first, joined by " @@ "
function curcond(    i, c) {
	c = ""
	for (i = 1; i <= nif; i++)
		if (ftype[i] == "cond")
			c = c (c == "" ? "" : " @@ ") fcond[i]
	return c
}

# is a in force wherever b is (a is a leading part of b)
function condin(a, b) {
	return a == "" || a == b || index(b, a " @@ ") == 1
}

# 1 when the #if condition e is false in the module's build (the CONFIG_
# symbols of known.sh), 0 when it is true or cannot be told
function cond_false(e,    i, n, ks) {
	if (!known_loaded)
		load_known()
	# false for any kernel the module ships for: a check the build of one of
	# them leaves out is a check that kernel does not have
	n = split(kernels, ks, " ")
	for (i = 1; i <= n; i++)
		if (cond_false_on(e, ks[i]))
			return 1
	return 0
}

# the number of LINUX_VERSION_CODE for "6.12" (6.12.0), as KERNEL_VERSION makes it
function kver(v,    a) {
	split(v, a, ".")
	return a[1] * 65536 + a[2] * 256 + a[3]
}

# cond_false for one kernel version, "6.12.0"
function cond_false_on(e, kv,    t, s, v, p, a, x, y, r, rs, rl, mm) {
	t = e
	# a kernel symbol set by some shipped kernels only is "CONFIG_X@6.12" in known
	split(kv, a, ".")
	mm = a[1] "." a[2]
	# the kernel version: KERNEL_VERSION(a, b, c) and LINUX_VERSION_CODE as numbers,
	# the comparisons of numbers as 0 or 1
	gsub(/LINUX_VERSION_CODE/, kver(kv), t)
	while (match(t, /KERNEL_VERSION *\( *[0-9]+ *, *[0-9]+ *, *[0-9]+ *\)/)) {
		s = substr(t, RSTART, RLENGTH)
		gsub(/[^0-9,]/, "", s)
		split(s, a, ",")
		t = substr(t, 1, RSTART - 1) (a[1] * 65536 + a[2] * 256 + a[3]) substr(t, RSTART + RLENGTH)
	}
	while (match(t, /[0-9]+ *(<=|>=|==|!=|<|>) *[0-9]+/)) {
		rs = RSTART
		rl = RLENGTH
		s = substr(t, rs, rl)
		match(s, /<=|>=|==|!=|<|>/)
		v = substr(s, RSTART, RLENGTH)
		x = substr(s, 1, RSTART - 1) + 0
		y = substr(s, RSTART + RLENGTH) + 0
		r = v == "<" ? x < y : v == ">" ? x > y : v == "<=" ? x <= y : v == ">=" ? x >= y : v == "==" ? x == y : x != y
		t = substr(t, 1, rs - 1) (r ? "1" : "0") substr(t, rs + rl)
	}
	while (match(t, /defined *\( *CONFIG_[A-Za-z0-9_]+ *\)|defined +CONFIG_[A-Za-z0-9_]+|CONFIG_[A-Za-z0-9_]+/)) {
		s = substr(t, RSTART, RLENGTH)
		sub(/^defined *\(? */, "", s)
		sub(/ *\)$/, "", s)
		v = (s in under) ? under[s] : (s in known) || ((s "@" mm) in known) ? "1" : "0"
		t = substr(t, 1, RSTART - 1) v substr(t, RSTART + RLENGTH)
	}
	# the module's own macro an in-line names in "under" (a probe macro the
	# Makefile defines from the target's headers, whose value that line
	# assumes): it answers here as a CONFIG_ symbol does. Any other name
	# that is left is still not told, as before.
	while (match(t, /[A-Za-z_][A-Za-z0-9_]*/)) {
		s = substr(t, RSTART, RLENGTH)
		if (!(s in under))
			return 0
		t = substr(t, 1, RSTART - 1) under[s] substr(t, RSTART + RLENGTH)
	}
	gsub(/[ \t]/, "", t)
	if (t ~ /[A-Za-z_]/ || t == "")
		return 0
	for (p = 0; p < 100; p++) {
		if (t ~ /^[01]$/)
			return t == "0"
		if (sub(/!0/, "1", t) || sub(/!1/, "0", t) || sub(/\(0\)/, "0", t) || sub(/\(1\)/, "1", t))
			continue
		if (sub(/1&&1/, "1", t) || sub(/[01]&&0|0&&[01]/, "0", t))
			continue
		if (match(t, /(^|[^&])1\|\|[01]([^&]|$)|(^|[^&])[01]\|\|1([^&]|$)/)) {
			t = substr(t, 1, RSTART - 1) gensub_or(substr(t, RSTART, RLENGTH), "1") substr(t, RSTART + RLENGTH)
			continue
		}
		if (match(t, /(^|[^&])0\|\|0([^&]|$)/)) {
			t = substr(t, 1, RSTART - 1) gensub_or(substr(t, RSTART, RLENGTH), "0") substr(t, RSTART + RLENGTH)
			continue
		}
		return 0
	}
	return 0
}

# the matched "x||y" with its delimiters, its x||y part replaced by v
function gensub_or(m, v) {
	sub(/[01]\|\|[01]/, v, m)
	return m
}

# the first #if condition of k, beyond those of statement b (0: of k's
# function), that is false in the module's build ("" when none)
function dead_cond(k, b,    n, m, i, e, be, inb) {
	if (b == 0)
		b = fnopen(k)
	m = b ? split(scond[b], be, / @@ /) : 0
	for (i = 1; i <= m; i++)
		inb[be[i]] = 1
	n = split(scond[k], e, / @@ /)
	for (i = 1; i <= n; i++)
		if (e[i] != "" && !(e[i] in inb) && cond_false(e[i]))
			return e[i]
	return ""
}

function dead(    i) {
	for (i = 1; i <= nif; i++)
		if (fdead[i])
			return 1
	return 0
}

function emit(s, first, last,    t, lead, opens, closes) {
	gsub(/[ \t]+/, " ", s)
	sub(/^ /, "", s)
	sub(/ $/, "", s)
	if (s == "")
		return
	nst++
	st[nst] = s
	sfirst[nst] = first
	slast[nst] = last
	sdepth[nst] = depth
	scond[nst] = curcond()
	t = bare(s)
	lead = 0
	while (substr(t, lead + 1, 1) == "}")
		lead++
	opens = gsub(/\{/, "", t)
	closes = gsub(/\}/, "", t) - lead
	for (i_ = 0; i_ < lead; i_++)
		bpop()
	sblk[nst] = btop()
	if (opens > closes)
		for (i_ = 0; i_ < opens - closes; i_++)
			bpush(nst)
	else
		for (i_ = 0; i_ < closes - opens; i_++)
			bpop()
	depth += opens - closes - lead
}

# cut acc into statements; a header ends at its closing parenthesis
function flush(first, last,    p, rest, t) {
	while (acc != "") {
		sub(/^[ \t]+/, "", acc)
		# the end of a do-while: one statement, up to its ";"
		if (acc ~ /^\} *while *\(/) {
			p = topsemi(bare(acc))
			if (!p)
				return 0
			emit(substr(acc, 1, p), first, last)
			acc = substr(acc, p + 1)
			continue
		}
		if (acc ~ /^(\} )?(else )?(if|while|for|switch) ?\(/) {
			p = closing(acc)
			if (!p)
				return 0
			rest = substr(acc, p + 1)
			sub(/^[ \t]+/, "", rest)
			if (rest ~ /^\{/) {
				emit(substr(acc, 1, p) " {", first, last)
				rest = substr(rest, 2)
			} else
				emit(substr(acc, 1, p), first, last)
			acc = rest
			continue
		}
		if (acc ~ /^(\} )?else( \{)?$/ || acc ~ /^(\} )?else[ \t]/) {
			t = acc ~ /else \{/ ? "else {" : "else"
			if (acc ~ /^\}/)
				t = "} " t
			emit(t, first, last)
			p = index(acc, "else") + 4
			acc = substr(acc, p)
			sub(/^ ?\{/, "", acc)
			continue
		}
		if (acc ~ /^[A-Za-z_][A-Za-z0-9_]*:$/ || acc ~ /^(case .*|default):$/ || acc ~ /^[{}]/) {
			if (acc ~ /^[{}]/ && length(acc) > 1 && acc !~ /^\}[ \t]*(;|while|else)/) {
				emit(substr(acc, 1, 1), first, last)
				acc = substr(acc, 2)
				continue
			}
			emit(acc, first, last)
			acc = ""
			return 1
		}
		# up to the first ";" outside parentheses, or a "{" or "}" at the end
		t = bare(acc)
		p = topsemi(t)
		if (p) {
			emit(substr(acc, 1, p), first, last)
			acc = substr(acc, p + 1)
			continue
		}
		if (acc ~ /[{}][ \t]*$/ && parens(acc) == 0) {
			emit(acc, first, last)
			acc = ""
			return 1
		}
		return 0
	}
	return 1
}

# the first ";" of t outside parentheses (t is bare), 0 if none
function topsemi(t,    u, p, off, pre, a, c) {
	u = t
	off = 0
	while ((p = index(u, ";"))) {
		off += p
		pre = substr(t, 1, off)
		a = gsub(/\(/, "", pre)
		c = gsub(/\)/, "", pre)
		# a ";" with every parenthesis closed (or more closed than opened:
		# the tail of a statement whose head is in another #if branch)
		if (a <= c)
			return off
		u = substr(u, p + 1)
	}
	return 0
}

# l without its comments; incom carries an open /* */ to the next line
function uncomment(l,    b, p, q, r, out) {
	out = ""
	while (l != "") {
		if (incom) {
			p = index(l, "*/")
			if (!p)
				return out
			l = substr(l, p + 2)
			incom = 0
			out = out " "
			continue
		}
		b = bare(l)
		p = index(b, "/*")
		q = index(b, "//")
		if (q && (!p || q < p))
			return out substr(l, 1, q - 1)
		if (!p)
			return out l
		out = out substr(l, 1, p - 1)
		l = substr(l, p + 2)
		incom = 1
	}
	return out
}

# one preprocessor directive d (its line, comments dropped)
function directive(d, first,    w, e) {
	sub(/^[ \t]*#[ \t]*/, "", d)
	w = d
	sub(/[ \t(].*$/, "", w)
	e = substr(d, length(w) + 1)
	gsub(/^[ \t]+|[ \t]+$/, "", e)
	gsub(/[ \t]+/, " ", e)
	if (w == "if" || w == "ifdef" || w == "ifndef") {
		was_dead = dead()
		nif++
		felse[nif] = 0
		fdepth[nif] = depth
		fstack[nif] = bstack
		facc[nif] = acc
		if (was_dead) {
			ftype[nif] = "skip"
			fdead[nif] = 1
		} else if (w == "if" && e ~ /^\(? *0 *\)?$/) {
			ftype[nif] = "zero"
			fdead[nif] = 1
		} else if (w == "if" && e ~ /^\(? *1 *\)?$/) {
			ftype[nif] = "one"
			fdead[nif] = 0
		} else {
			ftype[nif] = "cond"
			fdead[nif] = 0
			fcond[nif] = w == "ifdef" ? e : w == "ifndef" ? "!" e : e
		}
		# the negations of the branches so far, one " @@ " term each: what
		# a later #elif or the #else holds besides its own condition ("#if 0"
		# adds none)
		fnot[nif] = ftype[nif] == "cond" ? "!(" fcond[nif] ")" : ""
		return
	}
	if (!nif && (w == "else" || w == "elif" || w == "endif"))
		return
	if (w == "else" || w == "elif") {
		if (ftype[nif] == "skip")
			return
		if (!felse[nif]) {
			fdepth1[nif] = depth
			fstack1[nif] = bstack
			facc1[nif] = acc
		}
		felse[nif] = 1
		depth = fdepth[nif]
		bstack = fstack[nif]
		# the other branch goes on from the statement the #if cut into
		if (ftype[nif] == "cond")
			acc = facc[nif]
		# an #elif holds when every earlier branch is false and its own
		# condition is true, an #else when every earlier branch is false:
		# each a term of its own, so a false one counts even where another
		# cannot be told
		if (ftype[nif] == "zero") {
			fdead[nif] = 0
			if (w == "elif") {
				ftype[nif] = "cond"
				fcond[nif] = e
				fnot[nif] = "!(" e ")"
			}
		} else if (ftype[nif] == "one")
			fdead[nif] = 1
		else if (w == "elif") {
			fcond[nif] = fnot[nif] " @@ " e
			fnot[nif] = fnot[nif] " @@ !(" e ")"
		} else
			fcond[nif] = fnot[nif]
		return
	}
	if (w == "endif") {
		if (ftype[nif] == "cond" && felse[nif]) {
			depth = fdepth1[nif]
			bstack = fstack1[nif]
			acc = facc1[nif]
		}
		nif--
		return
	}
	# #define and the others: a statement of their own when they stand alone
	if (!dead() && acc ~ /^[ \t]*$/)
		emit("#" w (e != "" ? " " e : ""), first, first)
}

# body[] -> statements st[1..nst]
function parse(    i, l, d, first) {
	nst = 0
	depth = 0
	acc = ""
	incom = 0
	first = 0
	nif = 0
	nblk++
	bparent[nblk] = 0
	bopen[nblk] = 0
	bstack = nblk ""
	rootb = nblk
	for (i = 1; i <= nbody; i++) {
		l = uncomment(body[i])
		if (l ~ /^[ \t]*#/) {
			d = l
			while (d ~ /\\[ \t]*$/ && i < nbody) {
				sub(/\\[ \t]*$/, " ", d)
				d = d uncomment(body[++i])
			}
			directive(d, bline[i])
			continue
		}
		if (dead() || l ~ /^[ \t]*$/)
			continue
		if (acc ~ /^[ \t]*$/)
			first = bline[i]
		acc = acc " " l
		if (flush(first, bline[i]))
			first = 0
	}
	if (acc !~ /^[ \t]*$/)
		emit(acc, first, bline[nbody])
	# the function of every statement: the outermost block below the root
	for (i = 1; i <= nst; i++) {
		b = sblk[i]
		while (b && bparent[b] && bparent[b] != rootb)
			b = bparent[b]
		fnb[i] = b
	}
}

# the statement that opens k's function, 0 for one outside any
function fnopen(k) {
	return fnb[k] == rootb ? 0 : bopen[fnb[k]]
}

# is statement k the body of the braceless header before it
function underheader(k) {
	return k > 1 && braceless(k - 1)
}

function anchored(re) {
	return "^" re "$"
}

# the header as a pattern sees it: without "} else ", and without its " {"
# unless the pattern ends in one (so "if \(x\) \{" tells a header with braces)
function header_text(s, re) {
	sub(/^\} /, "", s)
	sub(/^else /, "", s)
	if (re !~ /\\\{\$$/)
		sub(/ \{$/, "", s)
	return s
}

# the depth outside a header ("} else if (x) {" starts inside the block it closes)
function hdepth(h) {
	return sdepth[h] - (st[h] ~ /^\}/ ? 1 : 0)
}

# the statements of the body of header h: from bfirst to blast; bclose is
# the closing "}" statement (0 for a body without braces)
function block(h,    k, d) {
	bclose = 0
	if (st[h] ~ /\{$/) {
		d = hdepth(h) + 1
		for (k = h + 1; k <= nst; k++)
			if (sdepth[k] == d && st[k] ~ /^\}/) {
				bclose = k
				break
			}
		bfirst = h + 1
		blast = bclose ? bclose - 1 : nst
		return
	}
	bfirst = h + 1
	blast = h + 1
	while (blast <= nst && st[blast] ~ /^((else )?(if|while|for) ?\(.*\)|else)$/)
		blast++
}

# is statement k a statement of the body of h of its own (not under a
# nested header without braces)
function direct(h, k,    p) {
	if (st[h] !~ /\{$/)
		return k == h + 1
	if (sdepth[k] != hdepth(h) + 1)
		return 0
	p = k - 1
	if (p > h && st[p] ~ /^((\} )?(else )?(if|while|for) ?\(.*\)|(\} )?else)$/)
		return 0
	return 1
}

# does statement k run only when something else says so? Yes for the body of
# a braceless if, else or loop, and for one in a block opened by if (0) or
# while (0). A call with no "before" and no "inside" is also conditional in
# any block below its function's outermost one: it is on the function's
# unconditional path or it is not live. With "inside <H>", one of the blocks
# around it must be opened by a header ^H$, and that is the condition the
# rule names.
function conditional(k, plain, inside,    b, hit, are) {
	are = anchored(inside)
	if (underheader(k)) {
		if (inside == "" || header_text(st[k - 1], are) !~ are)
			return 1
		hit = 1
	}
	for (b = sblk[k]; b && b != rootb && b != fnb[k]; b = bparent[b]) {
		if (st[bopen[b]] ~ /^(\} )?(else )?(if|while) ?\( *(0|false|FALSE|_FALSE) *\)/)
			return 1
		if (inside != "" && header_text(st[bopen[b]], are) ~ are)
			hit = 1
		else if (plain && inside == "")
			return 1
	}
	return inside != "" && !hit
}

# The statement ahead of k, on the unconditional path of k's function and
# under #if conditions k is under too, that always leaves the function: a
# return, or a goto. "" when there is none, or when a label stands between
# it and k (the code behind a label can be reached again). A call on the
# unconditional path behind such a statement never runs, wherever it stands.
function left_before(k,    j, d) {
	d = ""
	for (j = fnopen(k) + 1; j < k; j++) {
		if (fnb[j] != fnb[k] || conditional(j, 1, "") || !condin(scond[j], scond[k]))
			continue
		if (st[j] ~ /^[A-Za-z_][A-Za-z0-9_]*:$/)
			d = ""
		else if (d == "" && st[j] ~ /^(return[ ;(]|goto )/)
			d = st[j]
	}
	return d
}

function braceless(k) {
	return st[k] ~ /^((\} )?(else )?(if|while|for) ?\(.*\)|(\} )?else)$/
}

function first_match(re,    k) {
	for (k = 1; k <= nst; k++)
		if (st[k] ~ re)
			return k
	return 0
}

# the CONFIG_ symbols the module's build sets (known.sh; KNOWN: a file of
# them, one per line, made once by mutants.sh). No list fails the run: a
# short or empty one would let a check under a configured-off symbol pass.
function load_known(    l, cmd, n, f) {
	known_loaded = 1
	n = 0
	if (ENVIRON["KNOWN"] != "") {
		f = ENVIRON["KNOWN"]
		while ((getline l < f) > 0) {
			known[l] = 1
			n++
		}
		close(f)
	} else {
		cmd = "sh known.sh " src
		while ((cmd | getline l) > 0) {
			known[l] = 1
			n++
		}
		close(cmd)
	}
	if (!n) {
		print "rules.awk: no configuration symbols for " src " (known.sh needs the driver's tree; or set KNOWN)" > "/dev/stderr"
		known_failed = 1
		exit 2
	}
}

# every statement matching o comes after statement k, inside k's block and
# under k's conditions; "" or why not
function protects(k, o,    j, n) {
	n = 0
	for (j = 1; j <= nst; j++) {
		if (st[j] !~ o)
			continue
		n++
		if (j <= k)
			return "\"" st[j] "\" comes before \"" st[k] "\""
		if (before_mode == "before" && !encloses(sblk[k], sblk[j]))
			return "\"" st[j] "\" is outside the block of \"" st[k] "\""
		if (!condin(scond[k], scond[j]))
			return "\"" st[k] "\" is under #if " scond[k] ", \"" st[j] "\" is not"
	}
	return n ? "" : "no statement matching /" o "/"
}

# a comparison of the line, changed by one: the edit as "old~~new", or ""
function by_one(l) {
	if (index(l, " >= "))
		return " >= ~~ > "
	if (index(l, " <= "))
		return " <= ~~ < "
	if (index(l, " > "))
		return " > ~~ >= "
	if (index(l, " < "))
		return " < ~~ <= "
	return ""
}

# the last number of line l that stands alone, changed by one: "old~~new" or ""
function const_by_one(l,    off, s, pc, nc, num, best, bpc, bnc) {
	best = ""
	s = l
	off = 0
	while (match(s, /[0-9]+/)) {
		num = substr(s, RSTART, RLENGTH)
		pc = off + RSTART > 1 ? substr(l, off + RSTART - 1, 1) : ""
		nc = substr(l, off + RSTART + RLENGTH, 1)
		if (pc !~ /[A-Za-z0-9_.x]/ && nc !~ /[A-Za-z0-9_.x]/) {
			best = num
			bpc = pc
			bnc = nc
		}
		off += RSTART + RLENGTH - 1
		s = substr(s, RSTART + RLENGTH)
	}
	if (best == "")
		return ""
	return bpc best bnc "~~" bpc (best + 1) bnc
}

function bad(why) {
	if (!rule_failed)
		printf "FAIL %s:%d: %s: %s\n", FILENAME, rule_line, rule, why
	rule_failed = 1
}

function done_rule() {
	if (rule == "")
		return
	nrules++
	if (!checks)
		bad("no checks")
	if (rule_failed)
		nfail++
}

# a mutant: <name> <file> <op> <args>, tab-separated, for mutants.sh
function mut(kind, op, a, b, c) {
	if (gen)
		printf "%s:%d: %s\t%s\t%s\t%s\t%s\t%s\n", FILENAME, FNR, kind, cur_file, op, a, b, c
}

# the mutants that wrap lines a..b
function wraps(a, b, inblock) {
	mut("wrapped in #if 0", "wrap", a, b, "#if 0~~#endif")
	mut("wrapped in an #ifdef the build never sets", "wrap", a, b, "#ifdef CONFIG_RTW_NEVER_SET~~#endif")
	mut("wrapped in an #ifdef of a kernel symbol no shipped kernel sets", "wrap", a, b, "#ifdef CONFIG_HAS_EARLYSUSPEND~~#endif")
	mut("wrapped in an #ifndef of a kernel symbol one shipped kernel sets", "wrap", a, b, "#ifndef CONFIG_COMPAT~~#endif")
	mut("wrapped in a branch of an old kernel", "wrap", a, b, "#if LINUX_VERSION_CODE < KERNEL_VERSION(2, 6, 0)~~#endif")
	# "\\n" stays two characters here and in the record; edit.awk's -v makes it a new line
	mut("wrapped in an #elif behind a branch that holds", "wrap", a, b, "#if LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 0)\\n#elif LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 0)~~#endif")
	mut("wrapped in the #else of a chain whose #if holds", "wrap", a, b, "#if LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 0)\\n#elif LINUX_VERSION_CODE < KERNEL_VERSION(2, 6, 0)\\n#else~~#endif")
	if (inblock)
		mut("put inside an unrelated block", "wrap", a, b, "if (rtw_unrelated_flag) {~~}")
}

function split_arrows(s, parts) {
	return split(s, parts, /[ \t]+=>[ \t]+/)
}

# "before <O>" (O inside the check's block too) or "ahead <O>" (position only,
# for a check whose block is a condition O does not need)
function split_before(s) {
	before_o = ""
	before_mode = "before"
	if (match(s, /[ \t]+(before|ahead)[ \t]+/)) {
		before_o = substr(s, RSTART + RLENGTH)
		before_mode = substr(s, RSTART, RLENGTH)
		gsub(/[ \t]/, "", before_mode)
		s = substr(s, 1, RSTART - 1)
	}
	return s
}

# key's statements fill st[] and its neighbors from slot 1 to nst: note, for
# every large key in the cache, how far from the start its own slots were
# written over, so that putting it back ("in") copies only those; the slots
# past nst keep what they held, as with a whole copy
function loaded(key,    y) {
	for (y in stale)
		if (y != key && stale[y] < nst)
			stale[y] = nst
	if (nst >= 256)
		stale[key] = 0
}

# the first escape of s that the header refuses (its letter), or ""; a
# doubled backslash is a backslash, never the start of an escape
function odd_escape(s,    i, n, c) {
	n = length(s)
	for (i = 1; i < n; i++)
		if (substr(s, i, 1) == "\\") {
			c = substr(s, ++i, 1)
			if (index("bBdDsSwWy<>", c))
				return c
		}
	return ""
}

BEGIN {
	src = ENVIRON["SRC"] != "" ? ENVIRON["SRC"] : "../.."
	overlay = ENVIRON["OVERLAY"]
	only = ENVIRON["ONLY"]
	gen = ENVIRON["GEN"] != ""
	nblk = 0
	# the kernels the module is built for (KERNELS: "major.minor.patch ..."): the
	# LINUX_VERSION_CODE of an #if condition is each of them in turn
	kernels = ENVIRON["KERNELS"] != "" ? ENVIRON["KERNELS"] : "6.1.0 6.12.0"
}

/^[ \t]*(#|$)/ { next }

{
	op = $1
	arg = $0
	sub(/^[ \t]*[a-z]+[ \t]+/, "", arg)
}

op == "rule" {
	done_rule()
	rule = arg
	rule_line = FNR
	rule_failed = 0
	checks = 0
	where = ""
	next
}

op == "in" {
	cur_file = $2
	fn = NF >= 3 && $3 != "under" ? $3 : ""
	# "under CONFIG_X !CONFIG_Y ...": the checks hold code of a build that
	# sets X and not Y (an optional feature the default build leaves out)
	for (s in under)
		delete under[s]
	for (i = 3; i <= NF; i++)
		if ($i == "under")
			for (j = i + 1; j <= NF; j++)
				if ($j ~ /^!/)
					under[substr($j, 2)] = "0"
				else
					under[$j] = "1"
	where = cur_file (fn != "" ? " " fn "()" : "")
	nst = 0
	# ONLY=<file>: the other files are as they were when the rules held
	if (only != "" && cur_file != only)
		next
	key = cur_file SUBSEP fn
	if (key in cn) {
		nst = cn[key]
		rootb = crootb[key]
		# only the slots another load wrote since this one was in place
		nstale = (key in stale) && stale[key] < nst ? stale[key] : nst
		for (k = 1; k <= nstale; k++) {
			st[k] = cst[key, k]
			sfirst[k] = cfirst[key, k]
			slast[k] = clast[key, k]
			sdepth[k] = cdepth[key, k]
			scond[k] = ccond[key, k]
			sblk[k] = cblk[key, k]
			fnb[k] = cfnb[key, k]
		}
		loaded(key)
		next
	}
	err = select(cur_file, fn)
	if (err != "") {
		bad(err)
		next
	}
	parse()
	cn[key] = nst
	crootb[key] = rootb
	for (k = 1; k <= nst; k++) {
		cst[key, k] = st[k]
		cfirst[key, k] = sfirst[k]
		clast[key, k] = slast[k]
		cdepth[key, k] = sdepth[k]
		ccond[key, k] = scond[k]
		cblk[key, k] = sblk[k]
		cfnb[key, k] = fnb[k]
	}
	loaded(key)
	if (ENVIRON["DUMP"] != "")
		for (k = 1; k <= nst; k++)
			printf "%s %d-%d d%d b%d [%s]: %s\n", where, sfirst[k], slast[k], sdepth[k], sblk[k], scond[k], st[k]
	next
}

rule == "" || where == "" { printf "%s:%d: a check outside a rule or before its \"in\"\n", FILENAME, FNR; nfail++; nrules++; next }

# an escape the header refuses (\b \B \d \D \s \S \w \W \y \< \>)
(esc = odd_escape(arg)) != "" {
	printf "%s:%d: the check holds \\%s, which awk reads as %s where other dialects read an operator\n", FILENAME, FNR, esc, (esc == "b" ? "a backspace" : "a plain \"" esc "\"")
	nfail++
	nrules++
	next
}

{ checks++ }

op == "guard" {
	g = split_before(arg)
	o = before_o
	np = split_arrows(g, p)
	cre = anchored(p[1])
	ok = 0
	oi = o != "" ? first_match(o) : 0
	for (h = 1; h <= nst; h++) {
		if (st[h] !~ /^(\} )?(else )?if ?\(/ || header_text(st[h], cre) !~ cre)
			continue
		ok++
		if (underheader(h))
			bad(where ": \"" header_text(st[h]) "\" is the body of \"" st[h - 1] "\"")
		block(h)
		# every consequence named is a statement of the body of its own, under
		# every #if condition of the header
		for (j = 2; j <= np; j++) {
			r[j] = 0
			for (k = bfirst; k <= blast; k++)
				if (st[k] ~ anchored(p[j]) && direct(h, k)) {
					r[j] = k
					break
				}
			if (!r[j])
				bad(where ": \"" header_text(st[h]) "\" does not end in /" p[j] "/")
			else if (!condin(scond[h], scond[r[j]]))
				bad(where ": \"" header_text(st[h]) "\" is under #if " scond[h] ", its \"" st[r[j]] "\" is not")
		}
		# no part of the body is made dead
		for (k = bfirst; k <= blast; k++)
			if (st[k] ~ /^(\} )?(else )?(if|while) ?\( *(0|false|FALSE|_FALSE) *\)/)
				bad(where ": the body of \"" header_text(st[h]) "\" holds \"" st[k] "\"")
		if (o != "" && (why = protects(h, o)) != "")
			bad(where ": " why)
		if ((c = dead_cond(h, oi)) != "")
			bad(where ": \"" header_text(st[h]) "\" is under #if " c ", which the module's build does not set")
		# the mutants of this guard
		hl = sfirst[h]
		ll = slast[h]
		e = (bclose ? slast[bclose] : slast[blast])
		mut("check put under if (0)", "sub", hl, "if (", "if (0) if (")
		f = (st[h] ~ /^\} else/ ? "} else " : "") "if (0)" (st[h] ~ /\{$/ ? " {" : "")
		mut("condition made false", "repl", hl, ll, f)
		if ((x = by_one(lines[cur_file, ll])) != "")
			mut("bound changed by one", "sub", ll, substr(x, 1, index(x, "~~") - 1), substr(x, index(x, "~~") + 2))
		for (j = 2; j <= np; j++)
			if (r[j]) {
				mut("consequence emptied", "repl", sfirst[r[j]], slast[r[j]], ";")
				mut("consequence put under if (0)", "ins", sfirst[r[j]], "if (0)", "")
			}
		if (st[h] !~ /^\}/) {
			wraps(hl, e, oi != 0 && before_mode == "before")
			mut("header alone under an #ifdef the build does not set", "wrap", hl, ll, "#ifdef CONFIG_RTW_NEVER_SET~~#endif")
		}
		if (oi) {
			last_o = 0
			for (j = nst; j >= 1; j--)
				if (st[j] ~ o) {
					last_o = j
					break
				}
			mut("check moved behind what it protects", "move", hl, e, slast[last_o])
			mut("what it protects copied ahead of it", "dup", sfirst[oi], slast[oi], hl)
		}
		mut("check taken out", "del", hl, e, "")
	}
	if (nst && !ok)
		bad(where " has no header matching /" cre "/")
	next
}

op == "then" {
	n = split_arrows(arg, p)
	cre = anchored(p[1])
	ok = 0
	for (h = 1; h <= nst; h++) {
		if (st[h] !~ /^(\} )?(else )?if ?\(/ || header_text(st[h], cre) !~ cre)
			continue
		ok = 1
		block(h)
		k = bclose ? bclose + 1 : blast + 1
		while (k <= nst && st[k] ~ /^#/)
			k++
		for (i = 2; i <= n; i++) {
			if (k > nst || st[k] !~ anchored(p[i])) {
				bad(where ": behind \"" header_text(st[h]) "\" comes \"" (k <= nst ? st[k] : "nothing") "\", not /" p[i] "/")
				break
			}
			mut("statement behind the check taken out", "del", sfirst[k], slast[k], "")
			mut("statement behind the check put under if (0)", "ins", sfirst[k], "if (0)", "")
			k++
		}
	}
	if (nst && !ok)
		bad(where " has no header matching /" cre "/")
	next
}

op == "call" {
	g = split_before(arg)
	o = before_o
	inh = ""
	if (match(g, /[ \t]+inside[ \t]+/)) {
		inh = substr(g, RSTART + RLENGTH)
		g = substr(g, 1, RSTART - 1)
	}
	# the first live statement ^S$: not the body of an if/else/while/for
	# without braces, in no block opened by if (0) and, with no "before",
	# on the function's unconditional path (its outermost block); when
	# none is live, the first of any kind says why
	k = 0
	k0 = 0
	for (j = 1; j <= nst; j++) {
		if (st[j] !~ anchored(g))
			continue
		if (!k0)
			k0 = j
		if (!conditional(j, o == "", inh)) {
			k = j
			break
		}
	}
	oi = o != "" ? first_match(o) : 0
	if (nst && !k0)
		bad(where " has no statement matching /" anchored(g) "/")
	else if (k0 && !k)
		bad(where ": \"" st[k0] "\" is not on the unconditional path of its function (the body of an if, else or loop, or in a block that one opens)" (inh != "" ? " (not inside a header /" inh "/)" : o != "" ? "" : "; a call that must stand in a branch says so with \"inside\", one that must stand before something with \"before\""))
	else if (k && o != "" && (why = protects(k, o)) != "")
		bad(where ": " why)
	else if (k && (c = dead_cond(k, oi)) != "")
		bad(where ": \"" st[k] "\" is under #if " c ", which the module's build does not set")
	else if (k && o == "" && inh == "" && (why = left_before(k)) != "")
		bad(where ": \"" st[k] "\" stands behind \"" why "\", which always leaves the function")
	if (k) {
		# not for a statement that closes a block (the end of a do-while): the line ahead of it is inside the block
		if (o == "" && inh == "" && st[k] !~ /^\}/) {
			mut("statement put behind a return", "ins", sfirst[k], "return;", "")
			mut("statement put behind a goto", "ins", sfirst[k], "goto rtw_unrelated_label;", "")
		}
		mut("statement taken out", "del", sfirst[k], slast[k], "")
		mut("statement put under if (0)", "ins", sfirst[k], "if (0)", "")
		mut("statement put under an unrelated if", "ins", sfirst[k], "if (rtw_unrelated_flag)", "")
		if ((x = by_one(lines[cur_file, slast[k]])) != "")
			mut("bound changed by one", "sub", slast[k], substr(x, 1, index(x, "~~") - 1), substr(x, index(x, "~~") + 2))
		if (st[k] !~ /\{$/ && st[k] !~ /^return /)
			wraps(sfirst[k], slast[k], inh == "" && before_mode == "before")
		if (oi > k) {
			last_o = 0
			for (j = nst; j >= 1; j--)
				if (st[j] ~ o) {
					last_o = j
					break
				}
			mut("statement moved behind what it protects", "move", sfirst[k], slast[k], slast[last_o])
			mut("what it protects copied ahead of it", "dup", sfirst[oi], slast[oi], sfirst[k])
		}
	}
	next
}

op == "order" {
	n = split_arrows(arg, p)
	# no slot left from an earlier order: the search stops at a missing statement
	delete idx
	from = 1
	for (i = 1; i <= n; i++) {
		idx[i] = 0
		for (k = from; k <= nst; k++)
			if (st[k] ~ anchored(p[i])) {
				idx[i] = k
				break
			}
		if (nst && !idx[i]) {
			bad(where ": no /" anchored(p[i]) "/" (i > 1 ? " after \"" st[idx[i - 1]] "\"" : ""))
			break
		}
		from = idx[i] + 1
	}
	if (nst && idx[n]) {
		# the first (a lock, say) is taken whenever the others run
		if (underheader(idx[1]))
			bad(where ": \"" st[idx[1]] "\" is the body of \"" st[idx[1] - 1] "\"")
		for (i = 2; i <= n; i++) {
			if (!encloses(sblk[idx[1]], sblk[idx[i]]))
				bad(where ": \"" st[idx[i]] "\" is outside the block of \"" st[idx[1]] "\"")
			if (!condin(scond[idx[1]], scond[idx[i]]))
				bad(where ": \"" st[idx[1]] "\" is under #if " scond[idx[1]] ", \"" st[idx[i]] "\" is not")
		}
		# no statement of the chain between two neighbors
		for (i = 1; i < n; i++)
			for (k = idx[i] + 1; k < idx[i + 1]; k++)
				for (j = 1; j <= n; j++)
					if (j != i && j != i + 1 && st[k] ~ anchored(p[j]))
						bad(where ": \"" st[k] "\" between \"" st[idx[i]] "\" and \"" st[idx[i + 1]] "\"")
		if ((c = dead_cond(idx[1], 0)) != "")
			bad(where ": \"" st[idx[1]] "\" is under #if " c ", which the module's build does not set")
	}
	for (i = 1; i <= n; i++) {
		if (!idx[i])
			break
		mut("ordered statement taken out", "del", sfirst[idx[i]], slast[idx[i]], "")
		if (i < n && idx[i + 1])
			mut("ordered statement moved past the next", "move", sfirst[idx[i]], slast[idx[i]], slast[idx[i + 1]])
	}
	if (idx[1])
		mut("first taken only under an unrelated if", "ins", sfirst[idx[1]], "if (rtw_unrelated_flag)", "")
	if (n >= 3 && idx[n]) {
		mut("first let go and taken again around the middle", "wrap", sfirst[idx[2]], slast[idx[2]], st[idx[n]] "~~" st[idx[1]])
		wraps(sfirst[idx[1]], slast[idx[1]], 0)
	}
	next
}

# each <P> => <Q>: every statement matching P (wherever it is, a new
# function included) has before it, in its function, a live statement
# ^Q$ whose block and #if conditions enclose it
op == "each" {
	split_arrows(arg, p)
	qre = anchored(p[2])
	n = 0
	for (k = 1; k <= nst; k++) {
		if (st[k] !~ p[1])
			continue
		n++
		ok = 0
		for (j = k - 1; j >= 1 && fnb[j] == fnb[k]; j--)
			if (st[j] ~ qre && !underheader(j) && encloses(sblk[j], sblk[k]) && condin(scond[j], scond[k])) {
				ok = 1
				break
			}
		if (!ok)
			bad(where ": \"" st[k] "\" has no /" qre "/ ahead of it in its function")
		if (n == 1) {
			mut("copied into a new function", "app", sfirst[k], slast[k], "")
			if (j >= 1 && ok)
				mut("check of the first put under an unrelated if", "ins", sfirst[j], "if (rtw_unrelated_flag)", "")
		}
	}
	if (nst && !n)
		bad(where " has no statement matching /" p[1] "/")
	next
}

# held <S> => <L> => <U>: every statement ^S$ sits between a live ^L$ before
# it and a ^U$ after it, in its function, with no ^L$ or ^U$ between: the
# lock is held, from a block that encloses S, across S
op == "held" {
	split_arrows(arg, p)
	sre = anchored(p[1])
	lre = anchored(p[2])
	ure = anchored(p[3])
	n = 0
	for (k = 1; k <= nst; k++) {
		if (st[k] !~ sre)
			continue
		n++
		lk = 0
		for (j = k - 1; j >= 1 && fnb[j] == fnb[k]; j--)
			if (st[j] ~ lre || st[j] ~ ure) {
				lk = j
				break
			}
		uk = 0
		for (j = k + 1; j <= nst && fnb[j] == fnb[k]; j++)
			if (st[j] ~ lre || st[j] ~ ure) {
				uk = j
				break
			}
		if (!lk || st[lk] !~ lre)
			bad(where ": \"" st[k] "\" at line " sfirst[k] " is not after a /" lre "/ in its function")
		else if (underheader(lk))
			bad(where ": \"" st[lk] "\" before line " sfirst[k] " is the body of \"" st[lk - 1] "\"")
		else if (!encloses(sblk[lk], sblk[k]) || !condin(scond[lk], scond[k]))
			bad(where ": \"" st[lk] "\" does not enclose line " sfirst[k])
		else if (!uk || st[uk] !~ ure || !encloses(sblk[lk], sblk[uk]))
			bad(where ": \"" st[k] "\" at line " sfirst[k] " is not followed by /" ure "/ in the lock's block")
		if (n == 1) {
			mut("copied into a new function", "app", sfirst[k], slast[k], "")
			if (lk)
				mut("lock taken only under an unrelated if", "ins", sfirst[lk], "if (rtw_unrelated_flag)", "")
			if (lk && uk)
				mut("lock let go and taken again around it", "wrap", sfirst[k], slast[k], st[uk] "~~" st[lk])
		}
	}
	if (nst && !n)
		bad(where " has no statement matching /" sre "/")
	next
}

op == "need" {
	k = first_match(arg)
	if (nst && !k)
		bad(where " has no statement matching /" arg "/")
	if (k) {
		mut("statement taken out", "del", sfirst[k], slast[k], "")
		if ((x = const_by_one(lines[cur_file, slast[k]])) != "")
			mut("constant changed by one", "sub", slast[k], substr(x, 1, index(x, "~~") - 1), substr(x, index(x, "~~") + 2))
	}
	next
}

op == "never" {
	k = first_match(arg)
	if (nst && k)
		bad(where " has the statement \"" st[k] "\"")
	next
}

op == "only" {
	split_arrows(arg, p)
	for (k = 1; k <= nst; k++)
		if (st[k] ~ p[1] && st[k] !~ p[2]) {
			bad(where ": \"" st[k] "\" matches /" p[1] "/ but not /" p[2] "/")
			break
		}
	next
}

op == "count" {
	want = $2
	re = arg
	sub(/^[0-9]+[ \t]+/, "", re)
	c = 0
	k1 = 0
	for (k = 1; k <= nst; k++)
		if (st[k] ~ re) {
			c++
			if (!k1)
				k1 = k
		}
	if (nst && c != want)
		bad(where " has " c " statements matching /" re "/, not " want)
	if (k1) {
		mut("counted statement taken out", "del", sfirst[k1], slast[k1], "")
		if (st[k1] !~ /\{$/)
			mut("counted statement doubled", "dup", sfirst[k1], slast[k1], slast[k1] + 1)
	}
	next
}

{ printf "%s:%d: unknown check \"%s\"\n", FILENAME, FNR, op; nfail++; nrules++ }

END {
	if (known_failed)
		exit 2
	done_rule()
	if (gen)
		exit nfail ? 1 : 0
	if (nfail) {
		printf "source rules: %d of %d failed\n", nfail, nrules
		exit 1
	}
	printf "source rules: %d of %d held\n", nrules, nrules
}

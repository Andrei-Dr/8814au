# SPDX-License-Identifier: GPL-2.0
#
# header-defaults.awk <header>...: the defaults the headers give a switch of
# the module's own, one name per line, for known.sh. A default is
# "#ifndef CONFIG_X" under no condition but the header's include guard, and
# on the next line "#define CONFIG_X" with a value other than 0: a build that
# does not define the name itself sets it. The include guard is an
# "#ifndef NAME" whose next line defines NAME; the "#else" or "#elif" branch
# of any condition is a condition of its own. header-defaults.test/ holds
# the cases (make selftest).
FNR == 1 { depth = 0; want = "" }
{
	if (want != "") {
		if ($0 ~ ("^[ \t]*#[ \t]*define[ \t]+" want "([ \t]|$)")) {
			if (want !~ /^CONFIG_/)
				guard[depth] = 1
			else if (top && $0 ~ ("^[ \t]*#[ \t]*define[ \t]+" want "[ \t]+[^ \t]") &&
			    $0 !~ ("^[ \t]*#[ \t]*define[ \t]+" want "[ \t]+0[ \t]*(/[*/].*)?$"))
				print want
		}
		want = ""
	}
	if ($0 ~ /^[ \t]*#[ \t]*if/) {
		top = 1
		for (i = 1; i <= depth; i++)
			if (!guard[i])
				top = 0
		guard[++depth] = 0
		if ($0 ~ /^[ \t]*#[ \t]*ifndef[ \t]+[A-Za-z0-9_]+[ \t]*$/) {
			want = $0
			sub(/^[ \t]*#[ \t]*ifndef[ \t]+/, "", want)
			sub(/[ \t]*$/, "", want)
		}
	} else if ($0 ~ /^[ \t]*#[ \t]*(else|elif)/ && depth > 0)
		guard[depth] = 0
	else if ($0 ~ /^[ \t]*#[ \t]*endif/ && depth > 0)
		depth--
}

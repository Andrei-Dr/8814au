#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the test can fail: break the rule of rtw_regd_user.h one way at
# a time in a scratch copy, rebuild, and require the test run to fail. A
# mutant that survives means that rule is not tested; a pattern that no
# longer matches the header is an error too, so this list cannot silently rot.
#
# Each entry: name | perl substitution applied to the whole header.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
hdr=rtw_regd_user.h
# a kill counts only with a failure line the harness prints: main.c:42
MV_FAIL='^FAIL [a-z_0-9]+:[0-9]+: '
. ../lib/mutant-verdict.sh
mv_init

run() {
	make -s -C "$tmp" INC=. WARN=-w regd_user_test >"$tmp/build.log" 2>&1 &&
		sh -c '"$0" >"$1" 2>&1' "$tmp/regd_user_test" "$tmp/run.log" 2>/dev/null
}

fresh() {
	rm -rf "$tmp" && mkdir -p "$tmp" && cp Makefile main.c "$inc/$hdr" "$tmp"/ || exit 2
}

mutant() {
	name=$1 subst=$2
	fresh
	perl -0pi -e "$subst" "$tmp/$hdr"
	if cmp -s "$inc/$hdr" "$tmp/$hdr"; then
		mv_abort "$name" "STALE: the pattern does not match $hdr"
		return
	fi
	run
	rc=$?
	mv_judge "$name" "$rc" "$tmp/run.log" "$tmp/build.log"
}

# the scratch copy itself must pass, or every mutant would look killed
fresh
if ! run; then
	echo "the unchanged scratch copy fails (see $tmp/build.log, $tmp/run.log)"
	exit 2
fi

mutant "the module parameter takes any number but 0 as on" \
	's/\treturn v == 0 \|\| v == 1;/\treturn true;/'
mutant "the module parameter takes a negative number" \
	's/\treturn v == 0 \|\| v == 1;/\treturn v <= 1;/'
mutant "the module parameter takes 2" \
	's/\treturn v == 0 \|\| v == 1;/\treturn v >= 0 \&\& v <= 2;/'
mutant "the module parameter refuses 0" \
	's/\treturn v == 0 \|\| v == 1;/\treturn v == 1;/'
mutant "the module parameter refuses 1" \
	's/\treturn v == 0 \|\| v == 1;/\treturn v == 0;/'
mutant "a hint changes the plan with the module parameter off" \
	's/\tif \(!enabled \|\| locked\)/\tif (locked)/'
mutant "a hint changes the plan the EEPROM fixes" \
	's/\tif \(!enabled \|\| locked\)/\tif (!enabled)/'
mutant "no hint ever changes the plan" \
	's/\tif \(!enabled \|\| locked\)/\tif (enabled || locked)/'
mutant "00 restores while the loaded plan is in force" \
	's/\t\treturn user \? RTW_REGD_USER_RESTORE : RTW_REGD_USER_KEEP;/\t\treturn RTW_REGD_USER_RESTORE;/'
mutant "00 never restores" \
	's/\t\treturn user \? RTW_REGD_USER_RESTORE : RTW_REGD_USER_KEEP;/\t\treturn RTW_REGD_USER_KEEP;/'
mutant "00 is taken for a country" \
	's/\tif \(rtw_regd_alpha2_is_world\(a0, a1\)\)\n\t\treturn user \? RTW_REGD_USER_RESTORE : RTW_REGD_USER_KEEP;\n//'
mutant "any alpha2 that starts with 0 is the world" \
	's/\treturn a0 == .0. && a1 == .0.;/\treturn a0 == \x270\x27;/'
mutant "a country without a plan is applied" \
	's/\tif \(!rtw_regd_alpha2_is_country\(a0, a1\) \|\| !known\)/\tif (!rtw_regd_alpha2_is_country(a0, a1))/'
mutant "what is not two letters is applied when a plan is found for it" \
	's/\tif \(!rtw_regd_alpha2_is_country\(a0, a1\) \|\| !known\)/\tif (!known)/'
mutant "one letter is enough for a country" \
	's/\treturn rtw_regd_alpha\(a0\) && rtw_regd_alpha\(a1\);/\treturn rtw_regd_alpha(a0) || rtw_regd_alpha(a1);/'
mutant "a digit is a letter" \
	's/\treturn c >= .A. && c <= .Z.;/\treturn c >= \x270\x27 \&\& c <= \x27Z\x27;/'
mutant "lowercase letters are no country" \
	's/\tc = rtw_regd_alpha_upper\(c\);\n//'
mutant "the country in force is applied again at every repeat" \
	's/\tif \(rtw_regd_alpha2_code\(a0, a1\) == user\)\n\t\treturn RTW_REGD_USER_KEEP;\n//'
mutant "bg is another country than BG" \
	's/\(unsigned char\)rtw_regd_alpha_upper\(a0\) << 8\) \| \(unsigned char\)rtw_regd_alpha_upper\(a1\);/(unsigned char)a0 << 8) | (unsigned char)a1;/'
mutant "BG and GB are one country" \
	's/\(unsigned char\)rtw_regd_alpha_upper\(a0\) << 8\) \| \(unsigned char\)rtw_regd_alpha_upper\(a1\);/(unsigned char)rtw_regd_alpha_upper(a0)) + (unsigned char)rtw_regd_alpha_upper(a1);/'
mutant "the country applied is not the one in force afterwards" \
	's/\tif \(act == RTW_REGD_USER_COUNTRY\)\n\t\treturn rtw_regd_alpha2_code\(a0, a1\);\n//'
mutant "a restore leaves the hint's country in force" \
	's/\tif \(act == RTW_REGD_USER_RESTORE\)\n\t\treturn 0;\n//'
mutant "a hint that changed nothing clears the country in force" \
	's/\treturn user;\n\}/\treturn 0;\n}/'
mutant "the letters of a country's number are swapped" \
	's/\talpha2\[0\] = \(char\)\(code >> 8\);\n\talpha2\[1\] = \(char\)\(code & 0xff\);/\talpha2[1] = (char)(code >> 8);\n\talpha2[0] = (char)(code \& 0xff);/'
mutant "a change is never owed" \
	's/\treturn user != done;/\treturn false;/'
mutant "a change is owed as long as the user has a country" \
	's/\treturn user != done;/\treturn user != 0;/'
mutant "a change is owed when nothing is" \
	's/\tif \(!pending\)\n\t\treturn RTW_REGD_USER_NOTHING;\n//'
mutant "a change is never queued to the thread that runs" \
	's/\tif \(thread\)\n\t\treturn RTW_REGD_USER_QUEUE;\n//'
mutant "a change is made in the notifier although the command thread has run" \
	's/\tif \(notifier && !thread_seen && !suspended\)/\tif (notifier \&\& !suspended)/'
mutant "a change is made in the notifier while the adapter is suspended" \
	's/\tif \(notifier && !thread_seen && !suspended\)/\tif (notifier \&\& !thread_seen)/'
mutant "a change is made where the command thread starts" \
	's/\tif \(notifier && !thread_seen && !suspended\)/\tif (!thread_seen \&\& !suspended)/'
mutant "a change is never made in the notifier: an adapter that was never up does not follow" \
	's/\tif \(notifier && !thread_seen && !suspended\)\n\t\treturn RTW_REGD_USER_HERE;\n//'
mutant "a change that finds the thread stopped is made at once, wherever" \
	's/\treturn RTW_REGD_USER_LATER;/\treturn RTW_REGD_USER_HERE;/'
mutant "the plan and its country share bits of the word ethtool -S reads" \
	's/\treturn \(\(chplan & 0xff\) << 16\) \| \(country & 0xffff\);/\treturn ((chplan \& 0xff) << 8) | (country \& 0xffff);/'
mutant "the plan is read from the bits of the country" \
	's/\treturn \(applied >> 16\) & 0xff;/\treturn (applied >> 8) \& 0xff;/'
mutant "the country is read without its first letter" \
	's/\treturn applied & 0xffff;/\treturn applied \& 0xff;/'

rm -rf "$tmp"
mv_summary

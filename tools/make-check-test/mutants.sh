#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the test can fail: break the root check target one way at a time
# in a scratch copy of the root Makefile and require test.sh to fail on it. A
# mutant that survives means that property is not tested; a pattern that no
# longer matches the Makefile is an error too, so this list cannot silently rot.
#
# Each entry: name | perl substitution applied to the whole Makefile.
set -u
cd "$(dirname "$0")" || exit 2
top=../../Makefile
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with a failure line the harness prints:
# test.sh:22,25,29,36
MV_FAIL='^FAIL (a failing tool first|two passing tools)'
. ../lib/mutant-verdict.sh
mv_init

fresh() {
	rm -rf "$tmp" && mkdir -p "$tmp" && cp "$top" "$tmp/Makefile" || exit 2
}

run() {
	ROOT="$tmp" sh ./test.sh >"$tmp/run.log" 2>&1
}

mutant() {
	name=$1 subst=$2
	fresh
	perl -0pi -e "$subst" "$tmp/Makefile"
	if cmp -s "$top" "$tmp/Makefile"; then
		mv_abort "$name" "STALE: the pattern does not match the Makefile"
		return
	fi
	run
	rc=$?
	mv_judge "$name" "$rc" "$tmp/run.log" "$tmp/build.log"
}

# the scratch copy itself must pass, or every mutant would look killed
fresh
if ! run; then
	echo "the unchanged scratch copy fails (see $tmp/run.log)"
	exit 2
fi

mutant "the first failure ends the run again" \
	's/\t\telse f=\$\$\(\(f \+ 1\)\); failed="\$\$failed \$\$d"; fi; \\\n/\t\telse exit 1; fi; \\\n/'
mutant "a failure does not fail the run" \
	's/; exit 1; fi$//m'
mutant "the passes are not counted" \
	's/then p=\$\$\(\(p \+ 1\)\);/then :;/'
mutant "the count says every tool passed" \
	's/echo "check: \$\$p of /echo "check: \$(words \$(HOST_CHECKS)) of /'
mutant "the tools that failed are not named" \
	's/echo "check: \$\$f failed:\$\$failed"/echo "check: \$\$f failed"/'

rm -rf "$tmp"
mv_summary

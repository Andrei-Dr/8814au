# SPDX-License-Identifier: GPL-2.0
#
# The mutants of the rule engine itself (../source-rules-test: rules.c, the
# engine, and rx.c, its translation of awk's patterns): wrong edits a
# maintainer could make, each of which the engine's own checks must fail.
#
#   make check          every record of engine.mutants still changes its file
#                       and the mutated file compiles (check.sh)
#   make mutants        each mutant built (sanitizers, -O0) and run through
#                       rx-test, rx-pairs.sh, the rules, selftest.sh,
#                       mutant-diff.sh and engine-diff.sh to the first that
#                       fails (mutants.sh; MUTANT_JOBS=<n> runs n at once,
#                       MUTANT_ONLY=<text> narrows them)
#
.PHONY: check mutants clean

check:
	@sh ./check.sh

mutants:
	@sh ./mutants.sh

clean:
	rm -rf mutant.*

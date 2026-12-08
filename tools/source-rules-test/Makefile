# SPDX-License-Identifier: GPL-2.0
#
# Rules about driver code that no host test compiles: handlers of ioctls,
# proc files and parameter files, and teardown steps, whose behavior rests on
# lines the module must keep (rules.awk says how a rule reads).
#
#   make check          every rule of *.rules against the tree, then every
#                       mutant of *.mutants: each takes a line a rule stands
#                       on out of a scratch copy, and the rules must fail
#   make rules          the rules alone
#   make mutants        the mutants alone (MUTANT_ONLY=<text> narrows them)
#
SRC ?= ../..

.PHONY: check rules mutants clean

check: rules mutants

rules:
	@SRC=$(SRC) awk -f rules.awk *.rules

mutants:
	@SRC=$(SRC) sh mutants.sh

clean:
	rm -rf mutant.tmp mutant.tmp.log

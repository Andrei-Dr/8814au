# SPDX-License-Identifier: GPL-2.0
#
# Rules about driver code that no host test compiles: handlers of ioctls,
# proc files and parameter files, and teardown steps, whose behavior rests on
# a check the module must keep, with what the check does when it trips, ahead
# of what it protects (rules.awk says how a rule reads).
#
#   make check          every rule of *.rules against the tree, then every
#                       mutant: for each check, the mutants rules.awk makes
#                       (the check made dead or false, its consequence
#                       emptied or made dead, the check moved behind what it
#                       protects, the statement taken out), and the broken
#                       checks of regression.mutants; the rules must fail on
#                       each of them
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
	rm -rf mutant.tmp mutant.tmp.log mutant.tmp.gen

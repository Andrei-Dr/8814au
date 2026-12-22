#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# The drift rules of the API manifest (api/), with python3's standard library
# only. Each rule prints its name and fails the run; every rule is run so that
# one look shows every drift.
#
#   C1  tools/api-manifest/gen.py --check: every generated file equals what the
#       source makes now; the generator's parameter count equals the one
#       tools/param-docs-test counts from the same source
#   C2  every file of api/ matches its schema in api/schema/ (a validator of the
#       JSON Schema subset in use: tools/api-manifest/schema.py); a file without a
#       schema, a schema without a file or an unchecked keyword fails
#   C3  the catalog (api/openrpc.json) and the nl80211 map name only what the
#       facts and the vendored uAPI names have; requirements the driver does
#       not have yet are listed in api/pending.json and printed; a stale entry
#       fails (tools/api-manifest/closure.py)
#   C4  the SDK's @op functions are exactly the catalog's methods, each with the
#       catalog's parameters and required-ness; a method not implemented yet is
#       listed in api/pending.json (tools/api-manifest/opset.py)
#   C10 the guard and condition fields the generators copy from C hold code
#       facts, not prose: they are exempt from the provenance gate only while
#       they are code (tools/api-manifest/provenance.py --code-fields)
#   C9  the SDK's core imports the standard library and pyroute2 only, pyroute2
#       from its three socket modules, and no adapter under ext/ is an @op
#       (tools/api-manifest/imports.py, policy tools/api-manifest/imports.json)
#   C6  tools/api-manifest/docs.py --check: plugin/skills is the copy of skills/,
#       file for file, and plugin/ holds no symbolic link; docs/API.md, the generated blocks
#       (the op and error tables of the skill's references, AGENTS.md's rules
#       block), the copies of tools/api-manifest/entries.json (the surfaces
#       table in both SKILL.md, AGENTS.md and README.md, the rules of each) and the skill's generated references (skills/
#       rtl8814au/references: op-*.md, schema-*.md, index.md) equal what the
#       catalog makes now, no other op-*.md or schema-*.md exists, every
#       reference is a flat references/<name>.md, skills/rtl8814au/manifest.json
#       lists every file of the skill with its content hash and nothing else
#       lies there, every reference name either entry served at the last
#       release (tools/api-manifest/released-refs.json) is still served, and
#       every op call written in AGENTS.md, README.md,
#       python/README.md and the skill's hand-written files names an op of the
#       catalog with parameters its schemas accept
#   C11 the object API (python/src/rtl8814au/_objects.py) is what
#       tools/api-manifest/objgen.py generates from the catalog now, byte for
#       byte: a hand edit, or a catalog change without objgen.py --write, fails;
#       so does a catalog the binding rule cannot map (objgen.py fails closed)
#   C5  every catalog method's x-conformance names a case module of
#       python/src/rtl8814au/conformance/cases that declares the method as its
#       OP and has cases; every case module belongs to a method
#       (tools/api-manifest/conformance_cases.py, an ast read, no import)
#   C7  the SDK's fixtures and goldens (python/tests/fixtures, golden) carry no
#       rig data: every netlink message in them is decoded attribute by
#       attribute; MACs are 02:00:00:xx:xx:xx, SSIDs allowlisted, binary or
#       untyped attributes only on the reviewed opaque list, strings and the
#       rest of the text free of addresses, host names and home paths; the
#       hand-written docs (docs/, skills/, the READMEs) get the same text scan
#       line by line (tools/api-manifest/leakscan.py, its policy leakscan.json)
#   C12 every reference file of the skill (skills/rtl8814au/references/**/*.md)
#       holds at most 200 lines (tools/api-manifest/skill.py, read from disk)
#   C13 every op of the catalog heads exactly one op reference of the skill
#       (references/op-*.md: `# <op>` or `## <op>`), and every op-like heading
#       there names an op of the catalog (tools/api-manifest/skill.py)
#   C14 each entry's SKILL.md (skills/rtl8814au, skills/rtl8814au-mcp) holds at
#       most 2048 bytes and opens with frontmatter: name its directory, a
#       one-line description of at most 200 characters
#   C15 every reference opens with its context header: H1, a one-line
#       description, "Parent skill: rtl8814au" (after its comment lines)
#   C16 SKILL.md names index and every hand-written reference, the MCP entry
#       index and every hand-written shared one (not the SDK-only install, cli,
#       object-api, llm-harness, mcp), both only references that exist;
#       index.md links every shared reference and no SDK-only one
#   C17 every relative link in AGENTS.md, README.md, FAQ.md, python/README.md,
#       docs/ and the skill resolves: the file exists, an anchor is a heading
#       of its target (GitHub's slug) or an explicit id there
#   C18 every op name in backticks in both SKILL.md, the hand-written references
#       and AGENTS.md is an op of the catalog or one api/pending.json lists
#   C20 skills/rtl8814au-mcp/manifest.json lists exactly what the MCP entry
#       serves (its SKILL.md, the shared references); none of those holds
#       CLI-only syntax (--flag, python -m rtl8814au) outside a CLI label, and
#       their relative links land on served files
#       (C14-C18, C20: tools/api-manifest/skill.py, read from disk)
#   C19 the agent docs lost nothing when they became the skill: every sentence,
#       table row and line of code of the hand-written agent docs at the base
#       (tools/api-manifest/preserve-base.json) is in AGENTS.md, README.md,
#       FAQ.md, python/README.md, docs/ or the skill, or preserve-drops.json
#       says where it is restated (checked) or why it was dropped; every op and
#       error code the old docs named is still named (tools/api-manifest/preserve.py)
#
# Environment: ROOT (the tree, default ../..) and PYTHON, so that mutants.sh can
# run it on scratch copies.
set -u
LC_ALL=C
export LC_ALL
here=$(cd "$(dirname "$0")" && pwd) || exit 2
ROOT=$(cd "${ROOT:-$here/../..}" && pwd) || exit 2
PYTHON=${PYTHON:-python3}
GEN="$PYTHON -B -I $here/../api-manifest/gen.py --root $ROOT"
fail=0
notrun=

rule() { # rule <id> <cmd...>; exit status 3 = the rule did not run here (NOT RUN, never ok)
	id=$1; shift
	out=$("$@" 2>&1); rc=$?
	if [ $rc -eq 0 ]; then
		echo "$id ok: $(printf '%s\n' "$out" | tail -1)"
	elif [ $rc -eq 3 ]; then
		echo "$id NOT RUN: $(printf '%s\n' "$out" | tail -1)"
		notrun="$notrun $id"
	else
		printf '%s\n' "$out" | sed "s/^/$id: /"
		echo "$id FAILED"
		fail=1
	fi
}

count() {
	pd=$(ROOT="$ROOT" sh "$here/../param-docs-test/check.sh" 2>&1) || { echo "param-docs-test fails: $pd"; return 1; }
	want=$(printf '%s\n' "$pd" | sed -n 's/^\([0-9][0-9]*\) parameters documented.*/\1/p')
	have=$($PYTHON -B -I -c 'import json,sys; print(json.load(open(sys.argv[1]))["count"])' "$ROOT/api/params.json") || return 1
	[ -n "$want" ] && [ "$want" = "$have" ] || { echo "count: api/params.json has $have parameters, param-docs-test counts $want"; return 1; }
	echo "$have parameters in api/params.json and in param-docs-test"
}

rule C1 $GEN --check
rule C1-count count
rule C2 $PYTHON -B -I $here/../api-manifest/schema.py $ROOT
rule C3 $PYTHON -B -I $here/../api-manifest/closure.py $ROOT
rule C4 $PYTHON -B -I $here/../api-manifest/opset.py $ROOT
rule C10 $PYTHON -B -I $here/../api-manifest/provenance.py --code-fields $ROOT
rule C9 $PYTHON -B -I $here/../api-manifest/imports.py $ROOT
rule C6 $PYTHON -B -I $here/../api-manifest/docs.py --check --root $ROOT
rule C11 $PYTHON -B -I $here/../api-manifest/objgen.py --root $ROOT --check
rule C5 $PYTHON -B -I $here/../api-manifest/conformance_cases.py $ROOT
rule C7 $PYTHON -B -I $here/../api-manifest/leakscan.py --root $ROOT
rule C12 $PYTHON -B -I $here/../api-manifest/skill.py --rule C12 --root $ROOT
rule C13 $PYTHON -B -I $here/../api-manifest/skill.py --rule C13 --root $ROOT
for r in C14 C15 C16 C17 C18 C20; do
	rule $r $PYTHON -B -I $here/../api-manifest/skill.py --rule $r --root $ROOT
done
rule C19 $PYTHON -B -I $here/../api-manifest/preserve.py --check --root $ROOT
[ "$fail" -eq 0 ] || { echo "api-manifest-test: FAILED"; exit 1; }
if [ -n "$notrun" ]; then
	echo "api-manifest-test: the rules that ran pass; not run here:$notrun"
else
	echo "api-manifest-test: all rules pass"
fi

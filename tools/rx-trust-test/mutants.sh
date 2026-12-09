#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: remove one rule at a time from a scratch
# copy of the header, rebuild, and require the test run to fail. A mutant
# that survives means that rule is not tested; a pattern that no longer
# matches the source is an error too, so this list cannot silently rot.
#
# Each entry: name | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
file=rtw_rx_trust.h
tmp=mutant.tmp
fail=0 total=0

mutant() {
	name=$1 subst=$2
	total=$((total + 1))
	rm -rf "$tmp" && mkdir "$tmp" || exit 2
	cp "$inc/$file" "$tmp"/
	perl -0pi -e "$subst" "$tmp/$file"
	if cmp -s "$inc/$file" "$tmp/$file"; then
		echo "STALE    $name: the pattern does not match $file"
		fail=$((fail + 1))
		return
	fi
	# a removed rule may leave a variable unused: warnings are not the point here
	if ! make -s OUT="$tmp/t" INC="$tmp" WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1; then
		echo "NOBUILD  $name (see $tmp/build.log)"
		fail=$((fail + 1))
		return
	fi
	if "$tmp/t" >"$tmp/run.log" 2>&1; then
		echo "SURVIVED $name"
		fail=$((fail + 1))
	else
		echo "killed   $name"
	fi
}

mutant "an unprotected frame is trusted on a link with a key" \
	's/return key_set \? RTW_RX_UNVOUCHED : RTW_RX_TRUSTED;/return RTW_RX_TRUSTED;/'
mutant "a link without a key has no frame it trusts" \
	's/return key_set \? RTW_RX_UNVOUCHED : RTW_RX_TRUSTED;/return RTW_RX_UNVOUCHED;/'
mutant "the key is asked the wrong way round" \
	's/return key_set \? RTW_RX_UNVOUCHED : RTW_RX_TRUSTED;/return key_set ? RTW_RX_TRUSTED : RTW_RX_UNVOUCHED;/'
mutant "a packet number that is behind does not matter" \
	's/return stale \? RTW_RX_STALE : RTW_RX_TRUSTED;/return RTW_RX_TRUSTED;/'
mutant "every protected frame is stale" \
	's/return stale \? RTW_RX_STALE : RTW_RX_TRUSTED;/return RTW_RX_STALE;/'
mutant "protection is read the wrong way round" \
	's/\tif \(!is_protected\)\n/\tif (is_protected)\n/'
mutant "an unvouched frame is held against the peer'\''s frames and remembered among them" \
	's/trust == RTW_RX_UNVOUCHED \? &m->anyone : &m->peer;/\&m->peer;/'
mutant "the peer'\''s frames are held against anyone'\''s" \
	's/trust == RTW_RX_UNVOUCHED \? &m->anyone : &m->peer;/\&m->anyone;/'
mutant "the two memories are taken for each other" \
	's/trust == RTW_RX_UNVOUCHED \? &m->anyone : &m->peer;/trust == RTW_RX_UNVOUCHED ? \&m->peer : \&m->anyone;/'
mutant "a stale frame is held against anyone'\''s frames" \
	's/trust == RTW_RX_UNVOUCHED \? &m->anyone : &m->peer;/trust != RTW_RX_TRUSTED ? \&m->anyone : \&m->peer;/'
mutant "the peer'\''s memory starts at a number a first frame can have" \
	's/m->peer = 0xffff;/m->peer = 0;/'
mutant "anyone'\''s memory starts at a number a first frame can have" \
	's/m->anyone = 0xffff;/m->anyone = 0;/'
mutant "a frame is a duplicate without the Retry bit" \
	's/if \(retry && \*last == seq_ctrl\)/if (*last == seq_ctrl)/'
mutant "the Retry bit is read the wrong way round" \
	's/if \(retry && \*last == seq_ctrl\)/if (!retry \&\& *last == seq_ctrl)/'
mutant "the fragment number is not compared" \
	's/if \(retry && \*last == seq_ctrl\)/if (retry \&\& (*last >> 4) == (seq_ctrl >> 4))/'
mutant "no frame is ever a duplicate" \
	's/(\tif \(retry && \*last == seq_ctrl\)\n\t\treturn) 1;/$1 0;/'
mutant "a stale frame is remembered" \
	's/\tif \(trust != RTW_RX_STALE\)\n\t\t\*last = seq_ctrl;/\t*last = seq_ctrl;/'
mutant "nothing is remembered" \
	's/\tif \(trust != RTW_RX_STALE\)\n\t\t\*last = seq_ctrl;\n//'
mutant "only a stale frame is remembered" \
	's/\tif \(trust != RTW_RX_STALE\)\n(\t\t\*last = seq_ctrl;)/\tif (trust == RTW_RX_STALE)\n$1/'
mutant "an unvouched frame is not remembered" \
	's/\tif \(trust != RTW_RX_STALE\)\n(\t\t\*last = seq_ctrl;)/\tif (trust == RTW_RX_TRUSTED)\n$1/'
mutant "an unvouched frame takes part in the session" \
	's/return trust != RTW_RX_UNVOUCHED;/return 1;/'
mutant "a stale frame goes past the session, uncounted there" \
	's/return trust != RTW_RX_UNVOUCHED;/return trust == RTW_RX_TRUSTED;/'
mutant "only an unvouched frame takes part in the session" \
	's/return trust != RTW_RX_UNVOUCHED;/return trust == RTW_RX_UNVOUCHED;/'
mutant "every fragment joins" \
	's/return trust == RTW_RX_TRUSTED \|\| !queued_trusted;/return 1;/'
mutant "an untrusted fragment is refused where nothing of the peer waits" \
	's/return trust == RTW_RX_TRUSTED \|\| !queued_trusted;/return trust == RTW_RX_TRUSTED;/'
mutant "no fragment joins an MSDU of the peer" \
	's/return trust == RTW_RX_TRUSTED \|\| !queued_trusted;/return !queued_trusted;/'
mutant "a stale fragment joins an MSDU of the peer" \
	's/return trust == RTW_RX_TRUSTED \|\| !queued_trusted;/return trust != RTW_RX_UNVOUCHED || !queued_trusted;/'
mutant "an unvouched fragment joins an MSDU of the peer" \
	's/return trust == RTW_RX_TRUSTED \|\| !queued_trusted;/return trust != RTW_RX_STALE || !queued_trusted;/'
mutant "no fragment is a copy" \
	's/(int first, int continues\)\n\{\n)/$1\treturn 0;\n/'
mutant "the tail'\''s own number is no copy" \
	's/if \(pn <= tail_pn\)/if (pn < tail_pn)/'
mutant "a number the MSDU used is no copy" \
	's/\tif \(pn <= tail_pn\)\n\t\treturn 1;\n//'
mutant "the next number under another sequence number is let in" \
	's/return ccmp && !first && pn == tail_pn \+ 1 && !continues;/return 0;/'
mutant "TKIP is held to consecutive numbers" \
	's/return ccmp && !first && pn == tail_pn/return !first \&\& pn == tail_pn/'
mutant "the peer'\''s next MSDU is a copy" \
	's/return ccmp && !first && pn/return ccmp \&\& pn/'
mutant "the real next fragment is a copy" \
	's/pn == tail_pn \+ 1 && !continues;/pn == tail_pn + 1;/'
mutant "every later number is held to the next" \
	's/pn == tail_pn \+ 1 && !continues;/pn >= tail_pn + 1 \&\& !continues;/'

rm -rf "$tmp"
echo "mutants: $((total - fail)) of $total killed"
[ "$fail" = 0 ]

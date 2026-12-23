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
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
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
mutant "the peer'\''s memory starts out holding a number" \
	's/m->has_peer = 0;/m->has_peer = 1;/'
mutant "anyone'\''s memory starts out holding a number" \
	's/m->has_anyone = 0;/m->has_anyone = 1;/'
mutant "the memory starts out holding number 4095 fragment 15, the has-value bits not asked (55a)" \
	's/m->peer = 0;/m->peer = 0xffff;/; s/m->anyone = 0;/m->anyone = 0xffff;/; s/if \(retry && \*has && \*last == seq_ctrl\)/if (retry \&\& *last == seq_ctrl)/'
mutant "the has-value bit is not asked" \
	's/if \(retry && \*has && \*last == seq_ctrl\)/if (retry \&\& *last == seq_ctrl)/'
mutant "the has-value bit is read the wrong way round" \
	's/if \(retry && \*has && \*last == seq_ctrl\)/if (retry \&\& !*has \&\& *last == seq_ctrl)/'
mutant "a remembered frame leaves the memory empty" \
	's/\t\t\*has = 1;\n//'
mutant "a stale frame fills an empty memory" \
	's/(\t\t\*last = seq_ctrl;\n)\t\t\*has = 1;\n\t\}\n/$1\t}\n\t*has = 1;\n/'
mutant "the has-value bits are taken for each other" \
	's/trust == RTW_RX_UNVOUCHED \? &m->has_anyone : &m->has_peer;/trust == RTW_RX_UNVOUCHED ? \&m->has_peer : \&m->has_anyone;/'
mutant "the peer'\''s has-value bit stands for both memories" \
	's/trust == RTW_RX_UNVOUCHED \? &m->has_anyone : &m->has_peer;/\&m->has_peer;/'
mutant "anyone'\''s has-value bit stands for both memories" \
	's/trust == RTW_RX_UNVOUCHED \? &m->has_anyone : &m->has_peer;/\&m->has_anyone;/'
mutant "a frame is a duplicate without the Retry bit" \
	's/if \(retry && \*has && \*last == seq_ctrl\)/if (*has \&\& *last == seq_ctrl)/'
mutant "the Retry bit is read the wrong way round" \
	's/if \(retry && \*has && \*last == seq_ctrl\)/if (!retry \&\& *has \&\& *last == seq_ctrl)/'
mutant "the fragment number is not compared" \
	's/if \(retry && \*has && \*last == seq_ctrl\)/if (retry \&\& *has \&\& (*last >> 4) == (seq_ctrl >> 4))/'
mutant "no frame is ever a duplicate" \
	's/(\tif \(retry && \*has && \*last == seq_ctrl\)\n\t\treturn) 1;/$1 0;/'
mutant "a stale frame is remembered" \
	's/\tif \(trust != RTW_RX_STALE\) \{\n\t\t\*last = seq_ctrl;\n\t\t\*has = 1;\n\t\}/\t*last = seq_ctrl;\n\t*has = 1;/'
mutant "nothing is remembered" \
	's/\tif \(trust != RTW_RX_STALE\) \{\n\t\t\*last = seq_ctrl;\n\t\t\*has = 1;\n\t\}\n//'
mutant "only a stale frame is remembered" \
	's/\tif \(trust != RTW_RX_STALE\) \{/\tif (trust == RTW_RX_STALE) {/'
mutant "an unvouched frame is not remembered" \
	's/\tif \(trust != RTW_RX_STALE\) \{/\tif (trust == RTW_RX_TRUSTED) {/'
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
mutant "an action frame goes to its handler whoever sent it" \
	's/\treturn linked && from_bssid;\n/\treturn 1;\n/'
mutant "a station takes a channel switch announcement from anyone" \
	's/\tcase 0:\t\t\/\* spectrum management \*\/\n//'
mutant "a station takes block ack frames from anyone" \
	's/\tcase 3:\t\t\/\* block ack \*\/\n//'
mutant "a station takes HT frames from anyone" \
	's/\tcase 7:\t\t\/\* HT \*\/\n//'
mutant "a station takes SA Query frames from anyone" \
	's/\tcase 8:\t\t\/\* SA Query \*\/\n//'
mutant "a station takes VHT frames from anyone" \
	's/\tcase 21:\t\/\* VHT \*\/\n//'
mutant "a station takes public frames only from its AP" \
	's/\tcase 0:\t\t\/\* spectrum management \*\/\n/\tcase 0:\n\tcase 4:\n/'
mutant "a station without a link takes them from the last BSSID" \
	's/\treturn linked && from_bssid;\n/\treturn from_bssid;\n/'
mutant "a linked station takes them from anyone" \
	's/\treturn linked && from_bssid;\n/\treturn linked;\n/'
mutant "an ad hoc member and an AP take them only from a BSSID" \
	's/\tif \(!infra_sta \|\| tdls_peer\)\n/\tif (tdls_peer)\n/'
mutant "a TDLS peer is held to the BSSID" \
	's/\tif \(!infra_sta \|\| tdls_peer\)\n/\tif (!infra_sta)\n/'
mutant "a TDLS peer's channel switch announcement and SA Query frames are taken" \
	's/\t\ttdls_peer = 0;\t\/\* no TDLS peer sends these \*\/\n//'
mutant "a TDLS peer's block ack, HT and VHT frames are held to the BSSID" \
	's/(\tcase 3:\t\t\/\* block ack \*\/\n\tcase 7:\t\t\/\* HT \*\/\n\tcase 21:\t\/\* VHT \*\/\n)\t\tbreak;/$1\t\ttdls_peer = 0;\n\t\tbreak;/'

rm -rf "$tmp"
echo "mutants: $((total - fail)) of $total killed"
[ "$fail" = 0 ]

#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the drift rules can fail: break a scratch copy of the tree in one
# way at a time and require check.sh to fail, naming the problem. The scratch
# tree holds what the rules read (the driver source, 8814au.conf, api/, the
# generator and the two checks); it must pass before any mutant runs, and each
# mutated file is put back before the next mutant. An edit that changes
# nothing is an error too (STALE), so this list cannot silently rot.
#
# Each entry: name | file under the tree | perl substitution applied to the
# whole file | text the check's output must contain.
set -u
cd "$(dirname "$0")" || exit 2
root=$(cd ../.. && pwd) || exit 2
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the check log of the last mutant
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
PYTHON=${PYTHON:-python3}
# a kill counts only with a failure line of check.sh that holds the mutant's
# expected text: check.sh:105 puts "<rule>: " (C1, C1-count, C2, ...) before
# each line of a failed rule, and judge_want hands mv_judge that line's shape
rule_re='C[0-9]+(-count)?: '
MV_FAIL="^$rule_re"
. ../lib/mutant-verdict.sh

mkdir -p "$tmp/tree/tools" || exit 2
for d in core hal include os_dep platform api docs skills plugin LICENSES; do
	cp -R "$root/$d" "$tmp/tree/$d" || exit 2
done
cp "$root/Makefile" "$tmp/tree/" || exit 2
mkdir -p "$tmp/tree/python/tests" && cp -R "$root/python/src" "$tmp/tree/python/src" || exit 2
cp -R "$root/python/tests/fixtures" "$tmp/tree/python/tests/fixtures" || exit 2
cp "$root/python/tests/owed.json" "$tmp/tree/python/tests/owed.json" || exit 2
cp "$root/python/README.md" "$root/python/LICENSE" "$tmp/tree/python/" || exit 2
find "$tmp/tree/python" -name __pycache__ -type d -prune -exec rm -rf {} +
for f in 8814au.conf AGENTS.md README.md FAQ.md LICENSE REUSE.toml; do
	cp "$root/$f" "$tmp/tree/" || exit 2
done
for d in api-manifest api-manifest-test param-docs-test; do
	mkdir -p "$tmp/tree/tools/$d" && cp "$root/tools/$d"/*.* "$tmp/tree/tools/$d/" 2>/dev/null
done
rm -rf "$tmp/tree/tools/api-manifest-test"/mutant.*
for d in python/tests/fixtures python/tests/golden python/src/rtl8814au/conformance/cases; do
	[ -d "$root/$d" ] || continue
	mkdir -p "$tmp/tree/$d" && cp -R "$root/$d/." "$tmp/tree/$d/" || exit 2
done

run_check() {
	ROOT="$tmp/tree" PYTHON="$PYTHON" sh "$tmp/tree/tools/api-manifest-test/check.sh" >"$tmp/check.log" 2>&1
}

# judge_want <exit of run_check>: a failed check without the expected text
# aborts; with it, the kill needs the failure line that holds the text
judge_want() {
	if [ "$1" != 0 ] && ! grep -qF -- "$want" "$tmp/check.log"; then
		mv_abort "$name" "failed without the expected line: $want" "$tmp/check.log"
		return
	fi
	esc=$(printf '%s\n' "$want" | sed 's/[.*^$+?(){}|[\]/\\&/g')
	keep=$MV_FAIL
	case $want in
	C[0-9]*': '*) MV_FAIL="^($rule_re)?$esc" ;;	# the text starts with its rule's prefix
	*) MV_FAIL="^$rule_re.*$esc" ;;
	esac
	mv_judge "$name" "$1" "$tmp/check.log"
	MV_FAIL=$keep
}

mutant() {
	name=$1 file=$2 subst=$3 want=$4
	cp "$tmp/tree/$file" "$tmp/orig" || exit 2
	perl -0pi -e "$subst" "$tmp/tree/$file"
	if cmp -s "$tmp/orig" "$tmp/tree/$file"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
	else
		run_check
		judge_want "$?"
	fi
	cp "$tmp/orig" "$tmp/tree/$file" || exit 2
}

# A mutant that adds a file the tree must not hold: name | new file under the tree | its text | wanted output.
# The file (and a directory made for it) is removed before the next mutant.
mutant_new() {
	name=$1 file=$2 text=$3 want=$4
	dir=$(dirname "$tmp/tree/$file") made=
	if [ -e "$tmp/tree/$file" ]; then
		mv_abort "$name" "STALE: $file exists already"
		return
	fi
	[ -d "$dir" ] || { mkdir -p "$dir" && made=1; } || exit 2
	printf '%s' "$text" >"$tmp/tree/$file" || exit 2
	run_check
	judge_want "$?"
	rm -f "$tmp/tree/$file"
	[ -z "$made" ] || rmdir "$dir" || exit 2
}

# C4 and C9 parse the SDK, whose code is Python 3.11: under an older Python (the GNU image has 3.9) they print
# "not run" and pass, so their mutants are skipped there and killed where a 3.11 runs this file (the Mac, and
# the Linux python:3.11 container of the gate).
py311=$($PYTHON -c 'import sys; print(int(sys.version_info >= (3, 11)))') || exit 2
skipped=0
mutant311() {
	if [ "$py311" = 1 ]; then
		mutant "$@"
	else
		echo "skipped  $1: its rule parses the SDK and needs Python 3.11 ($($PYTHON -V 2>&1) here)"
		skipped=$((skipped + 1))
	fi
}

if ! run_check; then
	echo "BASELINE the unmutated scratch tree fails the check:"
	cat "$tmp/check.log"
	exit 1
fi
# the kept logs go in a directory of this one, made after the tree took its files
mv_init

# C1: a driver change without a manifest change
mutant "a new module parameter without its conf line" os_dep/linux/os_intfs.c \
	's/^(module_param\(rtw_led_ctrl, [^\n]*\n)/$1int rtw_new_thing;\nmodule_param(rtw_new_thing, int, 0644);\n/m' \
	'not documented in 8814au.conf: rtw_new_thing'
mutant "a module parameter's perm changes" os_dep/linux/os_intfs.c \
	's/^module_param\(rtw_led_ctrl, int, 0644\);/module_param(rtw_led_ctrl, int, 0444);/m' \
	'drift: api/params.json'
mutant "a conf default changes, params.json and the id not regenerated" 8814au.conf \
	's/^#   rtw_led_ctrl=1  /#   rtw_led_ctrl=2  /m' \
	'drift: api/params.json'
mutant "a cfg80211 ops row is deleted" os_dep/linux/ioctl_cfg80211.c \
	's/^\t\.scan = cfg80211_rtw_scan,\n//m' \
	'drift: api/nl80211.json'
mutant "the driver starts reading a monitor flag" os_dep/linux/ioctl_cfg80211.c \
	's/^(static struct cfg80211_ops rtw_cfg80211_ops = \{)/static const u32 rtw_mutant_flag = MONITOR_FLAG_PLCPFAIL;\n$1/m' \
	'drift: api/nl80211.json'
mutant "a new cfg80211 call that is not classified as an event or not" os_dep/linux/ioctl_cfg80211.c \
	's/^(static struct cfg80211_ops rtw_cfg80211_ops = \{)/static void rtw_mutant(void) { cfg80211_mutant_event(0); }\n$1/m' \
	'is not classified as an event'
mutant "an ethtool stat is renamed" include/rtw_ethtool_stats.h \
	's/^RTW_STAT\(tx_acked,/RTW_STAT(tx_ackd,/m' \
	'drift: api/counters.json'
mutant "a radiotap field loses its condition" include/rtw_rx_radiotap.h \
	's/if \(in->have_signal\) \{/if (1) {/' \
	'drift: api/radiotap.json'
mutant "the Makefile renames the module, params.json and the id not regenerated" Makefile \
	's/^(ifeq \(\$\(CONFIG_USB_HCI\), y\)\nMODULE_NAME = )8814au$/${1}8814au_x/m' \
	'drift: api/params.json'
mutant "the driver limits its monitor vifs in a form the reader does not know" os_dep/linux/ioctl_cfg80211.c \
	's/if \(rcu_access_pointer\(pwdev_priv->pmon_ndev\)\) \{/if (pwdev_priv->nmon > 1) {/' \
	'limits the monitor vifs in a form this reader does not know'
mutant "the driver starts reporting a frame's TX status" core/rtw_xmit.c \
	's/^(static int rtw_inject_parse_radiotap\()/static void rtw_mutant_ack(struct sk_buff *s) { skb_complete_wifi_ack(s, 1); }\n$1/m' \
	'drift: api/radiotap.json'
mutant "the API id header is edited by hand" include/rtw_api_id.h \
	's/(#define RTW_API_ID "[0-9]+\.[0-9]+\+)[0-9a-f]{12}"/${1}000000000000"/' \
	'drift: include/rtw_api_id.h'
mutant "api.lock is bumped without a regenerated header" api/api.lock \
	's/"api": "([0-9]+)\.([0-9]+)"/"api": "$1.9$2"/' \
	'drift: include/rtw_api_id.h'
# C2: a malformed or hand-edited manifest file
mutant "a facts file is hand-edited to a malformed value" api/params.json \
	's/"perm": "0644"/"perm": "0x644"/' \
	'C2: api/params.json: $.params['
mutant "api.lock is malformed" api/api.lock \
	's/"api": "([0-9]+\.[0-9]+)"/"api": "v$1"/' \
	'C2: api/api.lock: $.api'
mutant "an op loses its signature line" api/openrpc.json \
	"s/ *\"x-signature\": \"Bring an interface up or down.\",\n//" \
	"]: missing 'x-signature'"
mutant "a signature line over 12 words" api/openrpc.json \
	"s/\"Bring an interface up or down.\"/\"Bring an interface up or down, as ip link set up or down does.\"/" \
	"].x-signature: 'Bring an interface up or down, as ip link"
mutant "a schema is emptied" api/schema/radiotap.schema.json \
	's/.*//s' \
	'C2: api/schema/radiotap.schema.json: not JSON'
mutant "a schema uses a keyword the validator does not check" api/schema/counters.schema.json \
	's/"minimum": 1\}/"minimum": 1, "multipleOf": 2}/' \
	'keywords this validator does not check: multipleOf'
# C3: a catalog or map entry about something the driver or the kernel does not have
mutant "a cfg80211 op loses its map row" api/nl80211.map.json \
	's/^    "scan": \["NL80211_CMD_TRIGGER_SCAN"\],\n//m' \
	'cfg80211 op scan: no row'
mutant "the map names a command the uAPI does not have" api/nl80211.map.json \
	's/"NL80211_CMD_TRIGGER_SCAN"/"NL80211_CMD_TRIGGER_SCANS"/' \
	'NL80211_CMD_TRIGGER_SCANS is not a uAPI command'
mutant "the map's advertised commands lose their kernel source" api/nl80211.map.json \
	's/  "advertised_source": \{[^\n]*\},\n//' \
	'advertised_commands has no advertised_source'
mutant "the map types an attribute set it does not define" api/nl80211.map.json \
	's/"list:nl80211_frequency_attr"/"list:nl80211_freq_attrs"/' \
	'names set nl80211_freq_attrs'
mutant "a param when without contains, which discovery never applies" api/openrpc.json \
	's/"when": \{"iface_role": "vif"\}/"when": {"param": "flags"}/' \
	'a param when is param and contains, nothing else'
mutant "an op on the module requires an adapter's command" api/openrpc.json \
	's/("name": "params\.set".*?"x-requires": \[\{"api": ">=1\.0"\})/$1, {"cmd": "NL80211_CMD_SET_INTERFACE"}/s' \
	'acts on no interface or adapter, so only api and param requirements'
mutant "a method requires a counter the driver does not have" api/openrpc.json \
	's/"x-requires": \[\{"iftype": "monitor"\}\]/"x-requires": [{"iftype": "monitor"}, {"counter": "rx_no_such"}]/' \
	"x-requires counter 'rx_no_such': not in the facts"
mutant "x-regplan names a plan row the driver does not have" api/openrpc.json \
	's/"chplan": \{"counter": "reg_chplan"\}/"chplan": {"counter": "reg_no_such"}/' \
	'x-regplan chplan names counter reg_no_such, which is not in the facts'
mutant "x-regplan names its parameter as a counter" api/openrpc.json \
	's/"user_hint": \{"param": "rtw_regd_user_hint"\}/"user_hint": {"counter": "rtw_regd_user_hint"}/' \
	'x-regplan user_hint names a counter; the role is a param'
mutant "x-regplan's parameter is not the one reg.set reads" api/openrpc.json \
	's/"\/sys\/module\/MODULE\/parameters\/rtw_regd_user_hint"/"\/sys\/module\/MODULE\/parameters\/rtw_regd_hint"/' \
	'x-regplan user_hint rtw_regd_user_hint is no sysfs parameter path'
# a pending entry the facts already carry: the channel plan row (api/counters.json has it)
mutant "a pending plan row the facts have caught up with" api/pending.json \
	's/"pending": \[\]/"pending": [\n    {"requires": {"counter": "reg_chplan"}, "until": "the stat table has the row"}\n  ]/' \
	'pending.json: counter reg_chplan is stale'
mutant "a method requires a command no cfg80211 op is reached by" api/openrpc.json \
	's/"x-requires": \[\{"cmd": "NL80211_CMD_SET_CHANNEL"\}/"x-requires": [{"cmd": "NL80211_CMD_AUTHENTICATE"}/' \
	'NL80211_CMD_AUTHENTICATE reaches no cfg80211 op'
mutant "a method loses an x- field" api/openrpc.json \
	's/"x-safety": "disruptive",\n      "x-idempotent": true,\n      "x-requires": \[\],/"x-idempotent": true,\n      "x-requires": [],/' \
	'link.set_state: no x-safety'
mutant "a pending requirement the facts have caught up with" api/pending.json \
	's/"pending": \[\]/"pending": [\n    {"requires": {"monitor_flag": "FCSFAIL"}, "until": "the driver reads it"}\n  ]/' \
	'monitor_flag FCSFAIL is stale'
mutant "an Rtap key reads a radiotap field the driver does not write" api/openrpc.json \
	's/"ampdu_ref": "ampdu_status"/"ampdu_ref": "tsft"/' \
	'x-rtap ampdu_ref reads'
mutant "a result reads a closed uAPI enum without its unknown twin" api/openrpc.json \
	's/"mode": \{"\$ref": "#\/components\/schemas\/TxPowerModeResult"\}/"mode": {"\$ref": "#\/components\/schemas\/TxPowerMode"}/' \
	'iface.set_txpower: the result reads the uAPI enum TxPowerMode directly'
mutant "a result twin loses its unknown form" api/openrpc.json \
	's/("DfsStateResult": \{"anyOf": \[\{"\$ref": "#\/components\/schemas\/DfsState"\}), \{"type": "string", "pattern": "\^unknown:\[0-9\]\+\$"\}\]/$1]/' \
	'DfsStateResult is not the result twin of DfsState'
mutant "a param takes a result twin" api/openrpc.json \
	's/"items": \{"\$ref": "#\/components\/schemas\/MonitorFlag"\}, "default": \[\]/"items": {"\$ref": "#\/components\/schemas\/MonitorFlagResult"}, "default": []/' \
	'param flags takes MonitorFlagResult'
mutant "a precondition is fixed by an op that cannot set the type" api/openrpc.json \
	's/"fixed_by": "iface.set_type"/"fixed_by": "iface.set_channel"/' \
	'fixed_by iface.set_channel cannot set iftype monitor'
mutant "the map's selector of a suite the driver defines differs from its #define" api/nl80211.map.json \
	's/"WLAN_CIPHER_SUITE_SMS4": "00-14-72:1"/"WLAN_CIPHER_SUITE_SMS4": "00-14-72:2"/' \
	'the driver source defines it as 00-14-72:1'
mutant "a cipher the driver offers has no suite selector" api/nl80211.map.json \
	's/, "WLAN_CIPHER_SUITE_SMS4": "00-14-72:1"//' \
	'WLAN_CIPHER_SUITE_SMS4 and ciphers has no suite selector'
mutant311 "an @op without a catalog method" python/src/rtl8814au/op_local.py \
	"s/\@op\('manifest.get'\)/\@op('manifest.got')/" \
	'@op manifest.got is not a method of the catalog'
mutant311 "an @op whose parameter differs from the catalog's" python/src/rtl8814au/op_iface.py \
	's/def iface_info\(ctx, ifname\):/def iface_info(ctx, name):/' \
	'@op iface.info takes name'
mutant "prose in a guard field" api/params.json \
	's/"guard": \["0"\]/"guard": ["copied upstream prose here"]/' \
	'is prose in a field for code'
# The inserted import lands on the line after "import time"; the check must name
# that line, read from the tree so an import added above it does not stale the
# expectation (no match leaves 1 here and the substitution reports STALE).
req_line=$(($(grep -n -m1 '^import time$' "$tmp/tree/python/src/rtl8814au/ops.py" | cut -d: -f1) + 1))
mutant311 "the core imports a third-party module" python/src/rtl8814au/ops.py \
	's/^import time$/import time\nimport requests/m' \
	"ops.py:$req_line: imports requests"
mutant311 "pyroute2 imported outside its socket modules" python/src/rtl8814au/ops.py \
	's/^import time$/import time\nfrom pyroute2 import IPRoute/m' \
	'imports pyroute2; only'
mutant311 "a scoped module imported outside its files" python/src/rtl8814au/ops.py \
	's/^import time$/import time\nimport subprocess/m' \
	'imports subprocess; only mcp_relay.py may'
mutant "a radiotap field no Rtap key reads" api/openrpc.json \
	's/"rx_flags": "rx_flags"/"rx_flags": "flags"/' \
	'the driver writes rx_flags and no Rtap key reads it'
mutant "no Rtap key reads the vendor namespace" api/openrpc.json \
	's/"vendor": "vendor_namespace", "quality": "vendor_namespace"/"vendor": "flags", "quality": "flags"/' \
	'the driver writes vendor_namespace and no Rtap key reads it'
# C6: docs that say something else than the catalog
mutant "docs/API.md is edited by hand" docs/API.md \
	's/^### iface\.info$/### iface.inf0/m' \
	'drift: docs/API.md'
mutant "the skill's op table is edited by hand" skills/rtl8814au/references/operations.md \
	's/^\| `iface\.info` \| `Interface\.info` \| read \|/| `iface.info` | `Interface.info` | reversible |/m' \
	'drift: skills/rtl8814au/references/operations.md'
mutant "an op's summary changes and the docs are not regenerated" api/openrpc.json \
	's/"summary": "One interface: /"summary": "One network interface: /' \
	'drift: docs/API.md'
mutant "an error code's hint changes and the error table is not regenerated" api/openrpc.json \
	's/("busy": \{"meaning": "[^"]*", "hint": ")The adapter is/${1}An adapter is/' \
	'drift: skills/rtl8814au/references/error-codes.md'
mutant "a generated block loses its end marker" skills/rtl8814au/references/error-codes.md \
	's/^<!-- errors:end -->\n//m' \
	'the block errors needs one'
mutant "a guide calls an op with a parameter the catalog does not have" skills/rtl8814au/references/examples-monitor.md \
	's/"iftype": "monitor"/"type": "monitor"/' \
	'iface.set_type: unknown parameter type'
mutant "a guide calls an object-API method objgen.py does not bind" skills/rtl8814au/references/examples-monitor.md \
	's/\z/\n```python\nrtl8814au.Interface("wlan0").set_chan(5180)\n```\n/' \
	'Interface has no method set_chan'
mutant "a guide runs a disruptive object-API method without allow" skills/rtl8814au/references/examples-monitor.md \
	's/\z/\n```python\nrtl8814au.Interface("wlan0").set_type("monitor")\n```\n/' \
	"iface.set_type is disruptive: it needs allow='disruptive' (or dry_run=True)"
mutant "a guide sets a parameter flag the op does not have" skills/rtl8814au/references/examples-monitor.md \
	's/^(## When something fails\n)/python -m rtl8814au iface.set_channel --dry-run --ifname wlan1 --frequency "\$F"\n\n$1/m' \
	'iface.set_channel: unknown parameter frequency'
mutant "a guide's Python call names a parameter the op does not have next to a variable" skills/rtl8814au/references/examples-monitor.md \
	's/^(## When something fails\n)/rtl8814au.call("iface.info", {"name": n})\n\n$1/m' \
	'iface.info: unknown parameter name'
mutant "a guide gives a parameter both as --args and as a flag" skills/rtl8814au/references/examples-monitor.md \
	's/^(## When something fails\n)/python -m rtl8814au iface.info --args \x27{"ifname": "wlan1"}\x27 --ifname wlan1\n\n$1/m' \
	'iface.info: give the parameters either as --args JSON or as flags, not both'
mutant "a guide gives a flag a value of the wrong type" skills/rtl8814au/references/examples-monitor.md \
	's/^(## When something fails\n)/python -m rtl8814au iface.set_channel --dry-run --ifname wlan1 --freq abc\n\n$1/m' \
	"is not of type integer"
mutant "the option table keeps a default the source no longer has" docs/options.md \
	's/^(\| `rtw_led_ctrl` \| )1 /${1}2 /m' \
	"rtw_led_ctrl: the default column says '2"
mutant "the option table leaves docs/options.md" docs/options.md \
	's/^\| `rtw_/| rtw_/mg' \
	'docs/options.md: no option table row of a module parameter'
mutant "a docs page runs an op the catalog does not have" docs/troubleshooting.md \
	's/\A(# Troubleshooting\n)/$1\npython -m rtl8814au iface.no_such_op --args \x27{"ifname": "wlan1"}\x27\n/' \
	'iface.no_such_op is not an op of the catalog'
mutant "a reference runs an op the catalog does not have" skills/rtl8814au/references/idempotency.md \
	's/^(## Dry runs\n)/$1\npython -m rtl8814au iface.no_such_op --args \x27{"ifname": "wlan1"}\x27\n/m' \
	'iface.no_such_op is not an op of the catalog'
mutant "a monitor-only op's refusal hint stops naming the op that fixes it" api/openrpc.json \
	's/("x-error": \{"code": "wrong_state", "hint": "make it a monitor interface first with )iface\.set_type/${1}the type op/' \
	'whose hint names iface.set_type (decision 30)'
mutant "a precondition refusal is shown as unsupported instead of wrong_state" api/openrpc.json \
	's/"x-error": \{"code": "wrong_state", "hint": "make it a monitor/"x-error": {"code": "unsupported", "hint": "make it a monitor/' \
	'needs an example of its refusal (wrong_state, nothing sent)'
mutant "an example gives none of an x-params-any-of group" api/openrpc.json \
	's/, \{"name": "duration_ms", "value": 10000\}//' \
	'give at least one of duration_ms, max_frames, max_bytes'
mutant "an example's result no longer fits the result schema" api/openrpc.json \
	's/("result": \{"name": "channel", "value": \{"freq": )(\d+)/$1"$2"/' \
	"result: \$.freq: '"
mutant "an example typed by hand (no generated description)" api/openrpc.json \
	's/\{"name": "take the link down", "description": "[^"]*", /{"name": "take the link down", /' \
	"link.set_state: example 'take the link down': typed by hand"
mutant "a description that only starts like the generator's" api/openrpc.json \
	's/(\{"name": "take the link down", "description": "[^"]*)\./$1 and more./' \
	"link.set_state: example 'take the link down': typed by hand"
mutant "an example names a modeled answer owed.json does not list" api/openrpc.json \
	's/(modeled, not yet recorded: files, )link_state( \()/${1}invented$2/' \
	'names the modeled answer invented'
mutant "a pending op's example claims to be generated" api/pending.json \
	's/"pending": \[\]/"pending": [\n    {"requires": {"op": "monitor.capture"}, "until": "the capture engine lands"}\n  ]/' \
	'monitor.capture is pending, so its description must start'
mutant "an op leaves api/pending.json and keeps its hand-written examples" api/openrpc.json \
	's/(\{"name": "on a station interface", "description": ")Generated[^"]*(?=[^\n]*\/var\/tmp\/capture\.pcapng")/$1Written by hand while monitor.capture is pending (api\/pending.json): typed by hand/' \
	'monitor.capture is no longer in api/pending.json'
mutant "an example names a recording the fixtures do not have" api/openrpc.json \
	's/(Generated by python\/tests\/catalog_examples\.py from the recordings )get_interface\.json/$1get_scan.json/' \
	'names the recording get_scan.json'
mutant "the README installs from a form the package does not support" README.md \
	's|pip install "git\+https://github\.com/Andrei-Dr/8814au\.git"|pip install "git+https://github.com/Andrei-Dr/8814au.git#subdirectory=python"|' \
	'install line is not a supported form'
# C5: a catalog method without its conformance cases, and the reverse
mutant "an op's conformance case module is emptied" python/src/rtl8814au/conformance/cases/iface_del.py \
	's/.*//s' \
	'iface_del.py declares OP None'
mutant "a case module claims another op" python/src/rtl8814au/conformance/cases/iface_info.py \
	"s/^OP = 'iface.info'/OP = 'iface.list'/m" \
	"iface_info.py declares OP 'iface.list'"
# C7: rig data in the public repo
mutant "a globally administered MAC in a fixture" python/tests/fixtures/nl80211/get_interface_ifindex.json \
	's/0a000600020000000001/0a000600001122000001/' \
	'is not 02:00:00:xx:xx:xx'
mutant "an attribute in a fixture that is neither typed nor reviewed" \
	python/tests/fixtures/nl80211/get_interface_ifindex.json \
	's/"attrs": "080003003f010000"/"attrs": "080094003f010000"/' \
	'neither typed nor on the reviewed opaque list'
mutant "information elements put on the opaque list" tools/api-manifest/leakscan.json \
	's/"NL80211_ATTR_VENDOR_DATA":/"NL80211_ATTR_IE":/' \
	'never opaque-listed'
mutant "a captured frame keeps its body (an SSID element)" python/tests/fixtures/frames/synthetic_header_only.json \
	's/0200000000011000"/02000000000110000007486f6d654e6574"/' \
	'a body or FCS was kept'
mutant "a captured frame keeps a real address" python/tests/fixtures/frames/synthetic_header_only.json \
	's/ffffffffffff020000000001/ffffffffffff001122334455/' \
	'not a scrubber address'
mutant "the module snapshot keeps the rig's country" python/tests/fixtures/files/synthetic_sysfs_files.json \
	's/"rtw_country_code": "ZZ"/"rtw_country_code": "DE"/' \
	'a country code'
mutant "the module snapshot keeps the USB serial" python/tests/fixtures/files/synthetic_sysfs_files.json \
	's/"speed": "5000"/"speed": "5000", "serial": "X1"/' \
	'are kept, not'

mutant "an any-of group names a param the method does not have" api/openrpc.json \
	's/\[\["duration_ms", "max_frames", "max_bytes"\]\]/[["duration_ms", "max_frames", "max_octets"]]/' \
	'x-params-any-of names max_octets, which the method does not have'

mutant "an up_ifaces precondition fixed by an op that cannot change it" api/openrpc.json \
	's/"up_ifaces": "monitors_only", "fixed_by": "link.set_state"/"up_ifaces": "monitors_only", "fixed_by": "iface.set_type"/' \
	'x-preconditions up_ifaces is fixed_by link.set_state'
mutant "a link up precondition fixed by an op that cannot change it" api/openrpc.json \
	's/\{"link": "up", "fixed_by": "link.set_state"\}/{"link": "up", "fixed_by": "iface.set_type"}/' \
	'x-preconditions link up is fixed_by link.set_state'

mutant "a param named like a call option" api/openrpc.json \
	's/\{"name": "wait_ms"/{"name": "timeout_ms"/' \
	'param timeout_ms is a call option'

mutant "a write op loses the shape of its previous" api/openrpc.json \
	's/ *"x-previous": \{"type": "object", "required": \["up"\][^\n]*\n//' \
	'link.set_state: a write op needs x-previous'

mutant "a cmd requirement the kernel never advertises" api/nl80211.map.json \
	's/("advertised_commands": \[[^\]]*)"NL80211_CMD_SET_CHANNEL", /$1/' \
	'x-requires cmd NL80211_CMD_SET_CHANNEL is not advertised'

mutant "punctuated prose in a guard field: a comma" api/params.json \
	's/"guard": \["0"\]/"guard": ["Copyright (c) Realtek, all"]/' \
	'is prose in a field for code'
mutant "punctuated prose in a guard field: a dot" api/params.json \
	's/"guard": \["0"\]/"guard": ["Realtek.Corporation"]/' \
	'is prose in a field for code'
mutant "punctuated prose in a guard field: hyphenated words" api/params.json \
	's/"guard": \["0"\]/"guard": ["see-the-manual"]/' \
	'is prose in a field for code'

mutant "a method stops declaring an error the call path returns" api/openrpc.json \
	's/(\{"code": 8, "message": "timeout"\}, )//' \
	'errors does not declare timeout'
mutant "a socket op stops declaring unavailable (off Linux, or not built here)" api/openrpc.json \
	's/, \{"code": 12, "message": "unavailable"\}//' \
	'errors does not declare unavailable'

# C11: the object API is the catalog's
mutant "the object API is edited by hand" python/src/rtl8814au/_objects.py \
	"s/'iface.set_channel', \\{'ifname': self._subject/'iface.set_type', {'ifname': self._subject/" \
	'_objects.py differs from the catalog: run python3 tools/api-manifest/objgen.py --write'
mutant "a catalog summary changes, the object API not regenerated" api/openrpc.json \
	's/"summary": "One interface: /"summary": "An interface: /' \
	'_objects.py differs from the catalog: run python3 tools/api-manifest/objgen.py --write'
mutant "a catalog param is renamed, the object API not regenerated" api/openrpc.json \
	's/"name": "center_freq1"/"name": "center_freq"/' \
	'C11: python/src/rtl8814au/_objects.py differs from the catalog'
mutant "a catalog param takes the name of a call option" api/openrpc.json \
	's/"name": "payload"/"name": "strict"/' \
	"monitor.sample: param 'strict' is a call option"
mutant "a hand range on a frequency" api/openrpc.json \
	's/"Freq": \{"type": "integer", "description": "MHz"/"Freq": {"type": "integer", "minimum": 2300, "description": "MHz"/' \
	'param freq bounds its values by hand'
mutant "a monitor flag list that is not the kernel's" api/openrpc.json \
	's/("MonitorFlag": \{"enum": \["fcsfail")[^\]]*\]/$1]/' \
	'MonitorFlag is not the vendored nl80211_mntr_flags'

# C6 on the skill's generated references
mutant "an ops reference is edited by hand" skills/rtl8814au/references/op-manifest.md \
	's/\n## manifest\.get\n/\n## manifest.get\n\nA hand note.\n/' \
	'drift: skills/rtl8814au/references/op-manifest.md differs from api/openrpc.json'
mutant "a catalog summary changes, the ops references not regenerated" api/openrpc.json \
	's/"summary": "Every op of this catalog with/"summary": "Each op of this catalog with/' \
	'drift: skills/rtl8814au/references/op-ops.list.md differs from api/openrpc.json'
mutant "the references index loses a line" skills/rtl8814au/references/index.md \
	's/\n- \[op-ops\.list\.md\][^\n]*//' \
	'drift: skills/rtl8814au/references/index.md differs from api/openrpc.json'
# C6 on the plugin's copy of the skills
mutant "the plugin's copy of a skill file is edited by hand" plugin/skills/rtl8814au/references/ownership.md \
	's/\z/\nA hand note.\n/' \
	'drift: plugin/skills/rtl8814au/references/ownership.md differs'
mutant "a skill file changes, the plugin's copy not regenerated" skills/rtl8814au/references/ownership.md \
	's/\z/\nA hand note.\n/' \
	'drift: plugin/skills/rtl8814au/references/ownership.md differs'
mutant_new "a file in the plugin's skills that no skill holds" plugin/skills/rtl8814au/references/op-gone.md 'gone
' \
	'drift: plugin/skills/rtl8814au/references/op-gone.md is not a file of skills/'
mutant "AGENTS.md's rules block is edited by hand" AGENTS.md \
	's/^(1\. Discover first)/$1 and last/m' \
	'drift: AGENTS.md'
mutant "the entries' rules change, the copies not regenerated" tools/api-manifest/entries.json \
	's/"Discover first: /"Discover first and last: /' \
	'drift: AGENTS.md'
mutant "an SDK rule is edited by hand in SKILL.md" skills/rtl8814au/SKILL.md \
	's/the module cannot; stop\./the module cannot; halt./' \
	'drift: skills/rtl8814au/SKILL.md differs'
mutant "an MCP rule is edited by hand in the MCP entry" skills/rtl8814au-mcp/SKILL.md \
	's/^(5\. One controller per radio)/$1 at a time/m' \
	'drift: skills/rtl8814au-mcp/SKILL.md differs'
mutant "AGENTS.md's surfaces table is edited by hand" AGENTS.md \
	's/^\| MCP server \| `python -m rtl8814au mcp`, local or over ssh \|$/| MCP server | `python -m rtl8814au mcp` |/m' \
	'drift: AGENTS.md differs'
mutant "the MCP entry's surfaces table is edited by hand" skills/rtl8814au-mcp/SKILL.md \
	's/^\| MCP server \|/| MCP (you) |/m' \
	'drift: skills/rtl8814au-mcp/SKILL.md differs'
mutant "README's surfaces table loses a row" README.md \
	's/^\| CLI \| `python -m rtl8814au <op>` \|\n//m' \
	'drift: README.md differs'
mutant "README loses its surfaces table" README.md \
	's/^\| Surface \| Run \|$/| Way | Run |/m' \
	'README.md: needs one surfaces table'
mutant "the MCP entry loses its rules section" skills/rtl8814au-mcp/SKILL.md \
	's/^## Rules$/## Notes/m' \
	'skills/rtl8814au-mcp/SKILL.md: needs one ## Rules section'
mutant "a rule is spelled for the SDK only (the MCP entry would drop it)" tools/api-manifest/entries.json \
	's/\{"sdk": ("Use the SDK, never shell out[^"]*"),\n\s*"mcp": "[^"]*"\}/{"sdk": $1}/' \
	'rule 7 is shared ("both") or spelled for each surface (sdk, mcp)'
mutant "AGENTS.md loses its rules block" AGENTS.md \
	's/^<!-- rules:begin -->\n//m' \
	'AGENTS.md: the block rules needs one'
mutant "a hand-written reference changes, the manifest not regenerated" skills/rtl8814au/references/limits.md \
	's/^(- Load or unload the module)/$1 yourself/m' \
	'drift: skills/rtl8814au/manifest.json differs'

# C14-C18: the skill's shape, read from disk
mutant "SKILL.md grows over 2 KB" skills/rtl8814au/SKILL.md \
	's/\z/"More detail.\n" x 40/e' \
	'C14: skills/rtl8814au/SKILL.md: '
mutant "SKILL.md's description grows over 200 characters" skills/rtl8814au/SKILL.md \
	's/^(description: [^\n]*)/$1 . (" padding" x 30)/me' \
	'characters, over 200'
mutant "SKILL.md's frontmatter names another skill" skills/rtl8814au/SKILL.md \
	's/^name: rtl8814au$/name: rtl8814/m' \
	"C14: skills/rtl8814au/SKILL.md: frontmatter name 'rtl8814' is not the skill directory"
mutant "a reference loses its parent line" skills/rtl8814au/references/limits.md \
	's/^Parent skill: rtl8814au\n//m' \
	'C15: skills/rtl8814au/references/limits.md: '
mutant "SKILL.md stops naming a hand-written reference" skills/rtl8814au/SKILL.md \
	's/^- `limits`[^\n]*\n//m' \
	'C16: skills/rtl8814au/references/limits.md: SKILL.md does not name it'
mutant "SKILL.md names a reference that does not exist" skills/rtl8814au/SKILL.md \
	's/^(- `limits`)/- `gone`: x\n$1/m' \
	'C16: skills/rtl8814au/SKILL.md: SKILL.md names gone, which is no reference'
mutant "a reference links a file that does not exist" skills/rtl8814au/references/limits.md \
	's/\(capturing-frames\.md\)/(capture-frames.md)/' \
	'C17: skills/rtl8814au/references/limits.md: link capture-frames.md: no such file'
mutant "README links an anchor that does not exist" README.md \
	's/\]\(skills\/rtl8814au\/references\/install\.md\)/](skills\/rtl8814au\/references\/install.md#nowhere)/' \
	'C17: README.md: link skills/rtl8814au/references/install.md#nowhere: no such anchor'
mutant "a reference names an op the catalog does not have" skills/rtl8814au/references/limits.md \
	's/^(- Scan, list stations)/- Use `iface.scan`.\n$1/m' \
	'C18: skills/rtl8814au/references/limits.md: iface.scan is no op of api/openrpc.json'

# C14, C16, C20: the MCP entry and what it serves
mutant "the MCP entry grows over 2 KB" skills/rtl8814au-mcp/SKILL.md \
	's/\z/"More detail.\n" x 40/e' \
	'C14: skills/rtl8814au-mcp/SKILL.md: '
mutant "the MCP entry stops naming a shared reference" skills/rtl8814au-mcp/SKILL.md \
	's/^- `limits`[^\n]*\n//m' \
	'C16: skills/rtl8814au/references/limits.md: the MCP entry does not name it'
mutant "the MCP entry names an SDK-only reference" skills/rtl8814au-mcp/SKILL.md \
	's/^(- `limits`)/- `cli`: x\n$1/m' \
	'C16: skills/rtl8814au-mcp/SKILL.md: the MCP entry names cli, which is SDK only'
mutant "the shared index lists an SDK-only reference" skills/rtl8814au/references/index.md \
	's/^(## Ops)/- [cli.md](cli.md): x\n\n$1/m' \
	'C16: skills/rtl8814au/references/cli.md: index.md lists it'
mutant "a shared reference gains an unlabeled CLI flag" skills/rtl8814au/references/limits.md \
	's/^(- Scan, list stations)/Pass `--dry-run` first.\n$1/m' \
	'C20: skills/rtl8814au/references/limits.md:'
mutant "the MCP entry gains an unlabeled CLI line" skills/rtl8814au-mcp/SKILL.md \
	's/ runs one\. Profiles/ runs one (`python -m rtl8814au driver.identity`). Profiles/' \
	'C20: skills/rtl8814au-mcp/SKILL.md:'
mutant "a shared reference names the CLI, then a flag" skills/rtl8814au/references/limits.md \
	's/^(- Scan, list stations)/Unlike the CLI, pass `--dry-run` first.\n$1/m' \
	'C20: skills/rtl8814au/references/limits.md:'
mutant "a shared reference spells the console script" skills/rtl8814au/references/limits.md \
	's/^(- Scan, list stations)/Run `rtl8814au driver.identity` first.\n$1/m' \
	'C20: skills/rtl8814au/references/limits.md:'
mutant "a shared reference links an SDK-only one" skills/rtl8814au/references/limits.md \
	's/\(capturing-frames\.md\)/(cli.md)/' \
	'C20: skills/rtl8814au/references/limits.md: link cli.md: the MCP entry does not serve it'
mutant "the MCP manifest lists an SDK-only reference" skills/rtl8814au-mcp/manifest.json \
	's/"references\/limits\.md"/"references\/cli.md"/' \
	'C20: skills/rtl8814au-mcp/manifest.json: lists references/cli.md, which the MCP entry does not serve'
mutant "the MCP entry is edited, its manifest not regenerated" skills/rtl8814au-mcp/SKILL.md \
	's/ runs one\. Profiles/ runs any op. Profiles/' \
	'drift: skills/rtl8814au-mcp/manifest.json differs'

mutant_new "a reference is left in a subdirectory" skills/rtl8814au/references/ops/ops.md \
	'# ops ops

Left over from the old layout.

Parent skill: rtl8814au
' \
	'docs: skills/rtl8814au/references/ops/ops.md: not a flat references/<name>.md'
mutant "the skill's manifest is edited by hand" skills/rtl8814au/manifest.json \
	's/("references\/index\.md": \{\n\s*"updated_at": "[^"]*",\n\s*"version": ")[0-9a-f]{16}/${1}0000000000000000/' \
	'drift: skills/rtl8814au/manifest.json differs from api/openrpc.json'
mutant "a catalog change moves an op file, the manifest not regenerated" api/openrpc.json \
	's/"summary": "Every op of this catalog with/"summary": "Each op of this catalog with/' \
	'drift: skills/rtl8814au/manifest.json differs from api/openrpc.json'
mutant_new "a file in the skill the manifest cannot list" skills/rtl8814au/notes.txt 'a note
' \
	'docs: skills/rtl8814au/notes.txt: the skill holds only SKILL.md, references/<name>.md and manifest.json'
mutant "a namespace file a release served is split away" tools/api-manifest/kept-refs.json \
	's/"station": \["station\.list"\]//' \
	'docs: skills/rtl8814au/references/op-station.md: served by release v'

# C12, C13: the skill's structure, read from disk
mutant "a reference grows over 200 lines" skills/rtl8814au/references/op-manifest.md \
	's/\z/"More.\n" x 200/e' \
	'C12: skills/rtl8814au/references/op-manifest.md: '
mutant "an op heads a second ops file" skills/rtl8814au/references/op-manifest.md \
	's/\z/\n## iface.info\n/' \
	'C13: iface.info: heads 2 files'
mutant "an op heads no ops file" skills/rtl8814au/references/op-manifest.md \
	's/\n## manifest\.get\n/\n## The manifest\n/' \
	'C13: manifest.get: no op-*.md reference heads it'
mutant "an ops heading names no op" skills/rtl8814au/references/op-manifest.md \
	's/\n## manifest\.get\n/\n## manifest.get\n\n## manifest.gt\n/' \
	'C13: skills/rtl8814au/references/op-manifest.md: heading manifest.gt is no op of api/openrpc.json'
mutant "a sentence of the old agent docs leaves the skill" skills/rtl8814au/references/capturing-frames.md \
	's/ So a short sample can be told apart from a lossy one\.//' \
	'C19: docs/sdk/monitor.md:81: lost'
mutant "a restated sentence no longer says what the drops claim" skills/rtl8814au/references/idempotency.md \
	's/calling it again with the same arguments/calling it twice/' \
	'C19: AGENTS.md:23: restated in skills/rtl8814au/references/idempotency.md as'
mutant "the drops name a sentence that is still there" tools/api-manifest/preserve-drops.json \
	's/\A\{\n/{\n "regenerate, never hand-edit": {"dropped": "x"},\n/' \
	'C19: AGENTS.md:1020: in the drops, yet still in AGENTS.md'
mutant "a drop loses its reason" tools/api-manifest/preserve-drops.json \
	's/"lead-in of the list after it; each item of the list is kept"/""/' \
	'C19: docs/sdk/quickstart.md:136: its drop needs a one-line reason'

mv_summary "$([ "$skipped" -gt 0 ] && echo ", $skipped skipped (Python < 3.11)")"

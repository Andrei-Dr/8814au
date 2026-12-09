#!/bin/sh
# check.sh: cases for tools/kernel-api-probe.sh against fixture headers.
#
# op-has must read the member's prototype from the ops structure the header
# defines for the driver (struct cfg80211_ops in cfg80211.h, struct
# net_device_ops in netdevice.h), never from a same-named function pointer
# elsewhere in the header: a decoy placed ahead of the structure must not
# decide the answer.
set -u
probe=$(cd "$(dirname "$0")/.." && pwd)/kernel-api-probe.sh
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
fail=0 n=0

expect() { # expect <want> <description> <probe args...>
	want=$1 what=$2; shift 2
	n=$((n + 1))
	got=$(sh "$probe" "$@" 2>/dev/null)
	if [ "$got" = "$want" ]; then
		echo "ok   $what"
	else
		echo "FAIL $what: got '$got', want '$want'"
		fail=$((fail + 1))
	fi
}

expect_error() { # expect_error <description> <probe args...>
	what=$1; shift
	n=$((n + 1))
	if sh "$probe" "$@" >/dev/null 2>&1; then
		echo "FAIL $what: exited 0, want an error"
		fail=$((fail + 1))
	else
		echo "ok   $what"
	fi
}

mkdir -p "$tmp/net" "$tmp/linux" "$tmp/other"
cat > "$tmp/net/cfg80211.h" <<'H'
/* struct decoy is not the ops structure: its add_key has the old shape */
struct decoy {
	int	(*add_key)(struct wiphy *wiphy, struct net_device *netdev,
			   u8 key_index, bool pairwise);
	int	(*get_station)(struct net_device *dev);
};

struct cfg80211_ops {
	int	(*suspend)(struct wiphy *wiphy, struct cfg80211_wowlan *wow);
	int	(*add_key)(struct wiphy *wiphy, struct wireless_dev *wdev,
			   int link_id, u8 key_index, bool pairwise,
			   const u8 *mac_addr, struct key_params *params);
	int	(*get_station)(struct wiphy *wiphy, struct wireless_dev *wdev,
			       const u8 *mac, struct station_info *sinfo);
};

/* a member that exists only after the ops structure */
struct after {
	int	(*only_after)(struct wiphy *wiphy, int radio_idx);
};
H
cat > "$tmp/linux/netdevice.h" <<'H'
struct header_ops {
	u16	(*ndo_select_queue)(struct net_device *dev, void *accel_priv,
				    select_queue_fallback_t fallback);
};

struct net_device_ops {
	int	(*ndo_open)(struct net_device *dev);
	u16	(*ndo_select_queue)(struct net_device *dev,
				    struct sk_buff *skb,
				    struct net_device *sb_dev);
};
H
cp "$tmp/net/cfg80211.h" "$tmp/other/mac80211.h"

c=$tmp/net/cfg80211.h d=$tmp/linux/netdevice.h
expect 1 "op-has: add_key read from cfg80211_ops (link_id)" op-has "$c" add_key link_id
expect 0 "op-has: the decoy's add_key (u8 key_index, no wdev) does not answer" op-has "$c" add_key 'struct net_device'
expect 1 "op-has: a pattern on the continuation line of the prototype" op-has "$c" add_key 'struct key_params'
expect 1 "op-has: get_station from cfg80211_ops" op-has "$c" get_station 'struct wireless_dev'
expect 0 "op-has: the decoy's get_station does not answer" op-has "$c" get_station 'struct net_device'
expect 0 "op-has: a member after the ops structure is not in it" op-has "$c" only_after radio_idx
expect 0 "op-has: a member the ops structure lacks" op-has "$c" no_such_op wiphy
expect 1 "op-has: ndo_select_queue read from net_device_ops (sb_dev)" op-has "$d" ndo_select_queue sb_dev
expect 0 "op-has: header_ops' ndo_select_queue does not answer" op-has "$d" ndo_select_queue fallback
expect 0 "op-has: a header that does not exist keeps the fallback" op-has "$tmp/net/none.h" add_key link_id
expect_error "op-has: a header with no known ops structure is an error" op-has "$tmp/other/mac80211.h" add_key link_id
expect "" "op-has: ...and prints nothing on stdout, so no caller takes a value from it" op-has "$tmp/other/mac80211.h" add_key link_id

# The Makefile calls the probe through rtw_kapi, which must stop the build on a failed probe
# rather than define the macro from nothing. The definition is taken from the Makefile itself.
mk=$(cd "$(dirname "$0")/../.." && pwd)/Makefile
grep '^rtw_kapi =' "$mk" > "$tmp/def.mk"
[ -s "$tmp/def.mk" ] || { echo "FAIL the Makefile has no rtw_kapi definition"; exit 1; }
expect_mk() { # expect_mk <want> <description> <probe args...>: what make prints for the macro value
	want=$1 what=$2; shift 2
	n=$((n + 1))
	{
		echo "RTW_KAPI := sh $probe"
		cat "$tmp/def.mk"
		echo "X := \$(call rtw_kapi,$*)"
		echo 'all: ; @echo X=$(X)'
	} > "$tmp/t.mk"
	got=$(make -s -f "$tmp/t.mk" 2>/dev/null)
	if [ "$got" = "$want" ]; then
		echo "ok   $what"
	else
		echo "FAIL $what: got '$got', want '$want'"
		fail=$((fail + 1))
	fi
}
expect_mk "X=1" "Makefile: a probe that answers gives its answer" op-has "$c" add_key link_id
expect_mk "X=0" "Makefile: a probe that finds nothing gives 0" op-has "$c" no_such_op wiphy
expect_mk "" "Makefile: a failed probe stops the build" op-has "$tmp/other/mac80211.h" add_key link_id

echo "kernel-api-probe-test: $((n - fail)) of $n passed"
[ "$fail" -eq 0 ]

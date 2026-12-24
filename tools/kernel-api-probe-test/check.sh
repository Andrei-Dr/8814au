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
# fn-has fixtures: the shape the Makefile's grace-period probe reads. A kernel
# with the split RCU flavors declares synchronize_sched(); one with the
# consolidated flavor (mainline 4.20, and RHEL 8.10's backport to its 4.18
# headers) declares none, and names synchronize_sched() only in comments and
# in the longer names of functions that remain.
cat > "$tmp/linux/rcupdate-split.h" <<'H'
void synchronize_rcu(void);
void synchronize_sched(void);
H
cat > "$tmp/linux/rcupdate-inline.h" <<'H'
static inline void synchronize_sched(void) { synchronize_rcu(); }
void synchronize_rcu(void);
H
cat > "$tmp/linux/rcupdate-merged.h" <<'H'
/*
 * One flavor of RCU: synchronize_rcu() waits for what synchronize_sched()
 * and synchronize_rcu_bh() used to wait for.
 */
void synchronize_rcu(void);
void synchronize_rcu_expedited(void);
void synchronize_sched_expedited_wait(void);	/* decoy: a longer name */
void asynchronize_sched(void);			/* decoy: a longer name */
H
# fn-has fixtures: the shape the Makefile's proc-data probe reads. proc_fs.h
# declared PDE_DATA() until mainline 5.17 renamed it pde_data(); RHEL 9 carries
# the rename in its 5.14 headers.
cat > "$tmp/linux/proc_fs-upper.h" <<'H'
/* the data of a proc entry; later kernels call this pde_data() */
extern void *PDE_DATA(const struct inode *);
extern void *proc_get_parent_data(const struct inode *);
H
cat > "$tmp/linux/proc_fs-lower.h" <<'H'
static inline void *pde_data(const struct inode *inode)
{
	return inode->i_private;
}
extern void *proc_get_parent_data(const struct inode *);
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

u1=$tmp/linux/rcupdate-split.h u2=$tmp/linux/rcupdate-inline.h u3=$tmp/linux/rcupdate-merged.h
expect 1 "fn-has: rcupdate.h declares synchronize_sched (split flavors)" fn-has "$u1" synchronize_sched 'synchronize_sched(void)'
expect 1 "fn-has: a static inline declaration is a declaration" fn-has "$u2" synchronize_sched 'synchronize_sched(void)'
expect 0 "fn-has: the consolidated header that dropped it answers 0" fn-has "$u3" synchronize_sched 'synchronize_sched(void)'
expect 0 "fn-has: its name in a comment and in longer names does not declare it" fn-has "$u3" synchronize_sched 'synchronize_sched'
expect 1 "fn-has: the same header still declares synchronize_rcu" fn-has "$u3" synchronize_rcu 'synchronize_rcu(void)'
expect 0 "fn-has: a header that does not exist keeps the fallback" fn-has "$tmp/linux/none.h" synchronize_sched 'synchronize_sched(void)'

p1=$tmp/linux/proc_fs-upper.h p2=$tmp/linux/proc_fs-lower.h
expect 0 "fn-has: proc_fs.h with PDE_DATA() alone does not declare pde_data" fn-has "$p1" pde_data 'const struct inode'
expect 1 "fn-has: proc_fs.h after the rename declares pde_data, its body on the next line" fn-has "$p2" pde_data 'const struct inode'
expect 0 "fn-has: a header that does not exist keeps the fallback" fn-has "$tmp/linux/none.h" pde_data 'const struct inode'

# The Makefile calls the probe through rtw_kapi, which must stop the build on a failed probe
# rather than define the macro from nothing. The definition is taken from the Makefile itself.
mk=$(cd "$(dirname "$0")/../.." && pwd)/Makefile
grep '^rtw_kapi =' "$mk" > "$tmp/def.mk"
[ -s "$tmp/def.mk" ] || { echo "FAIL the Makefile has no rtw_kapi definition"; exit 1; }
# The grace period of the transmit key hand-over is keyed on a macro read from
# the target's rcupdate.h (core/rtw_xmit.c rtw_tx_key_sync): the Makefile must
# probe the header, not decide from the kernel version.
n=$((n + 1))
if /usr/bin/grep -qF -- '-DRTW_RCUPDATE_HAS_SYNCHRONIZE_SCHED=$(call rtw_kapi,fn-has $(srctree)/include/linux/rcupdate.h synchronize_sched' "$mk"; then
	echo "ok   Makefile: RTW_RCUPDATE_HAS_SYNCHRONIZE_SCHED is probed from the target's rcupdate.h"
else
	echo "FAIL Makefile: RTW_RCUPDATE_HAS_SYNCHRONIZE_SCHED is not probed from the target's rcupdate.h with fn-has"
	fail=$((fail + 1))
fi
# The transmit rate mask operation takes the link from 6.0 on, and
# distro kernels carry it back (os_dep/linux/ioctl_cfg80211.c
# cfg80211_rtw_set_bitrate_mask): the Makefile must read the shape from the
# target's cfg80211.h.
n=$((n + 1))
if /usr/bin/grep -qF -- '-DRTW_SET_BITRATE_MASK_HAS_LINK_ID=$(call rtw_kapi,op-has $(RTW_CFG80211_H) set_bitrate_mask link_id)' "$mk"; then
	echo "ok   Makefile: RTW_SET_BITRATE_MASK_HAS_LINK_ID is probed from the target's cfg80211.h"
else
	echo "FAIL Makefile: RTW_SET_BITRATE_MASK_HAS_LINK_ID is not probed from the target's cfg80211.h with op-has"
	fail=$((fail + 1))
fi
# The proc files read their entry's data through the name the target's

# proc_fs.h declares (os_dep/linux/rtw_proc.c rtw_pde_data): a kernel that
# took the rename under an older version number has no PDE_DATA() to call.
n=$((n + 1))
if /usr/bin/grep -qF -- '-DRTW_HAS_LOWERCASE_PDE_DATA=$(call rtw_kapi,fn-has $(srctree)/include/linux/proc_fs.h pde_data' "$mk"; then
	echo "ok   Makefile: RTW_HAS_LOWERCASE_PDE_DATA is probed from the target's proc_fs.h"
else
	echo "FAIL Makefile: RTW_HAS_LOWERCASE_PDE_DATA is not probed from the target's proc_fs.h with fn-has"
	fail=$((fail + 1))
fi
# Which name the accessor takes is asked of its own preprocessor block, cut
# out of the source and expanded for a kernel version and a probe answer (the
# file's other version tests are not this check's business). Below 5.17 the
# probe decides; from 5.17 on no kernel has PDE_DATA(), so the version is
# enough and a probe that could not make sense of a later header's text does
# not send the build to a name that is gone.
src=$(dirname "$mk")/os_dep/linux/rtw_proc.c
awk '/^#if/ { buf = ""; open = 1 }
	open { buf = buf $0 "\n" }
	/^#define rtw_pde_data\(/ { hit = 1 }
	/^#endif/ { if (hit) { printf "%s", buf; exit } open = 0 }' "$src" > "$tmp/pde_block.h"
[ -s "$tmp/pde_block.h" ] || { echo "FAIL rtw_proc.c has no rtw_pde_data block"; exit 1; }
expect_pde() { # expect_pde <want> <a, b, c of the kernel version> <probe answer> <description>
	want=$1 ver=$2 has=$3 what=$4
	n=$((n + 1))
	got=$({ cat "$tmp/pde_block.h"; echo 'rtw_pde_data(i)'; } |
		${CC:-cc} -E -P -x c -D'KERNEL_VERSION(a,b,c)=(((a)<<16)+((b)<<8)+(c))' \
			-D"LINUX_VERSION_CODE=KERNEL_VERSION($ver)" -D"RTW_HAS_LOWERCASE_PDE_DATA=$has" - 2>/dev/null |
		tr -d ' \t\n')
	if [ "$got" = "$want" ]; then
		echo "ok   $what"
	else
		echo "FAIL $what: got '$got', want '$want'"
		fail=$((fail + 1))
	fi
}
expect_pde 'pde_data(i)' '5, 14, 0' 1 "rtw_proc.c: 5.14 with pde_data() in its header (the early rename) reads through pde_data()"
expect_pde 'PDE_DATA(i)' '5, 14, 0' 0 "rtw_proc.c: 5.14 without it reads through PDE_DATA()"
expect_pde 'PDE_DATA(i)' '5, 16, 0' 0 "rtw_proc.c: 5.16 without it reads through PDE_DATA()"
expect_pde 'pde_data(i)' '6, 1, 0' 1 "rtw_proc.c: 6.1 with pde_data() in its header reads through pde_data()"
expect_pde 'pde_data(i)' '5, 17, 0' 0 "rtw_proc.c: from 5.17 on the version is enough, whatever the probe answered"
expect_pde 'pde_data(i)' '7, 3, 0' 0 "rtw_proc.c: ...on a later kernel too"
expect_pde '(PDE((i))->data)' '3, 9, 0' 0 "rtw_proc.c: below 3.10 the entry itself is read"
expect_mk() { # expect_mk <want> <description> <probe args...>: what make prints for the macro value
	want=$1 what=$2; shift 2
	n=$((n + 1))
	{
		echo "RTW_KAPI := sh $probe"
		cat "$tmp/def.mk"
		echo "X := \$(call rtw_kapi,$*)"
		echo 'all: ; @echo X=$(X)'
	} > "$tmp/t.mk"
	# t.mk holds all it needs: what the make that runs this check passes down
	# (-w from its -C, a command-line X=, a jobserver) is not this make's
	got=$(unset MAKEFLAGS MFLAGS GNUMAKEFLAGS MAKELEVEL; make -s -f "$tmp/t.mk" 2>/dev/null)
	if [ "$got" = "$want" ]; then
		echo "ok   $what"
	else
		echo "FAIL $what: got '$got', want '$want'"
		fail=$((fail + 1))
	fi
}
expect_mk "X=1" "Makefile: a probe that answers gives its answer" op-has "$c" add_key link_id
expect_mk "X=1" "Makefile: the rcupdate probe through rtw_kapi says the declaration is there" fn-has "$u1" synchronize_sched void
expect_mk "X=0" "Makefile: ...and 0 on the consolidated header" fn-has "$u3" synchronize_sched void
expect_mk "X=1" "Makefile: the proc_fs probe through rtw_kapi says pde_data is there" fn-has "$p2" pde_data 'const struct inode'
expect_mk "X=0" "Makefile: ...and 0 on the header with PDE_DATA() alone" fn-has "$p1" pde_data 'const struct inode'
expect_mk "X=0" "Makefile: a probe that finds nothing gives 0" op-has "$c" no_such_op wiphy
expect_mk "" "Makefile: a failed probe stops the build" op-has "$tmp/other/mac80211.h" add_key link_id

echo "kernel-api-probe-test: $((n - fail)) of $n passed"
[ "$fail" -eq 0 ]

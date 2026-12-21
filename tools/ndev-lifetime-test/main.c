// SPDX-License-Identifier: GPL-2.0
/*
 * The lifetime of an adapter's netdev. rtw_os_mon_ifaces_up() is asked from
 * the command thread about every adapter of the device
 * (rtw_hal_mon_want_crc_err()), so it reads the netdev of adapters it does
 * not run for, without RTNL. A netdev is freed by rtw_os_ndev_free(): when
 * the device goes, when an init fails, and when a new interface is made on
 * a pool adapter that had one (rtw_init_netdev() of that adapter, under
 * RTNL, in a build with RTW_SINGLE_WIPHY). So a netdev is published only
 * whole, its pointer is cleared before it is freed, a grace period passes
 * between the two, the reader reads the pointer once and only under RCU,
 * and no netdev is freed twice.
 *
 * The functions are cut out of os_dep/linux/os_intfs.c (extract.h); the
 * stand-ins keep a record of every netdev and of every grace period.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint32_t u32;

#define _SUCCESS 1
#define _FAIL 0

/* the build: cfg80211, and virtual interfaces beside the primary */
#define CONFIG_IOCTL_CFG80211
#define CONFIG_CONCURRENT_MODE
#define CONFIG_IFACE_NUMBER 3
#define KERNEL_VERSION(a, b, c) (((a) << 16) + ((b) << 8) + (c))
#define LINUX_VERSION_CODE KERNEL_VERSION(6, 1, 0)
#define HZ 250

/* as include/rtw_mon_flags.h */
#define RTW_MON_FCSFAIL_IF 0x1
#define RTW_MON_FCSFAIL_VIF 0x2

#define NETIF_F_SG 0x1
#define NETIF_F_IP_CSUM 0x2
#define NETIF_F_IPV6_CSUM 0x4
#define NETIF_F_TSO 0x8
#define NETIF_F_GSO 0x10
#define NETIF_F_RXCSUM 0x20

static unsigned long t_checks, t_failures;

#define CHECK(cond, ...) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			printf("FAIL: "); \
			printf(__VA_ARGS__); \
			printf("\n"); \
		} \
	} while (0)

typedef struct adapter _adapter;

struct net_device {
	_adapter *priv;
	unsigned int id;		/* unique here, for all time: an address can come back
				 * from the allocator, an identity cannot */
	unsigned long features, hw_features;
	int watchdog_timeo;
	bool running;
};

struct dvobj_priv {
	int iface_nums;
	_adapter *padapters[CONFIG_IFACE_NUMBER];
};

struct adapter {
	struct net_device *pnetdev;
	struct dvobj_priv *dvobj;
	int iface_id;
	void *rtw_wdev;
	bool vif_running;
};

#define adapter_to_dvobj(a) ((a)->dvobj)
#define dvobj_to_dev(d) ((void *)(d))
#define is_primary_adapter(a) ((a)->iface_id == 0)
#define rtw_netdev_priv(nd) ((nd)->priv)
#define SET_NETDEV_DEV(nd, dev) ((void)(dev))
#define rtw_warn_on(c) ((void)(c))
#define RTW_ERR(...) ((void)0)
#define READ_ONCE(x) (x)
#define WRITE_ONCE(x, v) ((x) = (v))

static struct dvobj_priv t_dvobj;
static _adapter ads[CONFIG_IFACE_NUMBER];

/*
 * The record of netdevs: live until freed; "graced" once a grace period has
 * passed while no adapter pointed at it. A free of a netdev that is not
 * live, that an adapter still points at, or that no grace period followed
 * since it was unpublished, is an error.
 */
static struct {
	struct net_device *nd;
	bool live, graced;
} nds[64];
static unsigned int nnd, nd_seq;
static unsigned long bad_frees, freed_published, freed_ungraced, publishes, published_part, rcu_depth, read_outside_rcu,
	read_freed, grace_periods, fail_res_for = ~0UL, fail_ndev;
static int wdevs;

static bool published(const struct net_device *nd)
{
	int i;

	for (i = 0; i < CONFIG_IFACE_NUMBER; i++)
		if (ads[i].pnetdev == nd)
			return true;
	return false;
}

static int rec(const struct net_device *nd)
{
	int i;

	/* by pointer, newest first: the allocator may hand a freed netdev's
	 * address to the next one, and the newest record holding a pointer is
	 * the one that can still be live. The pointer is compared and never
	 * dereferenced: a stand-in read after its free must still reach this
	 * book without touching its memory. */
	for (i = (int)nnd - 1; i >= 0; i--)
		if (nds[i].nd == nd)
			return i;
	return -1;
}

static struct net_device *rtw_alloc_etherdev_with_old_priv(size_t sz, void *old)
{
	struct net_device *nd;

	(void)sz;
	if (fail_ndev)
		return NULL;
	if (nnd == sizeof(nds) / sizeof(nds[0])) {
		printf("the record of netdevs is full\n");
		exit(2);
	}
	nd = calloc(1, sizeof(*nd));
	if (!nd)
		exit(2);
	nd->priv = old;
	nd->id = nd_seq++;
	nds[nnd].nd = nd;
	nds[nnd].live = true;
	nds[nnd].graced = false;
	nnd++;
	return nd;
}

/* every adapter here has one: a netdev with a priv of its own is not asked for */
#define rtw_alloc_etherdev(sz) rtw_alloc_etherdev_with_old_priv((sz), NULL)

static void rtw_free_netdev(struct net_device *nd)
{
	int r = rec(nd);

	if (r < 0 || !nds[r].live) {
		bad_frees++;
		return;
	}
	if (published(nd))
		freed_published++;
	if (!nds[r].graced)
		freed_ungraced++;
	nds[r].live = false;
	free(nd);
}

static void synchronize_net(void)
{
	unsigned int i;

	grace_periods++;
	for (i = 0; i < nnd; i++)
		if (nds[i].live && !published(nds[i].nd))
			nds[i].graced = true;
}

/* the netdev is whole when it is published: its last setting is made */
static void t_publish(struct net_device **p, struct net_device *nd)
{
	publishes++;
	if (nd && nd->watchdog_timeo != HZ * 3)
		published_part++;
	*p = nd;
}
#define smp_store_release(p, v) t_publish((p), (v))

static void rcu_read_lock(void)
{
	rcu_depth++;
}

static void rcu_read_unlock(void)
{
	rcu_depth--;
}

static bool netif_running(const struct net_device *nd)
{
	int r = rec(nd);

	if (!rcu_depth)
		read_outside_rcu++;
	if (r < 0 || !nds[r].live) {
		read_freed++;
		return false;
	}
	return nd->running;
}

static bool rtw_cfg80211_mon_vif_running(_adapter *a)
{
	return a->vif_running;
}

static void rtw_hook_if_ops(struct net_device *nd)
{
	(void)nd;
}

static void rtw_hook_vir_if_ops(struct net_device *nd)
{
	(void)nd;
}

static int rtw_cfg80211_ndev_res_alloc(_adapter *a)
{
	if (fail_res_for == (unsigned long)a->iface_id)
		return _FAIL;
	a->rtw_wdev = &wdevs;
	wdevs++;
	return _SUCCESS;
}

static void rtw_cfg80211_ndev_res_free(_adapter *a)
{
	if (a->rtw_wdev)
		wdevs--;
	a->rtw_wdev = NULL;
}

static int rtw_cfg80211_dev_res_alloc(struct dvobj_priv *d)
{
	(void)d;
	return _SUCCESS;
}

static void rtw_cfg80211_dev_res_free(struct dvobj_priv *d)
{
	(void)d;
}

struct net_device *rtw_init_netdev(_adapter *old_padapter);
int rtw_os_ndev_alloc(_adapter *adapter);
void rtw_os_ndev_free(_adapter *adapter);
int rtw_os_ndevs_alloc(struct dvobj_priv *dvobj);
unsigned int rtw_os_mon_ifaces_up(_adapter *adapter);

#include "extract.h"

static unsigned int live_ndevs(void)
{
	unsigned int i, n = 0;

	for (i = 0; i < nnd; i++)
		n += nds[i].live;
	return n;
}

/* a device with n adapters, none with a netdev yet */
static void device(int n)
{
	unsigned int i;
	int k;

	for (i = 0; i < nnd; i++)
		if (nds[i].live)
			free(nds[i].nd);
	nnd = 0;
	memset(ads, 0, sizeof(ads));
	memset(&t_dvobj, 0, sizeof(t_dvobj));
	for (k = 0; k < n; k++) {
		ads[k].dvobj = &t_dvobj;
		ads[k].iface_id = k;
		t_dvobj.padapters[k] = &ads[k];
	}
	t_dvobj.iface_nums = n;
	bad_frees = freed_published = freed_ungraced = publishes = published_part = 0;
	read_outside_rcu = read_freed = 0;
	fail_res_for = ~0UL;
	fail_ndev = 0;
	wdevs = 0;
}

/* nothing the scene did was against the rules */
static void sound(const char *scene)
{
	CHECK(bad_frees == 0, "%s: %lu netdevs freed that were not live (freed before)", scene, bad_frees);
	CHECK(freed_published == 0, "%s: %lu netdevs freed while an adapter still pointed at them", scene, freed_published);
	CHECK(freed_ungraced == 0, "%s: %lu netdevs freed with no grace period after their pointer was cleared", scene,
	      freed_ungraced);
	CHECK(published_part == 0, "%s: %lu netdevs published before they were whole", scene, published_part);
	CHECK(read_outside_rcu == 0, "%s: %lu netdevs read outside RCU", scene, read_outside_rcu);
	CHECK(read_freed == 0, "%s: %lu freed netdevs read", scene, read_freed);
}

static void test_probe(void)
{
	char scene[96];
	int k, n = 3;

	device(n);
	CHECK(rtw_os_ndevs_alloc(&t_dvobj) == _SUCCESS, "probe: the netdevs are not had");
	for (k = 0; k < n; k++)
		CHECK(ads[k].pnetdev && ads[k].pnetdev->priv == &ads[k], "probe: adapter %d has no netdev of its own", k);
	CHECK(publishes == (unsigned long)n, "probe: %lu of %d netdevs published through a release", publishes, n);
	CHECK(live_ndevs() == (unsigned int)n && wdevs == n, "probe: %u netdevs, %d wdevs for %d adapters", live_ndevs(), wdevs, n);
	sound("probe");

	for (k = 0; k < n; k++) {
		snprintf(scene, sizeof(scene), "probe, the cfg80211 resources of adapter %d cannot be had", k);
		device(n);
		fail_res_for = (unsigned long)k;
		CHECK(rtw_os_ndevs_alloc(&t_dvobj) == _FAIL, "%s: the probe goes on", scene);
		CHECK(live_ndevs() == 0 && wdevs == 0, "%s: %u netdevs and %d wdevs kept", scene, live_ndevs(), wdevs);
		CHECK(!ads[0].pnetdev && !ads[1].pnetdev && !ads[2].pnetdev, "%s: an adapter points at a netdev that went back",
		      scene);
		sound(scene);
	}
}

/* a new interface on a pool adapter that had one (rtw_os_ndev_init() from cfg80211_rtw_add_virtual_intf()) */
static void test_new_netdev(void)
{
	struct net_device *old;
	unsigned int old_id = 0;
	const char *scene;

	scene = "a new netdev for an adapter that has one";
	device(2);
	CHECK(rtw_os_ndevs_alloc(&t_dvobj) == _SUCCESS, "%s: the probe fails", scene);
	old = ads[1].pnetdev;
	if (old)
		old_id = old->id;	/* the old one is freed by the new one: what stays of it
					 * is its identity, and the allocator may well hand its
					 * address to the new netdev */
	CHECK(rtw_os_ndev_alloc(&ads[1]) == _SUCCESS, "%s: it fails", scene);
	CHECK(ads[1].pnetdev && ads[1].pnetdev->id != old_id && ads[1].pnetdev->priv == &ads[1], "%s: the adapter has no new netdev", scene);
	CHECK(live_ndevs() == 2 && wdevs == 2, "%s: %u netdevs and %d wdevs for 2 adapters", scene, live_ndevs(), wdevs);
	sound(scene);

	scene = "a new netdev for an adapter that has one, its cfg80211 resources cannot be had";
	device(2);
	CHECK(rtw_os_ndevs_alloc(&t_dvobj) == _SUCCESS, "%s: the probe fails", scene);
	fail_res_for = 1;
	CHECK(rtw_os_ndev_alloc(&ads[1]) == _FAIL, "%s: it succeeds", scene);
	CHECK(!ads[1].pnetdev, "%s: the adapter points at a netdev that went back", scene);
	CHECK(live_ndevs() == 1 && wdevs == 1, "%s: %u netdevs and %d wdevs kept for the one adapter left", scene, live_ndevs(),
	      wdevs);
	/* the next new interface on it, or the device going, frees what it has: nothing */
	fail_res_for = ~0UL;
	rtw_os_ndev_free(&ads[1]);
	CHECK(live_ndevs() == 1 && wdevs == 1, "%s, then the free: %u netdevs and %d wdevs", scene, live_ndevs(), wdevs);
	sound(scene);

	scene = "a new netdev for an adapter that has one, no netdev can be had";
	device(2);
	CHECK(rtw_os_ndevs_alloc(&t_dvobj) == _SUCCESS, "%s: the probe fails", scene);
	fail_ndev = 1;
	CHECK(rtw_os_ndev_alloc(&ads[1]) == _FAIL, "%s: it succeeds", scene);
	CHECK(!ads[1].pnetdev && live_ndevs() == 1 && wdevs == 1, "%s: %u netdevs and %d wdevs kept", scene, live_ndevs(), wdevs);
	sound(scene);
}

static void test_free(void)
{
	const char *scene = "the free";

	device(2);
	CHECK(rtw_os_ndevs_alloc(&t_dvobj) == _SUCCESS, "%s: the probe fails", scene);
	rtw_os_ndev_free(&ads[0]);
	rtw_os_ndev_free(&ads[1]);
	CHECK(!ads[0].pnetdev && !ads[1].pnetdev && live_ndevs() == 0 && wdevs == 0, "%s: %u netdevs and %d wdevs kept", scene,
	      live_ndevs(), wdevs);
	sound(scene);
}

static void test_reader(void)
{
	const char *scene = "the reader";
	int run, vif;

	device(2);
	CHECK(rtw_os_ndevs_alloc(&t_dvobj) == _SUCCESS, "%s: the probe fails", scene);
	for (run = 0; run <= 1; run++) {
		for (vif = 0; vif <= 1; vif++) {
			unsigned int want = (run ? RTW_MON_FCSFAIL_IF : 0) | (vif ? RTW_MON_FCSFAIL_VIF : 0);

			ads[1].pnetdev->running = run;
			ads[1].vif_running = vif;
			CHECK(rtw_os_mon_ifaces_up(&ads[1]) == want, "%s: netdev %s, vif %s: up is not %#x", scene,
			      run ? "running" : "down", vif ? "running" : "down", want);
		}
	}
	rtw_os_ndev_free(&ads[1]);
	ads[1].vif_running = false;
	CHECK(rtw_os_mon_ifaces_up(&ads[1]) == 0, "%s: an adapter without a netdev is up", scene);
	CHECK(rcu_depth == 0, "%s: the read-side section is left open", scene);
	sound(scene);
}

int main(void)
{
	test_probe();
	test_new_netdev();
	test_free();
	test_reader();
	device(0);

	printf("ndev-lifetime-test: %lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}

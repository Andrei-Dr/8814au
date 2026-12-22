// SPDX-License-Identifier: GPL-2.0
/*
 * Lock model of cfg80211_rtw_add_virtual_intf() (see the Makefile). The op
 * and the driver functions it reaches are the driver's own, cut out into
 * vif_extract.h; the kernel calls they make are stand-ins that keep the
 * locking of the kernel this is compiled for:
 *
 *   nl80211           calls the op with RTNL held, and from 5.12 with the
 *                     mutex of the wiphy the op is on held too
 *   wiphy_register()  takes RTNL (v6.1 net/wireless/core.c:943), and from
 *                     6.12 also the new wiphy's mutex (v6.12 core.c:965-966)
 *   register_netdev() takes RTNL; the cfg80211 notifier then takes the
 *                     netdev's wiphy mutex from 5.12 (NETDEV_REGISTER)
 *   cfg80211_register_netdevice()  wants RTNL and the wiphy mutex held
 *
 * The monitor interface is added by the driver's own
 * rtw_cfg80211_add_monitor_if(), against pools of netdevs and wdevs. Every
 * netdev the model registers has an address by then, and the model counts
 * any that is registered without one: a vif's netdev allocated in the driver
 * starts at zero and keeps it unless the driver sets it before the add.
 *
 * The teardown (rtw_os_ndevs_unregister(), the driver's own) holds no lock
 * between its steps, so another request can run there: the test runs one
 * at a chosen step (teardown_step()), the add op or the delete op
 * cfg80211_rtw_del_virtual_intf() under nl80211's locks, as if it had
 * taken RTNL at that point.
 *
 * Neither lock is recursive: a lock taken by the thread that holds it is
 * counted as a self-deadlock instead of hanging the test.
 */
#include <stdbool.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#define KERNEL_VERSION(a, b, c) (((a) << 16) + ((b) << 8) + ((c) > 255 ? 255 : (c)))
#define LINUX_VERSION_CODE KERNEL_VERSION(KV_MAJOR, KV_MINOR, 0)
#define CONFIG_IOCTL_CFG80211

#define _SUCCESS 1
#define _FAIL 0
#define ENODEV 19
#define EOPNOTSUPP 95
#define ETH_ALEN 6

typedef unsigned char u8;
typedef unsigned int u32;
typedef void *_thread_hdl_;

enum nl80211_iftype {
	NL80211_IFTYPE_UNSPECIFIED,
	NL80211_IFTYPE_ADHOC,
	NL80211_IFTYPE_STATION,
	NL80211_IFTYPE_AP,
	NL80211_IFTYPE_AP_VLAN,
	NL80211_IFTYPE_WDS,
	NL80211_IFTYPE_MONITOR,
	NL80211_IFTYPE_MESH_POINT,
	NL80211_IFTYPE_P2P_CLIENT,
	NL80211_IFTYPE_P2P_GO,
	NL80211_IFTYPE_P2P_DEVICE,
};

/* the model's objects */
typedef long atomic_long_t;
struct dvobj_priv;
struct wiphy {
	int id;
	int registered;
	int mutex;		/* holders of the wiphy mutex */
	struct dvobj_priv *dvobj;
	struct _ADAPTER *adapter;	/* the adapter it was made for */
};
struct wireless_dev {
	struct wiphy *wiphy;
	struct net_device *netdev;
	enum nl80211_iftype iftype;
};
struct net_device {
	char name[16];
	u8 addr[ETH_ALEN];
	int registered;
	int type;
	unsigned int priv_flags;
	const void *netdev_ops;
	void (*priv_destructor)(struct net_device *ndev);
	struct wireless_dev *ieee80211_ptr;
	struct wireless_dev wdev;
	long priv[4];		/* netdev_priv() */
};
struct vif_params {
	u32 flags;
};
#define MONITOR_FLAG_CHANGED (1u << 7)

struct rtw_netdev_priv_indicator {
	void *priv;
	u32 sizeof_priv;
};
struct rtw_wdev_priv {
	int mon_vif_closed;
	struct net_device *pmon_ndev;
	char ifname_mon[16];
};

typedef struct _ADAPTER {
	int iface_id;
	int registered;
	u8 ndev_unregistering;
	int DriverState;
	int allocs;		/* rtw_os_ndev_alloc() calls */
	u8 mac[ETH_ALEN];
	struct dvobj_priv *dvobj;
	struct net_device *pnetdev;
	struct wiphy *wiphy;
	struct wireless_dev *rtw_wdev;
	struct rtw_wdev_priv wdev_priv;
	struct {
		atomic_long_t mon_vif_tx_drop;
	} xmitpriv;
} _adapter;

struct dvobj_priv {
	_thread_hdl_ rtnl_lock_holder;
	u8 rtnl_holder_has_wiphy;
	u8 ndevs_closed;
	int iface_nums;
	_adapter *padapters[CONFIG_IFACE_NUMBER];
	struct wiphy *wiphy;	/* RTW_SINGLE_WIPHY */
};

struct task_struct {
	const char *comm;
	int pid;
};
static struct task_struct nl80211_task = { "nl80211", 1 };
#define current (&nl80211_task)

#define wiphy_to_dvobj(w) ((w)->dvobj)
#define wiphy_to_adapter(w) ((w)->adapter)
#define adapter_to_dvobj(a) ((a)->dvobj)
#if defined(RTW_SINGLE_WIPHY)
#define adapter_to_wiphy(a) ((a)->dvobj->wiphy)
#else
#define adapter_to_wiphy(a) ((a)->wiphy)
#endif
#define adapter_mac_addr(a) ((a)->mac)
#define dvobj_get_primary_adapter(d) ((d)->padapters[0])
#define adapter_wdev_data(a) (&(a)->wdev_priv)
#define netdev_priv(n) ((void *)(n)->priv)
#define rtw_netdev_priv(n) (((struct rtw_netdev_priv_indicator *)netdev_priv(n))->priv)
#define wdev_to_ndev(w) ((w)->netdev)
#define DRIVER_DISAPPEAR 4
#define rcu_access_pointer(p) (p)
#define rcu_assign_pointer(p, v) ((p) = (v))
#define RCU_INIT_POINTER(p, v) ((p) = (v))
#define atomic_long_set(p, v) (*(p) = (v))
#define strscpy(d, s, n) snprintf((d), (n), "%s", (s))
#define ARPHRD_IEEE80211_RADIOTAP 803
#define IFF_NO_QUEUE (1u << 21)
#define EINVAL 22
#define ENOMEM 12
#define EBUSY 16

#define ERR_PTR(e) ((void *)(intptr_t)(e))
#define IS_ERR(p) ((uintptr_t)(p) >= (uintptr_t)-4095)
#define PTR_ERR(p) ((long)(intptr_t)(p))

#define FUNC_WIPHY_FMT "%s(phy%d)"
#define FUNC_WIPHY_ARG(w) __func__, (w)->id
#define FUNC_NDEV_FMT "%s(%s)"
#define FUNC_NDEV_ARG(n) __func__, (n)->name
#define FUNC_ADPT_FMT "%s(adapter%d)"
#define FUNC_ADPT_ARG(a) __func__, (a)->iface_id
#define RTW_INFO(fmt, ...) do { if (0) printf(fmt, ##__VA_ARGS__); } while (0)
#define RTW_WARN(fmt, ...) do { if (0) printf(fmt, ##__VA_ARGS__); } while (0)

/* what the model saw in one call */
static int rtnl_depth;
static int deadlocks;
static int misuse;	/* a lock that should have been held was not */
static int warns;

#define rtw_warn_on(c) do { if (c) warns++; } while (0)
#define ASSERT_RTNL() do { if (!rtnl_depth) misuse++; } while (0)

/*
 * The teardown's own RTNL sections (not those of a request run inside it).
 * The interfaces must be closed before a release of RTNL by the teardown that
 * comes before its loop reads the first adapter: taking RTNL waits out a
 * request that read the flag before it was set, and every request that takes
 * RTNL after the release reads it set. Closed with no such release (outside
 * RTNL, or after the lock was dropped), a request that read the flag open can
 * still be running when the loop reads its adapter.
 */
static struct dvobj_priv *model_dvobj;
static int in_teardown, in_request;
static int td_published;	/* the teardown released RTNL with the interfaces closed */
static int td_visits, published_at_first_visit;

static void rtnl_lock(void)
{
	if (rtnl_depth)
		deadlocks++;
	rtnl_depth++;
}

static void rtnl_unlock(void)
{
	if (in_teardown && !in_request && model_dvobj->ndevs_closed)
		td_published = 1;
	rtnl_depth--;
}

static int rtnl_is_locked(void)
{
	return rtnl_depth > 0;
}

static void wiphy_lock(struct wiphy *w)
{
	if (w->mutex)
		deadlocks++;
	w->mutex++;
}

static void wiphy_unlock(struct wiphy *w)
{
	w->mutex--;
}

static int wiphy_register(struct wiphy *w)
{
	rtnl_lock();
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0)
	wiphy_lock(w);
#endif
	w->registered = 1;
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0)
	wiphy_unlock(w);
#endif
	rtnl_unlock();
	return 0;
}

/* netdevs registered with an all-zero address: a vif the driver added without setting one */
static int no_address;

static void ndev_registered(struct net_device *ndev)
{
	static const u8 zero[ETH_ALEN];

	if (memcmp(ndev->addr, zero, ETH_ALEN) == 0)
		no_address++;
	ndev->registered = 1;
}

static int register_netdevice(struct net_device *ndev)
{
	if (!rtnl_depth)
		misuse++;
#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 12, 0)
	/* the cfg80211 notifier, NETDEV_REGISTER */
	wiphy_lock(ndev->ieee80211_ptr->wiphy);
	wiphy_unlock(ndev->ieee80211_ptr->wiphy);
#endif
	ndev_registered(ndev);
	return 0;
}

static int register_netdev(struct net_device *ndev)
{
	int ret;

	rtnl_lock();
	ret = register_netdevice(ndev);
	rtnl_unlock();
	return ret;
}

#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 12, 0)
__attribute__((unused)) static int cfg80211_register_netdevice(struct net_device *ndev)
{
	if (!rtnl_depth || !ndev->ieee80211_ptr->wiphy->mutex)
		misuse++;
	ndev_registered(ndev);
	return 0;
}
#endif

/* a netdev unregistered that is not registered: the kernel's BUG_ON in unregister_netdevice_many() */
static int unregistered_twice;

static void ndev_unregistered(struct net_device *ndev)
{
	if (!ndev->registered)
		unregistered_twice++;
	ndev->registered = 0;
}

static void unregister_netdevice(struct net_device *ndev)
{
	if (!rtnl_depth)
		misuse++;
#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 12, 0)
	/* the cfg80211 notifier, NETDEV_UNREGISTER */
	wiphy_lock(ndev->ieee80211_ptr->wiphy);
	wiphy_unlock(ndev->ieee80211_ptr->wiphy);
#endif
	ndev_unregistered(ndev);
}

static void unregister_netdev(struct net_device *ndev)
{
	rtnl_lock();
	unregister_netdevice(ndev);
	rtnl_unlock();
}

#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 12, 0)
__attribute__((unused)) static void cfg80211_unregister_netdevice(struct net_device *ndev)
{
	if (!rtnl_depth || !ndev->ieee80211_ptr->wiphy->mutex)
		misuse++;
	ndev_unregistered(ndev);
}
#endif

/*
 * The teardown's steps where it holds no lock: another request can take RTNL
 * there. The test arms one request at one step of one adapter; it runs once.
 */
enum td_step { TD_NONE, TD_VISIT, TD_UNREGISTERED };
static enum td_step hook_step;
static _adapter *hook_adapter;
static void (*hook_request)(void);
static int hook_fired, hook_locked;

static void teardown_step(enum td_step step, _adapter *adapter)
{
	void (*request)(void) = hook_request;

	if (!in_teardown || in_request)
		return;
	/* the loop has read the first adapter it unregisters */
	if (step == TD_VISIT && td_visits++ == 0)
		published_at_first_visit = td_published;
	if (!request || step != hook_step || adapter != hook_adapter)
		return;
	hook_request = NULL;
	hook_fired++;
	if (rtnl_depth)
		hook_locked++;
	in_request = 1;
	request();
	in_request = 0;
}

/* rtw_os_ndev_unregister(): the adapter was read as registered, nothing unregistered yet */
static void rtw_cfg80211_ch_switch_notify_stop(_adapter *adapter)
{
	teardown_step(TD_VISIT, adapter);
}

/* the cfg80211 resources of the adapter, after its netdev is unregistered */
static void rtw_cfg80211_ndev_res_unregister(_adapter *adapter)
{
	teardown_step(TD_UNREGISTERED, adapter);
}

/* the device's cfg80211 resources, after the loop */
static void rtw_cfg80211_dev_res_unregister(struct dvobj_priv *dvobj)
{
#if defined(RTW_SINGLE_WIPHY)
	dvobj->wiphy->registered = 0;
#endif
}

/* the steps around registration that take no lock */
static struct net_device ndev_pool[8];
static struct wiphy wiphy_pool[8];
static int ndev_used, wiphy_used;

static struct wiphy *model_wiphy(struct dvobj_priv *dvobj, _adapter *adapter)
{
	struct wiphy *w = &wiphy_pool[wiphy_used++];

	w->id = wiphy_used - 1;
	w->dvobj = dvobj;
	w->adapter = adapter;
	return w;
}

static struct net_device *model_ndev(_adapter *adapter)
{
	struct net_device *n = &ndev_pool[ndev_used++];

	snprintf(n->name, sizeof(n->name), "wlan%d", adapter->iface_id);
	memcpy(n->addr, adapter->mac, ETH_ALEN); /* as the probe leaves it: rtw_os_ndev_init() set it */
	n->wdev.wiphy = adapter_to_wiphy(adapter);
	n->wdev.netdev = n;
	n->wdev.iftype = NL80211_IFTYPE_STATION;
	n->ieee80211_ptr = &n->wdev;
	((struct rtw_netdev_priv_indicator *)netdev_priv(n))->priv = adapter;
	return n;
}

/* rtw_os_ndev_alloc(): a netdev and, where each adapter owns one, a wiphy */
static int rtw_os_ndev_alloc(_adapter *adapter)
{
	adapter->allocs++;
#if !defined(RTW_SINGLE_WIPHY)
	adapter->wiphy = model_wiphy(adapter->dvobj, adapter);
#endif
	adapter->pnetdev = model_ndev(adapter);
	return _SUCCESS;
}

static void rtw_os_ndev_free(_adapter *adapter)
{
	adapter->pnetdev = NULL;
}

static void rtw_init_netdev_name(struct net_device *ndev, const char *name)
{
	snprintf(ndev->name, sizeof(ndev->name), "%s", name);
}

static void eth_hw_addr_set(struct net_device *ndev, const u8 *addr)
{
	memcpy(ndev->addr, addr, ETH_ALEN);
}

static void rtw_cfg80211_ch_switch_notify_start(_adapter *adapter)
{
}

/* unused where all adapters share one wiphy */
__attribute__((unused)) static void rtw_wiphy_unregister(struct wiphy *wiphy)
{
	wiphy->registered = 0;
}

static void rtw_cfgvendor_attach(struct wiphy *wiphy)
{
}

static void rtw_regd_init(struct wiphy *wiphy)
{
}

/* the monitor interface's allocations, from pools the test resets */
#define RTW_MON_FCSFAIL_VIF 1
static const int rtw_cfg80211_monitor_if_ops;
static struct net_device mon_pool[4];
static struct wireless_dev mon_wdev_pool[4];
static int mon_used, mon_wdev_used;

static struct net_device *alloc_etherdev(size_t priv)
{
	if (priv > sizeof(mon_pool[0].priv) || mon_used == 4)
		return NULL;
	return &mon_pool[mon_used++];
}

static void free_netdev(struct net_device *ndev)
{
}

static void *rtw_zmalloc(size_t sz)
{
	if (sz != sizeof(struct wireless_dev) || mon_wdev_used == 4)
		return NULL;
	return &mon_wdev_pool[mon_wdev_used++];
}

static void rtw_mfree(u8 *p, size_t sz)
{
}

static void rtw_ndev_destructor(struct net_device *ndev)
{
}

static void rtw_cfg80211_mon_fcsfail(_adapter *padapter, int what, bool on, bool off, bool given, u32 flags)
{
}

static void rtw_cfg80211_mon_crc_err_sync(_adapter *padapter)
{
}

static int rtw_cfg80211_add_monitor_if(_adapter *padapter, char *name, struct net_device **ndev);
__attribute__((unused)) static _adapter *dvobj_get_unregisterd_adapter(struct dvobj_priv *dvobj);
__attribute__((unused)) static int rtw_os_ndev_register(_adapter *adapter, const char *name);
__attribute__((unused)) static int rtw_os_ndev_init(_adapter *adapter, const char *name);
__attribute__((unused)) static int rtw_cfg80211_ndev_res_register(_adapter *adapter);
__attribute__((unused)) static int rtw_wiphy_register(struct wiphy *wiphy);
static inline u8 rtw_rtnl_lock_needed(struct dvobj_priv *dvobj);
static inline void rtw_set_rtnl_lock_holder(struct dvobj_priv *dvobj, _thread_hdl_ thd_hdl);
static void rtw_os_ndev_unregister(_adapter *adapter);
static void rtw_os_ndevs_unregister(struct dvobj_priv *dvobj);
__attribute__((unused)) static int cfg80211_rtw_del_virtual_intf(struct wiphy *wiphy, struct wireless_dev *wdev);

#include "vif_extract.h"

/* the test */
static int failures, checks;

#define CHECK(cond, ...) do { \
	checks++; \
	if (!(cond)) { \
		failures++; \
		printf("FAIL " VARIANT ": " __VA_ARGS__); \
		printf("\n"); \
	} \
} while (0)

static struct dvobj_priv dvobj;
static _adapter adapters[CONFIG_IFACE_NUMBER];

/*
 * A device whose adapters are allocated and registered as the probe leaves
 * them; @registered[i] = 0 leaves adapter i unregistered, as the probe
 * before it reaches the adapter, or the teardown after it.
 */
static void setup(const int *registered)
{
	int i;

	memset(&dvobj, 0, sizeof(dvobj));
	memset(adapters, 0, sizeof(adapters));
	memset(ndev_pool, 0, sizeof(ndev_pool));
	memset(wiphy_pool, 0, sizeof(wiphy_pool));
	memset(mon_pool, 0, sizeof(mon_pool));
	memset(mon_wdev_pool, 0, sizeof(mon_wdev_pool));
	ndev_used = wiphy_used = mon_used = mon_wdev_used = 0;
#if defined(RTW_SINGLE_WIPHY)
	dvobj.wiphy = model_wiphy(&dvobj, &adapters[0]);
	dvobj.wiphy->registered = 1;
#endif
	dvobj.iface_nums = CONFIG_IFACE_NUMBER;
	for (i = 0; i < CONFIG_IFACE_NUMBER; i++) {
		_adapter *a = &adapters[i];

		a->iface_id = i;
		a->dvobj = &dvobj;
		dvobj.padapters[i] = a;
		/* a burned-in address, different per adapter: an all-zero netdev is the bug state */
		a->mac[0] = 0x02;
		a->mac[5] = (u8)(0x10 + i);
#if !defined(RTW_SINGLE_WIPHY)
		a->wiphy = model_wiphy(&dvobj, a);
		/* the probe registers the wiphy before the netdev and the flag */
		a->wiphy->registered = 1;
#endif
		a->registered = registered[i];
#if defined(RTW_SINGLE_WIPHY)
		/* the probe allocates only the primary adapter's netdev (CONFIG_RTW_DYNAMIC_NDEV) */
		if (i && !registered[i])
			continue;
#endif
		a->pnetdev = model_ndev(a);
		a->pnetdev->registered = registered[i];
		a->rtw_wdev = a->pnetdev->ieee80211_ptr;
	}
	model_dvobj = &dvobj;
	deadlocks = misuse = warns = unregistered_twice = no_address = 0;
	hook_step = TD_NONE;
	hook_adapter = NULL;
	hook_request = NULL;
	hook_fired = hook_locked = 0;
}

/* nl80211_new_interface(): the op on @w, with nl80211's locks held */
static struct wireless_dev *nl80211_add(struct wiphy *w, enum nl80211_iftype type)
{
	struct wireless_dev *wdev;

	rtnl_lock();
#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 12, 0)
	wiphy_lock(w);
#endif
	wdev = cfg80211_rtw_add_virtual_intf(w, "new0", 0, type, NULL);
	CHECK(rtnl_depth == 1, "the op left RTNL at depth %d", rtnl_depth);
#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 12, 0)
	CHECK(w->mutex == 1, "the op left the wiphy mutex at %d", w->mutex);
	wiphy_unlock(w);
#endif
	rtnl_unlock();
	CHECK(dvobj.rtnl_lock_holder == NULL, "the op left itself as the RTNL holder");
	CHECK(dvobj.rtnl_holder_has_wiphy == 0, "the op left the wiphy-mutex mark set");
	return wdev;
}

/* nl80211_del_interface(): the delete op on @w, with nl80211's locks held */
__attribute__((unused)) static int nl80211_del(struct wiphy *w, struct wireless_dev *wdev)
{
	int ret;

	rtnl_lock();
#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 12, 0)
	wiphy_lock(w);
#endif
	ret = cfg80211_rtw_del_virtual_intf(w, wdev);
	CHECK(rtnl_depth == 1, "the delete op left RTNL at depth %d", rtnl_depth);
#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 12, 0)
	CHECK(w->mutex == 1, "the delete op left the wiphy mutex at %d", w->mutex);
	wiphy_unlock(w);
#endif
	rtnl_unlock();
	CHECK(dvobj.rtnl_lock_holder == NULL, "the delete op left itself as the RTNL holder");
	CHECK(dvobj.rtnl_holder_has_wiphy == 0, "the delete op left the wiphy-mutex mark set");
	return ret;
}

/*
 * The teardown (rtw_os_ndevs_unregister()), with the request armed by
 * arm() run at its step. It closes the interfaces in its first RTNL
 * section, before the loop reads any adapter, and leaves every netdev
 * unregistered, each once.
 */
static void arm(enum td_step step, int adapter, void (*request)(void))
{
	hook_step = step;
	hook_adapter = &adapters[adapter];
	hook_request = request;
}

static void run_teardown(const char *scene, int armed)
{
	int i;

	td_published = td_visits = 0;
	published_at_first_visit = -1;
	in_teardown = 1;
	rtw_os_ndevs_unregister(&dvobj);
	in_teardown = 0;
	CHECK(td_visits > 0 && published_at_first_visit == 1,
	      "%s: the interfaces not closed by a release of RTNL before the loop read its first adapter (%d visit(s))",
	      scene, td_visits);
	CHECK(hook_fired == armed, "%s: the request armed in the teardown ran %d time(s)", scene, hook_fired);
	CHECK(hook_locked == 0, "%s: the teardown held RTNL at the step the request ran", scene);
	CHECK(rtnl_depth == 0, "%s: the teardown left RTNL at depth %d", scene, rtnl_depth);
	CHECK(deadlocks == 0 && misuse == 0 && warns == 0, "%s: %d lock(s) taken again, %d missing, %d warning(s)", scene,
	      deadlocks, misuse, warns);
	CHECK(no_address == 0, "%s: %d netdev(s) registered with no address", scene, no_address);
	CHECK(unregistered_twice == 0, "%s: %d netdev(s) unregistered twice", scene, unregistered_twice);
	for (i = 0; i < CONFIG_IFACE_NUMBER; i++) {
		CHECK(!adapters[i].registered, "%s: adapter %d left registered", scene, i);
		CHECK(!adapters[i].pnetdev || !adapters[i].pnetdev->registered,
		      "%s: adapter %d's netdev left registered on an adapter that is freed next", scene, i);
	}
}

/* the requests a test runs inside the teardown */
static struct wireless_dev *req_wdev;
__attribute__((unused)) static int req_ret;

static struct wiphy *adapter0_wiphy(void);

static void req_add_station(void)
{
	req_wdev = nl80211_add(adapter0_wiphy(), NL80211_IFTYPE_STATION);
}

#if defined(RTW_SINGLE_WIPHY)
static void req_del_adapter1(void)
{
	req_ret = nl80211_del(adapter0_wiphy(), adapters[1].pnetdev->ieee80211_ptr);
}
#endif

/*
 * A station interface asked for while the teardown is at @step of adapter
 * @at: refused with -ENODEV (or, where each adapter owns its wiphy, as it
 * always is), no adapter taken from the pool.
 */
static void add_in_teardown(const char *scene, const int *registered, enum td_step step, int at, long err)
{
	int i;

	setup(registered);
	req_wdev = NULL;
	arm(step, at, req_add_station);
	run_teardown(scene, 1);
	CHECK(IS_ERR(req_wdev) && PTR_ERR(req_wdev) == err, "%s: the add not refused with %ld (%ld)", scene, err,
	      IS_ERR(req_wdev) ? PTR_ERR(req_wdev) : 0L);
	for (i = 0; i < CONFIG_IFACE_NUMBER; i++)
		CHECK(adapters[i].allocs == 0, "%s: adapter %d taken from the pool", scene, i);
}

#if !defined(RTW_SINGLE_WIPHY)
/*
 * Each adapter owns its wiphy: a station or AP interface would need another
 * adapter's wiphy registered from inside the op. It is refused, before
 * anything is taken or allocated.
 */
static void refused(const char *scene, const int *registered, int on, enum nl80211_iftype type)
{
	struct wireless_dev *wdev;
	struct wiphy *before[CONFIG_IFACE_NUMBER];
	struct net_device *nbefore[CONFIG_IFACE_NUMBER];
	int i;

	setup(registered);
	for (i = 0; i < CONFIG_IFACE_NUMBER; i++) {
		before[i] = adapters[i].wiphy;
		nbefore[i] = adapters[i].pnetdev;
	}
	wdev = nl80211_add(adapters[on].wiphy, type);
	CHECK(deadlocks == 0, "%s: %d lock(s) taken again by the thread that holds them (self-deadlock)", scene,
	      deadlocks);
	CHECK(IS_ERR(wdev) && PTR_ERR(wdev) == -EOPNOTSUPP, "%s: not refused with -EOPNOTSUPP (%ld)", scene,
	      IS_ERR(wdev) ? PTR_ERR(wdev) : 0L);
	CHECK(misuse == 0, "%s: a netdev registered without the locks it needs", scene);
	CHECK(warns == 0, "%s: %d warning(s)", scene, warns);
	for (i = 0; i < CONFIG_IFACE_NUMBER; i++) {
		CHECK(adapters[i].allocs == 0, "%s: adapter %d got a new netdev/wiphy", scene, i);
		CHECK(adapters[i].wiphy == before[i] && adapters[i].pnetdev == nbefore[i],
		      "%s: adapter %d's netdev or wiphy replaced", scene, i);
		CHECK(adapters[i].registered == registered[i], "%s: adapter %d's registration changed", scene, i);
	}
}

#endif

/*
 * The monitor interface (rtw_cfg80211_add_monitor_if(), the driver's own):
 * the first is added and registered on the op's wiphy; a second on the same
 * adapter is refused with -EBUSY, never -EOPNOTSUPP.
 */
static void monitor_twice(const char *scene, const int *registered, struct wiphy *(*op_wiphy)(void))
{
	struct wireless_dev *wdev;
	struct net_device *first;
	_adapter *a;

	setup(registered);
	a = wiphy_to_adapter(op_wiphy());
	wdev = nl80211_add(op_wiphy(), NL80211_IFTYPE_MONITOR);
	first = a->wdev_priv.pmon_ndev;
	CHECK(!IS_ERR(wdev) && first && wdev == first->ieee80211_ptr && first->registered,
	      "%s: the first monitor interface not added (%ld)", scene, IS_ERR(wdev) ? PTR_ERR(wdev) : 0L);
	CHECK(first && wdev == first->ieee80211_ptr && wdev->wiphy == op_wiphy() &&
	      wdev->iftype == NL80211_IFTYPE_MONITOR, "%s: the monitor interface not on the op's wiphy", scene);
	CHECK(first && memcmp(first->addr, a->mac, ETH_ALEN) == 0,
	      "%s: the monitor interface's netdev not the adapter's address", scene);
	CHECK(no_address == 0, "%s: %d netdev(s) registered with no address", scene, no_address);
	CHECK(deadlocks == 0 && misuse == 0 && warns == 0,
	      "%s: first monitor add: %d lock(s) taken again, %d missing, %d warning(s)", scene, deadlocks, misuse,
	      warns);
	wdev = nl80211_add(op_wiphy(), NL80211_IFTYPE_MONITOR);
	CHECK(IS_ERR(wdev) && PTR_ERR(wdev) == -EBUSY, "%s: a second monitor interface not refused with -EBUSY (%ld)",
	      scene, IS_ERR(wdev) ? PTR_ERR(wdev) : 0L);
	CHECK(a->wdev_priv.pmon_ndev == first && mon_used == 1, "%s: the second monitor add replaced the first",
	      scene);
	CHECK(deadlocks == 0 && misuse == 0, "%s: second monitor add: a lock taken again or missing", scene);
}

#if defined(RTW_SINGLE_WIPHY)
/*
 * One wiphy for all adapters, registered by the probe before the primary
 * adapter's netdev and unregistered by the teardown after it: while the
 * primary adapter is not registered, a station interface is refused with
 * -ENODEV and no adapter is taken from the pool, neither the primary (its
 * netdev would be allocated again under the probe) nor one the teardown has
 * passed (its netdev would stay registered on a freed adapter).
 */
static void single_refused(const char *scene, const int *registered)
{
	struct wireless_dev *wdev;
	struct net_device *nbefore[CONFIG_IFACE_NUMBER];
	int i;

	setup(registered);
	for (i = 0; i < CONFIG_IFACE_NUMBER; i++)
		nbefore[i] = adapters[i].pnetdev;
	wdev = nl80211_add(dvobj.wiphy, NL80211_IFTYPE_STATION);
	CHECK(deadlocks == 0 && misuse == 0 && warns == 0, "%s: %d lock(s) taken again, %d missing, %d warning(s)",
	      scene, deadlocks, misuse, warns);
	CHECK(IS_ERR(wdev) && PTR_ERR(wdev) == -ENODEV, "%s: not refused with -ENODEV (%ld)", scene,
	      IS_ERR(wdev) ? PTR_ERR(wdev) : 0L);
	for (i = 0; i < CONFIG_IFACE_NUMBER; i++) {
		CHECK(adapters[i].allocs == 0 && adapters[i].pnetdev == nbefore[i],
		      "%s: adapter %d's netdev allocated again", scene, i);
		CHECK(adapters[i].registered == registered[i], "%s: adapter %d's registration changed", scene, i);
	}
	CHECK(wiphy_used == 1, "%s: a wiphy made", scene);
}
#endif

static struct wiphy *adapter0_wiphy(void)
{
	return adapter_to_wiphy(&adapters[0]);
}

int main(void)
{
#if !defined(RTW_SINGLE_WIPHY)
	static const enum nl80211_iftype types[] = { NL80211_IFTYPE_STATION, NL80211_IFTYPE_AP };
	unsigned int t;
#if CONFIG_IFACE_NUMBER == 1
	static const int probe[1] = { 0 }, up[1] = { 1 };

	for (t = 0; t < sizeof(types) / sizeof(types[0]); t++) {
		/* the probe between wiphy_register() and the netdev's registration */
		refused("probe: wiphy up, netdev not yet", probe, 0, types[t]);
		refused("adapter up", up, 0, types[t]);
	}
	monitor_twice("monitor, adapter up", up, adapter0_wiphy);
	setup(up);
	run_teardown("teardown", 0);
	add_in_teardown("teardown: add after the netdev is unregistered", up, TD_UNREGISTERED, 0, -ENODEV);
#else
	static const int probe[2] = { 1, 0 }, teardown[2] = { 0, 1 }, up[2] = { 1, 1 };

	for (t = 0; t < sizeof(types) / sizeof(types[0]); t++) {
		refused("probe: adapter 1 not yet registered, op on adapter 0's wiphy", probe, 0, types[t]);
		refused("teardown: adapter 0 unregistered, op on adapter 1's wiphy", teardown, 1, types[t]);
		refused("both adapters up", up, 0, types[t]);
	}
	monitor_twice("monitor, both adapters up", up, adapter0_wiphy);
	setup(up);
	run_teardown("teardown", 0);
	add_in_teardown("teardown: add after adapter 0's netdev is unregistered", up, TD_UNREGISTERED, 0, -ENODEV);
	add_in_teardown("teardown: add as the teardown reads adapter 1", up, TD_VISIT, 1, -ENODEV);
#endif
#else
	/* one wiphy for all adapters: adapter 1's station netdev is added on it */
	static const int dyn[2] = { 1, 0 }, both[2] = { 1, 1 };
	struct wireless_dev *wdev;

	setup(dyn);
	wdev = nl80211_add(dvobj.wiphy, NL80211_IFTYPE_STATION);
	CHECK(deadlocks == 0, "single wiphy: %d lock(s) taken again (self-deadlock)", deadlocks);
	CHECK(!IS_ERR(wdev) && adapters[1].pnetdev && wdev == adapters[1].pnetdev->ieee80211_ptr,
	      "single wiphy: the station interface not added (%ld)", IS_ERR(wdev) ? PTR_ERR(wdev) : 0L);
	CHECK(adapters[1].registered == 1 && adapters[1].pnetdev->registered == 1,
	      "single wiphy: the new netdev not registered");
	CHECK(misuse == 0 && warns == 0, "single wiphy: a lock missing (%d) or a warning (%d)", misuse, warns);
	CHECK(dvobj.wiphy->registered == 1 && wiphy_used == 1, "single wiphy: a wiphy made or registered again");
	monitor_twice("single wiphy: monitor, adapter 0 up", dyn, adapter0_wiphy);

	/* the probe between wiphy_register() and the primary netdev; the teardown once the loop has passed adapter 1 */
	single_refused("single wiphy, probe: primary adapter not yet registered", (const int[2]){ 0, 0 });
	/* the teardown after the primary adapter, before adapter 1 */
	single_refused("single wiphy, teardown: primary adapter unregistered, adapter 1 not yet", (const int[2]){ 0, 1 });

	/*
	 * The teardown reads each adapter's flag without RTNL. An add that got
	 * RTNL once it had started would take adapter 1 and set its flag when
	 * done, after the loop may have read it as unregistered: refused.
	 */
	setup(dyn);
	run_teardown("single wiphy: teardown", 0);
	add_in_teardown("single wiphy: add as the teardown reads the primary adapter", dyn, TD_VISIT, 0, -ENODEV);
	add_in_teardown("single wiphy: add after the primary adapter's netdev is unregistered", dyn, TD_UNREGISTERED, 0,
			-ENODEV);

	/*
	 * A delete of adapter 1's interface once the teardown has started: the
	 * loop may have read adapter 1 as registered and unregisters its netdev
	 * itself. Deleted too, it would be unregistered twice: refused.
	 */
	setup(both);
	req_ret = 0;
	arm(TD_VISIT, 1, req_del_adapter1);
	run_teardown("single wiphy: delete as the teardown reads adapter 1", 1);
	CHECK(req_ret == -ENODEV, "single wiphy: delete as the teardown reads adapter 1: not refused with -ENODEV (%d)",
	      req_ret);
	setup(both);
	req_ret = 0;
	arm(TD_UNREGISTERED, 0, req_del_adapter1);
	run_teardown("single wiphy: delete after the primary adapter's netdev is unregistered", 1);
	CHECK(req_ret == -ENODEV,
	      "single wiphy: delete after the primary adapter's netdev is unregistered: not refused with -ENODEV (%d)",
	      req_ret);

	/* an add and a delete before the teardown: the teardown takes down what they left */
	setup(dyn);
	wdev = nl80211_add(dvobj.wiphy, NL80211_IFTYPE_STATION);
	CHECK(!IS_ERR(wdev) && adapters[1].registered == 1, "single wiphy: add before the teardown failed (%ld)",
	      IS_ERR(wdev) ? PTR_ERR(wdev) : 0L);
	run_teardown("single wiphy: teardown after an add", 0);
	setup(both);
	CHECK(nl80211_del(dvobj.wiphy, adapters[1].pnetdev->ieee80211_ptr) == 0 && !adapters[1].registered &&
	      !adapters[1].pnetdev->registered, "single wiphy: delete before the teardown failed");
	run_teardown("single wiphy: teardown after a delete", 0);
#endif
	printf("%s: %d of %d checks passed\n", VARIANT, checks - failures, checks);
	return failures != 0;
}

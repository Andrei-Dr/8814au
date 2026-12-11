# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""iface.set_power_save: the power save state of `iw dev IF set power_save on|off`, read back.

cfg80211 keeps the state per interface (wdev->ps) and answers GET_POWER_SAVE
from it. It calls the driver's set_power_mgmt only when a request changes that
state, and again when a station interface comes up. This driver records it
(cfg80211_rtw_set_power_mgmt, os_dep/linux/ioctl_cfg80211.c) and refuses the
monitor vif, which has no power save of its own.
"""
import errno

from .errors import Rtl8814auError
from .ops import Result, op
from .transport import TransportError

PREFIX = 'NL80211_PS_'


def power_save(ctx, i):
    """The power save state cfg80211 keeps for interface I (GET_POWER_SAVE): True, False, or None when the kernel
    has none (EOPNOTSUPP: the wiphy has no set_power_mgmt). Any other error is the call's."""
    try:
        msgs = ctx.transport.nl80211('NL80211_CMD_GET_POWER_SAVE', {'NL80211_ATTR_IFINDEX': i['ifindex']})
    except TransportError as e:
        if e.errno == errno.EOPNOTSUPP:
            return None
        raise
    state = msgs[0]['attrs'].get('NL80211_ATTR_PS_STATE') if msgs else None
    if state is None:
        return None
    return state == ctx.manifest.value('nl80211_ps_state', PREFIX + 'ENABLED')


def own_interface(live, i):
    """The name of the adapter's own interface on I's wiphy (the lowest wdev: Live.role)."""
    for x in sorted(live.ifaces().values(), key=lambda x: x['ifindex']):
        if x['wiphy'] == i['wiphy'] and live.role(x['ifname']) == 'adapter':
            return x['ifname']
    return None


@op('iface.set_power_save')
def iface_set_power_save(ctx, ifname, enabled):
    m = ctx.manifest
    live = ctx.live
    i = live.iface(ifname)
    if live.role(ifname) == 'vif':
        own = own_interface(live, i)
        raise Rtl8814auError('wrong_state', '%s is the adapter\'s monitor vif, which has no power save (the driver '
                             'refuses it); nothing was sent' % ifname,
                             hint='power save is the adapter\'s own interface\'s: {"ifname": "%s", "enabled": %s}'
                             % (own, 'true' if enabled else 'false'))
    before = power_save(ctx, i)
    result = {'ifname': ifname, 'enabled': enabled}
    if before is enabled:
        # cfg80211 answers 0 without calling the driver when the state is the one it keeps (nl80211_set_power_save)
        return Result(result, changed=False, previous={'enabled': before})
    warnings = []
    now = live.refresh_iface(ifname) or i
    if now['iftype'] != 'station':
        warnings.append('%s is a %s interface: the driver records power save and applies it while the interface is '
                        'a station linked to an AP' % (ifname, now['iftype']))
    state = m.value('nl80211_ps_state', PREFIX + ('ENABLED' if enabled else 'DISABLED'))
    ctx.nl80211('NL80211_CMD_SET_POWER_SAVE', {'NL80211_ATTR_IFINDEX': i['ifindex'], 'NL80211_ATTR_PS_STATE': state})
    if ctx.dry_run:
        return Result(result, changed=True, previous={'enabled': before}, warnings=warnings)
    try:
        after = power_save(ctx, i)
    except (Rtl8814auError, TransportError) as e:
        # the request is in force: never lose `previous` to an error envelope
        return Result(result, changed=True, previous={'enabled': before},
                      warnings=warnings + ['the power save state could not be read back after the request (%s); '
                                           'iface.info shows it' % e.message])
    result['enabled'] = after
    return Result(result, changed=after != before, previous={'enabled': before}, warnings=warnings)

# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""iface.set_power_save: the power save state of `iw dev IF set power_save on|off`, read back.

cfg80211 keeps the state per interface (wdev->ps) and answers GET_POWER_SAVE
from it. It calls the driver's set_power_mgmt only when a request changes that
state, and (the kernel's cfg80211, not this tree) again when a station interface
comes up. This driver (cfg80211_rtw_set_power_mgmt, os_dep/linux/ioctl_cfg80211.c)
refuses the monitor vif, which has no power save of its own, and in a build
without LPS (the default: CONFIG_POWER_SAVING = n) refuses "on" with EOPNOTSUPP,
reported as unsupported, so the state stays off; otherwise it records the state.
A build with LPS enters low power only as a station associated with an AP:
PS_RDY_CHECK (core/rtw_pwrctrl.c) refuses an AP, mesh, ad hoc or monitor
interface and a power save turned off, and the LPS entry checks WIFI_ASOC_STATE.

The vif is refused as invalid_argument (no op gives it power save, as iface.set_type
refuses it); the adapter's own interface in monitor mode as wrong_state, which
iface.set_type fixes. Both before anything is sent.
"""
import errno

from .errors import Rtl8814auError
from .ops import Result, allow_clause, op
from .transport import TransportError

PREFIX = 'NL80211_PS_'
FIX = 'iface.set_type'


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


def not_a_station(m, ifname, why):
    """wrong_state for the adapter's own interface in monitor mode, with the op that makes it a station."""
    return Rtl8814auError('wrong_state', '%s is a monitor interface, and %s; nothing was sent' % (ifname, why),
                          hint='make it a station interface first with %s {"ifname": "%s", "iftype": "station"}%s'
                          % (FIX, ifname, allow_clause(m, FIX)))


@op('iface.set_power_save')
def iface_set_power_save(ctx, ifname, enabled):
    m = ctx.manifest
    live = ctx.live
    i = live.iface(ifname)
    if live.role(ifname) == 'vif':
        own = own_interface(live, i)
        raise Rtl8814auError('invalid_argument', '%s is the adapter\'s monitor vif, which has no power save (the '
                             'driver refuses it); nothing was sent' % ifname,
                             hint='power save is the adapter\'s own interface\'s: {"ifname": "%s", "enabled": %s}'
                             % (own, 'true' if enabled else 'false'))
    now = live.refresh_iface(ifname) or i
    if now['iftype'] == 'monitor':
        raise not_a_station(m, ifname, 'power save is a station\'s toward its AP')
    before = power_save(ctx, i)
    result = {'ifname': ifname, 'enabled': enabled}
    if before is enabled:
        # cfg80211 answers 0 without calling the driver when the state is the one it keeps (nl80211_set_power_save)
        return Result(result, changed=False, previous={'enabled': before})
    warnings = []
    if now['iftype'] != 'station':
        warnings.append('%s is a %s interface: the driver records power save and enters it only while the interface '
                        'is a station linked to an AP' % (ifname, now['iftype']))
    state = m.value('nl80211_ps_state', PREFIX + ('ENABLED' if enabled else 'DISABLED'))
    try:
        ctx.nl80211('NL80211_CMD_SET_POWER_SAVE', {'NL80211_ATTR_IFINDEX': i['ifindex'],
                                                   'NL80211_ATTR_PS_STATE': state})
    except TransportError as e:
        if enabled and e.errno == errno.EOPNOTSUPP:
            # cfg80211_rtw_set_power_mgmt: a build without LPS refuses "on" before it stores it, so cfg80211 keeps
            # the state it had
            raise Rtl8814auError('unsupported', 'this build of the driver has no power save (no LPS: it is built '
                                 'with CONFIG_POWER_SAVING = n) and refused power save on; nothing changed',
                                 errno=e.errno, extack=e.extack,
                                 hint='iface.info {"ifname": "%s"} shows the state in force; a build with '
                                 'CONFIG_POWER_SAVING = y takes it' % ifname)
        raise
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

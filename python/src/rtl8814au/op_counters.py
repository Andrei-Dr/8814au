# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""counters.read: ethtool -S of the adapter, labeled from api/counters.json, with the epoch they count from."""
import errno

from .errors import Rtl8814auError
from .ops import op
from .transport import TransportError

LABELS = ('kind', 'scope', 'unit', 'domain')


def _stats(ctx, i):
    """(interface read, names, values): IFACE itself, or for a monitor vif (no ethtool ops of its own) the
    adapter interface on the same wiphy that has them."""
    live = ctx.live
    same = sorted((x for x in live.ifaces().values() if x['wiphy'] == i['wiphy']),
                  key=lambda x: (x['ifname'] != i['ifname'], x['ifindex']))
    for x in same:
        try:
            names, values = ctx.transport.ethtool_stats(x['ifname'])
        except TransportError as e:
            if e.errno == errno.EOPNOTSUPP and e.code is None:
                continue  # this interface has no ethtool statistics (a vif): try the next
            raise
        return x, names, values
    raise Rtl8814auError('not_found', 'no interface of %s\'s adapter answers ethtool -S' % i['ifname'])


def _int(text):
    try:
        return int((text or '').strip())
    except ValueError:
        return None


@op('counters.read')
def counters_read(ctx, ifname, names=None, domain=None):
    live = ctx.live
    i = live.iface(ifname)
    facts = dict((c['name'], c) for c in ctx.manifest.counters['counters'])
    if domain is not None and not any(c.get('domain') for c in facts.values()):
        raise Rtl8814auError('unavailable', 'counters carry no domain yet: the manifest has no stat table with '
                             'kind, scope, unit and domain', hint='read them without domain and group by name')
    domains = sorted(set(c['domain'] for c in facts.values() if c.get('domain')))
    if domain is not None and domain not in domains:
        raise Rtl8814auError('invalid_argument', 'no counter of this driver is labeled with domain %s' % domain,
                             hint='its domains (api/counters.json): %s' % ', '.join(domains))
    src, have, values = _stats(ctx, i)
    if names is not None:
        missing = sorted(set(names) - set(have))
        if missing:
            raise Rtl8814auError('not_found', 'the module has no counter %s' % ', '.join(missing),
                                 hint='counters.read with no names lists every counter it has')
    labeled = live.match() not in ('absent', 'other_major')
    if live.match() == 'other_major':
        ctx.warnings.append('the module was built from API %s, another MAJOR than this SDK\'s %s: its counters come '
                            'unlabeled' % (live.module()['rtw_api'], ctx.manifest.rtw_api))
    out = []
    for n, v in zip(have, values):
        if names is not None and n not in names:
            continue
        entry = {'name': n, 'value': v}
        c = facts.get(n) if labeled else None
        if c is not None:
            entry.update((k, c.get(k)) for k in LABELS)
        elif labeled:
            ctx.warnings.append('%s is not in the manifest: the module has a counter this SDK does not know' % n)
        if domain is not None and entry.get('domain') != domain:
            continue
        out.append(entry)
    phy = live.wiphys().get(i['wiphy'], {}).get('NL80211_ATTR_WIPHY_NAME')
    boot = ctx.transport.read('/proc/sys/kernel/random/boot_id')
    epoch = {'boot_id': boot.strip() if boot else None, 'ifindex': src['ifindex'],
             'srcversion': live.module()['srcversion'], 'rtw_api': live.module()['rtw_api'],
             'usb_devnum': _int(ctx.transport.read('/sys/class/ieee80211/%s/device/../devnum' % phy)) if phy else None}
    return {'read_from': src['ifname'], 'labeled': labeled, 'counters': out, 'epoch': epoch}

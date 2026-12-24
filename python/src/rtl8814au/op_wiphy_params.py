# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""adapter.wiphy_params and adapter.set_wiphy_params: the wiphy parameters of `iw phy PHY info` and `iw phy PHY set
retry | rts | frag | coverage`, the values in force read back.

nl80211 carries them as NL80211_CMD_SET_WIPHY by the wiphy's index; the split
wiphy dump reports them back. Since rtw_api 1.5 this driver programs what it
takes (cfg80211_rtw_set_wiphy_params, os_dep/linux/ioctl_cfg80211.c) and
publishes what it programs, so the dump is the value in force. A threshold of
(u32)-1 is off. The driver's own ranges are its answer, never a bound copied
here: EINVAL past them, EOPNOTSUPP for what it does not do.
"""
import errno

from .errors import Rtl8814auError
from .ops import Result, op
from .transport import TransportError

OFF = 0xffffffff  # nl80211: a threshold of (u32)-1 is off
FIELDS = (('retry_short', 'NL80211_ATTR_WIPHY_RETRY_SHORT'), ('retry_long', 'NL80211_ATTR_WIPHY_RETRY_LONG'),
          ('rts_threshold', 'NL80211_ATTR_WIPHY_RTS_THRESHOLD'), ('frag_threshold', 'NL80211_ATTR_WIPHY_FRAG_THRESHOLD'),
          ('coverage_class', 'NL80211_ATTR_WIPHY_COVERAGE_CLASS'))
THRESHOLDS = ('rts_threshold', 'frag_threshold')
# what EOPNOTSUPP from SET_WIPHY can mean for each parameter (cfg80211_rtw_set_wiphy_params refuses these whole)
NOT_DONE = {'coverage_class': 'coverage_class: the driver sets no coverage class (no ACK timeout for a distance)',
            'frag_threshold': 'frag_threshold: the driver fragments only at its maximum or not at all (off)'}


def view(live, idx):
    """The wiphy parameters of wiphy IDX as the split dump reports them now: derived (off as null) and raw."""
    w = live.wiphys()[idx]
    raw = dict((k, w.get(a)) for k, a in FIELDS)
    out = {'wiphy': idx, 'phy': w.get('NL80211_ATTR_WIPHY_NAME')}
    out.update((k, None if k in THRESHOLDS and v == OFF else v) for k, v in raw.items())
    out['raw'] = raw
    out['standing'] = 'reported'
    return out


def _values(v):
    return dict((k, v[k]) for k, _ in FIELDS)


@op('adapter.wiphy_params')
def adapter_wiphy_params(ctx, adapter):
    return view(ctx.live, ctx.live.adapter(adapter))


@op('adapter.set_wiphy_params')
def adapter_set_wiphy_params(ctx, adapter, retry_short=None, retry_long=None, rts_threshold=None, frag_threshold=None,
                             coverage_class=None):
    live = ctx.live
    asked = {'retry_short': retry_short, 'retry_long': retry_long, 'rts_threshold': rts_threshold,
             'frag_threshold': frag_threshold, 'coverage_class': coverage_class}
    asked = dict((k, v) for k, v in asked.items() if v is not None)
    idx = live.adapter(adapter)
    if not asked:
        raise Rtl8814auError('invalid_argument', 'no parameter to set; nothing was sent',
                             hint='give one or more of retry_short, retry_long, rts_threshold, frag_threshold, '
                                  'coverage_class; adapter.wiphy_params reads them')
    before = view(live, idx)
    attrs = {'NL80211_ATTR_WIPHY': idx}
    for k, a in FIELDS:
        if k in asked:
            attrs[a] = OFF if asked[k] == 'off' else asked[k]
    try:
        ctx.nl80211('NL80211_CMD_SET_WIPHY', attrs)
    except TransportError as e:
        if e.errno != errno.EOPNOTSUPP:
            raise
        why = [NOT_DONE[k] for k in ('coverage_class', 'frag_threshold') if k in asked]
        raise Rtl8814auError('unsupported', 'the driver refused the request whole (EOPNOTSUPP), nothing changed: %s'
                             % ('; '.join(why) or 'a parameter it does not set'), errno=e.errno, extack=e.extack,
                             hint='adapter.wiphy_params reads what is in force; the catalog entry names what the '
                                  'driver takes')
    previous = _values(before)
    if ctx.dry_run:
        return Result(dict(before), changed=None, previous=previous)
    live.forget_wiphys()
    try:
        after = view(live, idx)
    except (Rtl8814auError, TransportError) as e:
        # the request is in force: never lose `previous` to an error envelope
        return Result(dict(before), changed=None, previous=previous,
                      warnings=['the values in force could not be read back after the request (%s); '
                                'adapter.wiphy_params shows them' % e.message])
    return Result(after, changed=_values(after) != previous, previous=previous)

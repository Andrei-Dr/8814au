# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""iface.set_txpower: the TX power request of `iw dev IF set txpower`, and the power in force read back.

nl80211 carries the request as NL80211_CMD_SET_WIPHY with a setting
(automatic, limited, fixed) and, for the last two, a level in mBm. cfg80211
hands the driver the interface only when the wiphy has
NL80211_FEATURE_VIF_TXPOWER; without it the power is the adapter's. The
driver reports back the power in force (GET_INTERFACE's TX power level),
never the request, so the result reads that back and says how it differs
from what was asked.
"""
from .errors import Rtl8814auError
from .ops import Result, op
from .transport import TransportError

# the mode is the uAPI's own word (TxPowerMode is x-uapi-enum nl80211_tx_power_setting)
PREFIX = 'NL80211_TX_POWER_'


def _power(live, ifname):
    """The power in force on IFNAME's adapter as the kernel reports it now (mBm), or None."""
    now = live.refresh_iface(ifname)
    return now['attrs'].get('NL80211_ATTR_WIPHY_TX_POWER_LEVEL') if now else None


def channel_max(live, i):
    """(MHz, max_tx_power_mbm) of the channel interface I is on, as the kernel has it now (Live.channels), or
    (None, None) when it is on none."""
    f = i['attrs'].get('NL80211_ATTR_WIPHY_FREQ')
    for b in live.channels(i['wiphy']).values():
        if f in b['freqs']:
            return f, b['freqs'][f]['max_tx_power_mbm']
    return None, None


def _scope(m, live, wiphy):
    feats = live.wiphys().get(wiphy, {}).get('NL80211_ATTR_FEATURE_FLAGS') or 0
    return 'interface' if feats & m.value('nl80211_feature_flags', 'NL80211_FEATURE_VIF_TXPOWER') else 'adapter'


@op('iface.set_txpower')
def iface_set_txpower(ctx, ifname, mode, mbm=None):
    m = ctx.manifest
    live = ctx.live
    if mode == 'automatic' and mbm is not None:
        raise Rtl8814auError('invalid_argument', 'automatic takes no power (mbm); nothing was sent',
                             hint='drop mbm, or use limited or fixed with it')
    i = live.iface(ifname)
    freq, top = channel_max(live, i)
    if mode != 'automatic' and mbm is None:
        if top is not None:
            here = ('%s is on %d MHz, whose maximum is %d mBm: {"ifname": "%s", "mode": "%s", "mbm": %d} asks for it'
                    % (ifname, freq, top, ifname, mode, top))
        elif freq is not None:
            here = ('%s is on %d MHz, whose maximum the kernel does not report; reg.get shows each channel\'s '
                    'max_tx_power_mbm' % (ifname, freq))
        else:
            here = '%s is on no channel now; reg.get shows each channel\'s max_tx_power_mbm' % ifname
        raise Rtl8814auError('invalid_argument', '%s needs a power: mbm (1/100 dBm); nothing was sent' % mode,
                             hint=here)
    if mbm is not None and top is not None and mbm > top:
        # asked for anyway (the caller may override; the driver bounds it): said, never refused
        ctx.warnings.append('%d mBm is above the maximum of the channel %s is on (%d MHz: %d mBm, as reg.get shows '
                            'each channel\'s max_tx_power_mbm); the driver bounds a request by its own regulatory '
                            'limit, and tx_power_mbm is what it took' % (mbm, ifname, freq, top))
    scope = _scope(m, live, i['wiphy'])
    if scope == 'adapter':
        names = [x['ifname'] for x in sorted(live.ifaces().values(), key=lambda x: x['ifindex'])
                 if x['wiphy'] == i['wiphy']]
    else:
        names = [ifname]
    before = _power(live, ifname)
    attrs = {'NL80211_ATTR_IFINDEX': i['ifindex'],
             'NL80211_ATTR_WIPHY_TX_POWER_SETTING': m.value('nl80211_tx_power_setting', PREFIX + mode.upper())}
    if mbm is not None:
        attrs['NL80211_ATTR_WIPHY_TX_POWER_LEVEL'] = mbm
    ctx.nl80211('NL80211_CMD_SET_WIPHY', attrs)
    result = {'ifname': ifname, 'mode': mode, 'mbm': mbm, 'scope': scope, 'interfaces': names,
              'tx_power_mbm': None, 'channel_max_mbm': top}
    if ctx.dry_run:
        # whether the power in force would move is known only after the request: changed stays null
        return Result(result, changed=None, previous={'tx_power_mbm': before})
    try:
        after = _power(live, ifname)
    except (Rtl8814auError, TransportError) as e:
        # the request is in force: never lose `previous` to an error envelope
        return Result(result, changed=None, previous={'tx_power_mbm': before},
                      warnings=['the power in force could not be read back after the request (%s); iface.info '
                                'shows it' % e.message])
    result['tx_power_mbm'] = after
    warnings = []
    if after is None:
        warnings.append('the driver reports no power in force (the chip is not up, or it knows no base power), so '
                        'whether the request took effect cannot be read back; iface.info shows it once it does')
    elif mode == 'fixed' and after != mbm:
        warnings.append('the power in force is %d mBm, not the %d mBm asked: the driver bounds a request by the '
                        'regulatory limit and the chip\'s index range, sets it in its own power steps and reports the '
                        'power in force, not the request' % (after, mbm))
    elif mode == 'limited' and after > mbm:
        warnings.append('the power in force is %d mBm, above the %d mBm limit asked' % (after, mbm))
    if after is None or after == before:
        changed = None
        if after is not None:
            warnings.append('the power in force did not move (%d mBm): the driver reports the power in force, not '
                            'the request, so whether the request itself changed cannot be read back' % after)
    else:
        changed = True
    return Result(result, changed=changed, previous={'tx_power_mbm': before}, warnings=warnings)

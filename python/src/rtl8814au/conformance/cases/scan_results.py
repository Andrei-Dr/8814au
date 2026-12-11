# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""scan.results: each entry's elements add up to its information elements byte for byte, an entry is fresh
exactly when it was seen within max_age_ms, an unset value is null, and a read sends nothing."""
from ..kernel import other_phys, net_iface

OP = 'scan.results'


def _entries(ctx):
    ifname = ctx.need_iface()
    r = ctx.result(OP, {'ifname': ifname})
    ctx.only_when(r['bsses'], '%s has no scan results (scan with it first)' % ifname)
    return ifname, r['bsses']


def case_elements_rebuild_the_information_elements(ctx):
    _, bsses = _entries(ctx)
    bad = []
    for b in bsses:
        if b['ies'] is None:
            ctx.expect(b['elements'] is None, '%s: elements without ies' % b['bssid'])
            continue
        raw = ''.join('%02x' % e['id'] + ('%02x' % e['declared_len'] if e['declared_len'] is not None else '')
                      + e['hex'] for e in b['elements'])
        if raw != b['ies'] or any(e['len'] * 2 != len(e['hex']) for e in b['elements']):
            bad.append(b['bssid'])
    ctx.expect(not bad, 'elements do not rebuild ies: %s' % bad)


def case_fresh_follows_max_age(ctx):
    ifname, _ = _entries(ctx)
    r = ctx.result(OP, {'ifname': ifname, 'max_age_ms': 0})
    wrong = [b['bssid'] for b in r['bsses']
             if b['seen_ms_ago'] is not None and b['fresh'] != (b['seen_ms_ago'] <= 0)]
    ctx.expect(r['max_age_ms'] == 0 and not wrong, 'fresh disagrees with seen_ms_ago at max_age_ms 0: %s' % wrong)


def case_an_entry_has_a_bssid_and_a_frequency(ctx):
    _, bsses = _entries(ctx)
    bad = [b['bssid'] for b in bsses if b['bssid'] is None or not b['freq_mhz']]
    ctx.expect(not bad, 'entries without a BSSID or frequency: %s' % bad)


def case_missing_interface(ctx):
    ctx.error(OP, {'ifname': 'nosuchif99'}, 'not_found')


def case_other_driver_interface(ctx):
    others = set(other_phys(ctx))
    names = [n for n in ctx.listdir('sys/class/net') if (net_iface(ctx, n) or {}).get('phy') in others]
    ctx.only_when(names, 'no interface of another driver on this machine')
    ctx.error(OP, {'ifname': names[0]}, 'not_our_driver')

# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""counters.read: ethtool -S of the adapter, labeled from api/counters.json, with the epoch they count from."""
import errno

import fake
from rtl8814au import _schema, ops
from rtl8814au.transport import TransportError
from rtl8814au.manifest import load

M = load()


def call(op, args=None, w=None, **kw):
    t = fake.FakeTransport(w)
    return ops.Caller(M, ops.REGISTRY, t).call(op, args or {}, **kw)


def valid(env):
    assert env['ok'] is True, env
    assert _schema.validate(env['result'], M.methods[env['op']]['result']['schema'], M.schemas) == []
    return env['result']


def test_counters_in_ethtool_order_labeled():
    env = call('counters.read', {'ifname': 'wlan0'})
    r = valid(env)
    assert r['read_from'] == 'wlan0' and r['labeled'] is True
    # each labeled as this tree's stat table (api/counters.json) labels it
    facts = dict((c['name'], c) for c in M.counters['counters'])
    assert r['counters'] == [dict(dict((k, facts[n].get(k)) for k in ('kind', 'scope', 'unit', 'domain')),
                                  name=n, value=v)
                             for n, v in (('rx_drop_agg_chain', 1), ('rx_skip_crc_err', 2), ('tx_acked', 3))]
    assert r['epoch'] == {'boot_id': '00000000-0000-4000-8000-000000000000', 'ifindex': fake.IFINDEX,
                          'srcversion': '0123456789ABCDEF0123456', 'rtw_api': M.rtw_api, 'usb_devnum': 3}
    assert env['warnings'] == []


def test_a_monitor_vif_reads_its_adapters_interface():
    r = valid(call('counters.read', {'ifname': 'mon0'}, w=fake.world(with_vif=True)))
    assert r['read_from'] == 'wlan0' and r['epoch']['ifindex'] == fake.IFINDEX


def test_names_select_and_an_unknown_name_is_not_found():
    r = valid(call('counters.read', {'ifname': 'wlan0', 'names': ['tx_acked']}))
    assert [c['name'] for c in r['counters']] == ['tx_acked']
    env = call('counters.read', {'ifname': 'wlan0', 'names': ['tx_acked', 'rx_nope']})
    assert env['error']['code'] == 'not_found' and 'rx_nope' in env['error']['message']


def test_domain_needs_the_stat_table(monkeypatch):
    # a manifest whose counters carry no labels (no stat table), whatever this tree's api/counters.json has
    bare = {'counters': [dict((k, v) for k, v in c.items() if k not in ('kind', 'scope', 'unit', 'domain'))
                         for c in M.counters['counters']]}
    monkeypatch.setattr(M, 'counters', bare)
    env = call('counters.read', {'ifname': 'wlan0', 'domain': 'air'})
    assert env['error']['code'] == 'unavailable' and 'domain' in env['error']['message']


def test_a_counter_the_manifest_does_not_know_is_unlabeled_with_a_warning():
    w = fake.world()
    w['ethtool']['names'].append('rx_new_thing')
    w['ethtool']['values'].append(7)
    env = call('counters.read', {'ifname': 'wlan0'}, w=w)
    r = valid(env)
    assert r['counters'][-1] == {'name': 'rx_new_thing', 'value': 7}
    assert any('rx_new_thing' in x for x in env['warnings'])


def test_a_module_without_rtw_api_gives_unlabeled_counters():
    r = valid(call('counters.read', {'ifname': 'wlan0'}, w=fake.world(rtw_api=None)))
    assert r['labeled'] is False and all(set(c) == {'name', 'value'} for c in r['counters'])


def test_errors():
    assert call('counters.read', {'ifname': 'wlan7'})['error']['code'] == 'not_found'
    assert call('counters.read', {'ifname': 'wlan9'})['error']['code'] == 'not_our_driver'


def test_a_domain_the_stat_table_does_not_label_is_refused(monkeypatch):
    # the domains come from the driver's stat table (api/counters.json), never from the catalog
    labeled = {'counters': [dict(c, kind='counter', scope='interface', unit='frames', domain='air')
                            for c in M.counters['counters']]}
    monkeypatch.setattr(M, 'counters', labeled)
    env = call('counters.read', {'ifname': 'wlan0', 'domain': 'space'})
    assert env['error']['code'] == 'invalid_argument' and 'air' in env['error']['hint']
    assert call('counters.read', {'ifname': 'wlan0', 'domain': 'air'})['ok'] is True


def test_no_interface_answering_ethtool_is_not_found():
    class NoStats(fake.FakeTransport):
        def ethtool_stats(self, ifname):
            raise TransportError(errno.EOPNOTSUPP, '%s has no ethtool statistics' % ifname)

    env = ops.Caller(M, ops.REGISTRY, NoStats(fake.world())).call('counters.read', {'ifname': 'wlan0'})
    assert env['error']['code'] == 'not_found' and 'ethtool' in env['error']['message'], env['error']


def test_the_description_maps_the_rx_error_classes_to_counters_the_driver_has_in_the_domain_it_states():
    # the RX error audit: every counter the paragraph names is a row of api/counters.json, in the domain it says
    import re
    text = M.methods['counters.read']['description']
    assert all(cls in text for cls in ('fcs_error', 'truncated', 'length_mismatch', 'usb_dropped'))
    by = dict((c['name'], c) for c in M.counters['counters'])
    named = set(re.findall(r'\brx_[a-z0-9_]+\b', text))
    assert named == {'rx_skip_crc_err', 'rx_drop_runt', 'rx_drop_hdr_short', 'rx_drop_mgmt_short',
                     'rx_drop_data_short', 'rx_drop_desc_len', 'rx_drop_agg_chain', 'rx_urb_bad_len',
                     'rx_urb_skbq_drop'}
    stated = {}
    for names, domain in re.findall(r'((?:rx_[a-z0-9_]+(?:, | and )?)+) \((air|usb|host)\)', text):
        stated.update((n, domain) for n in re.findall(r'rx_[a-z0-9_]+', names))
    assert set(stated) == named
    assert [(n, d) for n, d in sorted(stated.items()) if by[n]['domain'] != d] == []
    assert 'usb' in set(c['domain'] for c in M.counters['counters'])     # "every counter of the domain usb" has some


def test_the_limitations_say_the_phy_crc32_counters_are_not_exposed():
    import os
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
    path = os.path.join(root, 'docs', 'limitations.md')
    if not os.path.isfile(path):
        import pytest
        pytest.skip('an sdist carries the SDK, not the driver docs')
    with open(path, encoding='utf-8') as f:
        text = ' '.join(f.read().split())
    assert 'CRC32 error counters' in text and 'does not expose them' in text

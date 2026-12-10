# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""monitor.profile: what this build declares about monitor mode."""
import fake

from rtl8814au import _capture, _schema, ops
from rtl8814au.manifest import load

M = load()


def caller(w=None):
    t = fake.FakeTransport(w)
    return ops.Caller(M, ops.REGISTRY, t), t


def valid(env):
    assert env['ok'] is True, env
    assert _schema.validate(env['result'], M.methods[env['op']]['result']['schema'], M.schemas) == []
    return env['result']


def monitor_world(**kw):
    w = fake.world(**kw)
    w['ifaces']['wlan0']['iftype'] = 6
    return w


def test_profile_of_this_build():
    c, _ = caller(fake.with_live_gauges(monitor_world()))
    r = valid(c.call('monitor.profile', {'ifname': 'wlan0'}))
    # one key per nl80211 monitor flag (the vendored names): honored as this tree's manifest reads it
    # (api/nl80211.json monitor_flags_read), accepted and ignored otherwise; active needs the wiphy's feature bit
    read = M.nl80211['monitor_flags_read']
    flags = dict((f, 'honored' if f.upper() in read else 'accepted_ignored')
                 for f in ('fcsfail', 'plcpfail', 'control', 'other_bss', 'cook_frames'))
    assert r['flags'] == dict(flags, active='refused')
    assert r['active'] == {'fcsfail_if': False, 'fcsfail_vif': False}
    rx = r['radiotap_rx']
    assert set(rx['always']) >= {'it_len', 'flags', 'fcs_ok', 'freq', 'band', 'modulation', 'rx_flags'}
    cond = dict((x['field'], x['condition']) for x in rx['conditional'])
    assert set(cond) >= {'rate_kbps', 'signal_dbm', 'mcs', 'vht', 'ampdu_ref', 'chains', 'antenna'}
    assert set(rx['always']) | set(cond) | set(rx['never']) == set(M.catalog['x-rtap'])
    assert r['radiotap_tx'] == {'fields': M.radiotap['tx']['fields']}
    assert (r['tx_status'], r['tsft']) == ('absent', 'absent')
    assert r['capture_engine'] == _capture.engine_info()


def test_profile_of_a_build_that_reads_no_flag_accepts_and_ignores_them(monkeypatch):
    monkeypatch.setattr(M, 'nl80211', dict(M.nl80211, monitor_flags_read=[]))
    c, _ = caller(monitor_world())
    r = valid(c.call('monitor.profile', {'ifname': 'wlan0'}))
    assert r['flags'] == {'fcsfail': 'accepted_ignored', 'plcpfail': 'accepted_ignored',
                          'control': 'accepted_ignored', 'other_bss': 'accepted_ignored',
                          'cook_frames': 'accepted_ignored', 'active': 'refused'}


def test_profile_honors_fcsfail_when_the_manifest_reads_it(monkeypatch):
    monkeypatch.setattr(M, 'nl80211', dict(M.nl80211, monitor_flags_read=['FCSFAIL']))
    c, _ = caller(monitor_world())
    r = valid(c.call('monitor.profile', {'ifname': 'wlan0'}))
    assert r['flags']['fcsfail'] == 'honored' and r['active'] == {'fcsfail_if': 'unknown', 'fcsfail_vif': 'unknown'}


def test_profile_of_a_module_without_rtw_api_is_unknown():
    c, _ = caller(monitor_world(rtw_api=None))
    r = valid(c.call('monitor.profile', {'ifname': 'wlan0'}))
    assert r['flags']['fcsfail'] == 'unknown' and r['flags']['active'] == 'refused'



def test_active_on_a_wiphy_that_offers_it_is_unknown_without_this_sdk_s_manifest():
    # the feature bit is the wiphy's own (cfg80211 refuses ACTIVE without it, whatever the module); whether the
    # driver reads the flag is in a manifest, so a module this SDK's manifest does not describe reads unknown
    active = M.value('nl80211_feature_flags', 'NL80211_FEATURE_ACTIVE_MONITOR')
    for api in (None, '2.0+000000000000'):
        w = fake.edit_wiphy(monitor_world(rtw_api=api), features=active)
        r = valid(caller(w)[0].call('monitor.profile', {'ifname': 'wlan0'}))
        assert r['flags']['active'] == 'unknown', (api, r['flags'])
    w = fake.edit_wiphy(monitor_world(), features=active)
    assert valid(caller(w)[0].call('monitor.profile', {'ifname': 'wlan0'}))['flags']['active'] == 'accepted_ignored'


def test_a_module_of_another_api_major_is_described_as_unknown():
    c, _ = caller(monitor_world(rtw_api='2.0+000000000000'))
    r = valid(c.call('monitor.profile', {'ifname': 'wlan0'}))
    assert all(v == 'unknown' for k, v in r['flags'].items() if k != 'active'), r['flags']
    env = c.call('counters.read', {'ifname': 'wlan0'})
    assert env['result']['labeled'] is False and any('MAJOR' in w for w in env['warnings'])
    env = c.call('params.read', {})
    assert env['result']['labeled'] is False and any('MAJOR' in w for w in env['warnings'])


def test_a_module_this_sdk_s_manifest_does_not_describe_has_unknown_radiotap_tx_status_and_tsft():
    # this SDK's api/radiotap.json describes a module of its own MAJOR only: never another build's fields as facts
    for api in (None, '2.0+000000000000', '0.0+000000000000'):
        c, _ = caller(monitor_world(rtw_api=api))
        env = c.call('monitor.profile', {'ifname': 'wlan0'})
        r = valid(env)
        assert (r['radiotap_rx'], r['radiotap_tx'], r['tx_status'], r['tsft']) == (None, None, 'unknown', 'unknown'), api
        assert any('radiotap' in w and 'unknown' in w for w in env['warnings']), (api, env['warnings'])
    # a module of this SDK's MAJOR keeps the description, with no such warning
    env = caller(monitor_world(rtw_api='1.7+000000000000'))[0].call('monitor.profile', {'ifname': 'wlan0'})
    assert valid(env)['radiotap_rx'] is not None and not any('radiotap' in w for w in env['warnings'])


def test_tsft_follows_the_radiotap_facts(monkeypatch):
    # tsft is present exactly when the driver's builder writes the TSFT field (api/radiotap.json)
    c, _ = caller(monitor_world())
    assert valid(c.call('monitor.profile', {'ifname': 'wlan0'}))['tsft'] == 'absent'
    rt = dict(M.radiotap, rx=dict(M.radiotap['rx'], fields=M.radiotap['rx']['fields'] + [
        {'field': 'tsft', 'word': 'common', 'when': 'always'}]))
    monkeypatch.setattr(M, 'radiotap', rt)
    assert c.call('monitor.profile', {'ifname': 'wlan0'})['result']['tsft'] == 'present'


def test_tx_status_follows_the_radiotap_facts(monkeypatch):
    # tx_status is present exactly when the driver reports a frame's TX status (api/radiotap.json tx.status_reports)
    c, _ = caller(monitor_world())
    assert valid(c.call('monitor.profile', {'ifname': 'wlan0'}))['tx_status'] == 'absent'
    rt = dict(M.radiotap, tx=dict(M.radiotap['tx'], status_reports=[{'file': 'hal/x.c', 'guard': []}]))
    monkeypatch.setattr(M, 'radiotap', rt)
    assert c.call('monitor.profile', {'ifname': 'wlan0'})['result']['tx_status'] == 'present'

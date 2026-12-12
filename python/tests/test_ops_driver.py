# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""driver.identity: which module is loaded, which manifest it was built from, its adapters, the capture engine."""
import errno

import fake
from rtl8814au import _capture, _schema, ops
from rtl8814au.manifest import load
from rtl8814au.transport import TransportError

M = load()


def call(op, args=None, w=None, **kw):
    t = fake.FakeTransport(w)
    return ops.Caller(M, ops.REGISTRY, t).call(op, args or {}, **kw)


def valid(env):
    assert env['ok'] is True, env
    assert _schema.validate(env['result'], M.methods[env['op']]['result']['schema'], M.schemas) == []
    return env['result']


def test_identity_of_the_module_of_this_tree():
    r = valid(call('driver.identity'))
    assert r['module'] == {'loaded': True, 'version': 'v5.8.5.1_35583.20191029',
                           'srcversion': '0123456789ABCDEF0123456', 'rtw_api': M.rtw_api}
    assert r['kernel'] == '6.1.21+' and r['match'] == 'exact'
    assert r['adapters'] == [{'phy': fake.PHY, 'wiphy': fake.WIPHY,
                              'usb': {'id_vendor': '0bda', 'id_product': '8813', 'bcd_device': '0000',
                                      'speed_mbps': 5000, 'busnum': 2, 'devnum': 3},
                              'firmware': None, 'chip_cut': None}]
    assert r['capture_engine'] == _capture.engine_info()


def test_identity_without_the_module():
    w = fake.world()
    w['files'] = {k: v for k, v in w['files'].items() if not k.startswith(fake.SYS_MODULE)}
    del w['wiphys'][fake.WIPHY]
    w['ifaces'] = {k: v for k, v in w['ifaces'].items() if v['wiphy'] != fake.WIPHY}
    r = valid(call('driver.identity', w=w))
    assert r['module'] == {'loaded': False, 'version': None, 'srcversion': None, 'rtw_api': None}
    assert r['match'] == 'not_loaded' and r['adapters'] == []


def test_the_module_is_the_one_the_manifest_names(monkeypatch):
    # the module's name is a fact of the build (api/params.json module), not of the SDK: a manifest that names
    # another module finds neither this one's files nor its wiphy
    monkeypatch.setattr(M, 'params', dict(M.params, module={'name': '8814au_other', 'override': None}))
    r = valid(call('driver.identity', w=fake.world()))
    assert r['module']['loaded'] is False and r['match'] == 'not_loaded' and r['adapters'] == []
    env = call('iface.info', {'ifname': 'wlan0'}, w=fake.world())
    assert env['error']['code'] == 'not_our_driver' and '8814au_other' in env['error']['message']
    env = call('params.read', w=fake.world())
    assert env['error']['code'] == 'not_found' and '/sys/module/8814au_other/parameters' in env['error']['message']


def test_the_placeholder_id_is_no_id():
    # a driver tree's include/rtw_api_id.h before gen.py writes it says 0.0+000000000000: no manifest, not a MAJOR 0
    r = valid(call('driver.identity', w=fake.world(rtw_api='0.0+000000000000')))
    assert r['match'] == 'absent'


def test_identity_of_a_module_without_rtw_api():
    r = valid(call('driver.identity', w=fake.world(rtw_api=None)))
    assert r['match'] == 'absent' and r['module']['rtw_api'] is None and len(r['adapters']) == 1


def test_usb_facts_that_are_missing_are_null():
    w = fake.world()
    w['files'] = {k: v for k, v in w['files'].items() if '/device/../' not in k}
    r = valid(call('driver.identity', w=w))
    assert r['adapters'][0]['usb'] is None


def running(text='33.1', **kw):
    """The world with a driver that reports the firmware TEXT (ethtool's driver information)."""
    w = fake.world(**kw)
    w['drvinfo'] = {'fw_version': text}
    return w


def firmware(w, transport=fake.FakeTransport):
    t = transport(w)
    return valid(ops.Caller(M, ops.REGISTRY, t).call('driver.identity', {}))['adapters'][0]['firmware'], t


def test_identity_shows_the_firmware_the_chip_runs():
    r = valid(call('driver.identity', w=running()))
    assert r['adapters'][0]['firmware'] == '33.1' and r['adapters'][0]['chip_cut'] is None


def test_identity_without_a_firmware_reported_is_null():
    # the driver leaves fw_version empty while the chip runs none (the adapter is down), and a module built
    # before it reported the firmware always does (the recorded one)
    assert firmware(fake.world())[0] is None


def test_identity_asks_the_next_interface_when_one_answers_no_ethtool():
    w = running(with_vif=True)
    w['ifaces']['mon0']['ifindex'] = 1  # the monitor vif (it answers no ethtool) is asked first
    fw, t = firmware(w)
    assert fw == '33.1'
    assert [c for c in t.calls if c[0] == 'ethtool'] == [('ethtool', 'mon0'), ('ethtool', 'wlan0')]


def test_identity_firmware_is_null_when_no_interface_of_the_adapter_answers_ethtool():
    w = running()
    w['ifaces']['wlan0']['vif'] = True
    assert firmware(w)[0] is None


def test_identity_firmware_is_null_when_the_interface_went_away():
    class Gone(fake.FakeTransport):
        def ethtool_drvinfo(self, ifname):
            raise TransportError(errno.ENODEV, 'No such device')
    assert firmware(running(), Gone)[0] is None


def test_identity_reports_another_ethtool_error():
    class Broken(fake.FakeTransport):
        def ethtool_drvinfo(self, ifname):
            raise TransportError(errno.EIO, 'Input/output error')
    env = ops.Caller(M, ops.REGISTRY, Broken(running())).call('driver.identity', {})
    assert env['ok'] is False and env['error']['code'] == 'kernel', env


def test_identity_asks_only_the_interfaces_of_its_own_adapters():
    _, t = firmware(running())
    assert [c for c in t.calls if c[0] == 'ethtool'] == [('ethtool', 'wlan0')]  # not wlan9, another driver's

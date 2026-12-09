# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The recorded kernel answers: the SDK's own requests are the recorded ones, and the replies decode through the
SDK's codec into what the ops read."""
import errno
import os

import pytest

import recorded
from rtl8814au.manifest import load
from rtl8814au.transport import TransportError

M = load()


@pytest.fixture(scope='module')
def rec():
    return recorded.Recordings(M)


def test_the_recordings_are_there(rec):
    assert sorted(rec.names) == ['error_get_interface_enodev', 'error_get_wiphy_enodev', 'get_interface',
                                 'get_interface_ifindex', 'get_protocol_features', 'get_wiphy', 'get_wiphy_split',
                                 'refuse_new_interface_second_vif', 'refuse_set_channel_160',
                                 'refuse_set_channel_no_channel', 'refuse_set_channel_station',
                                 'refuse_set_channel_unprivileged', 'refuse_set_interface_flags_station',
                                 'refuse_set_interface_unprivileged']


def test_the_sdk_sends_the_recorded_requests(rec):
    # discovery.py's split dump, interface dump and per-interface get, as the Codec encodes them
    assert rec.find('NL80211_CMD_GET_WIPHY', {'NL80211_ATTR_SPLIT_WIPHY_DUMP': True}, dump=True)['fixture'] == \
        'get_wiphy_split'
    assert rec.find('NL80211_CMD_GET_INTERFACE', {}, dump=True)['fixture'] == 'get_interface'
    ifindex = rec.replay(rec.find('NL80211_CMD_GET_INTERFACE', {}, dump=True))[0]['attrs']['NL80211_ATTR_IFINDEX']
    assert rec.find('NL80211_CMD_GET_INTERFACE', {'NL80211_ATTR_IFINDEX': ifindex})['fixture'] == \
        'get_interface_ifindex'
    assert rec.find('NL80211_CMD_GET_PROTOCOL_FEATURES', {})['fixture'] == 'get_protocol_features'
    assert rec.find('NL80211_CMD_GET_INTERFACE', {'NL80211_ATTR_IFINDEX': 0x7ffffff0})['fixture'] == \
        'error_get_interface_enodev'
    assert rec.find('NL80211_CMD_GET_INTERFACE', {'NL80211_ATTR_IFINDEX': 1}) is None


def test_every_reply_decodes(rec):
    for name in rec.names:
        fx = [f for f in rec.by_request.values() if f['fixture'] == name][0]
        if fx['error']:
            with pytest.raises(TransportError) as e:
                rec.replay(fx)
            assert e.value.errno == fx['error']['errno'], name
            assert e.value.extack == fx['error']['extack']['msg'], name
        else:
            msgs = rec.replay(fx)
            assert len(msgs) == len(fx['replies']) and all(m['attrs'] for m in msgs), name


def test_the_split_dump_is_one_wiphy_of_this_driver(rec):
    msgs = rec.replay(rec.find('NL80211_CMD_GET_WIPHY', {'NL80211_ATTR_SPLIT_WIPHY_DUMP': True}, dump=True))
    assert len(msgs) == 63
    assert len(set(m['attrs']['NL80211_ATTR_WIPHY'] for m in msgs)) == 1
    assert set(m['attrs']['NL80211_ATTR_WIPHY_NAME'] for m in msgs) == {'phy0'}
    merged = {}
    for m in msgs:
        merged.update(m['attrs'])
    assert merged['NL80211_ATTR_SOFTWARE_IFTYPES'] == ['NL80211_IFTYPE_MONITOR']
    assert 'NL80211_IFTYPE_MONITOR' in merged['NL80211_ATTR_SUPPORTED_IFTYPES']
    assert merged['NL80211_ATTR_CIPHER_SUITES'] == [0x000fac01, 0x000fac05, 0x000fac02, 0x000fac04, 0x000fac06]


def test_the_interface_is_a_monitor_on_channel_6(rec):
    msg, = rec.replay(rec.find('NL80211_CMD_GET_INTERFACE', {}, dump=True))
    a = msg['attrs']
    wiphy = rec.replay(rec.find('NL80211_CMD_GET_WIPHY', {'NL80211_ATTR_SPLIT_WIPHY_DUMP': True}, dump=True))[0]
    assert (a['NL80211_ATTR_IFNAME'], a['NL80211_ATTR_WIPHY']) == ('wlan0', wiphy['attrs']['NL80211_ATTR_WIPHY'])
    assert a['NL80211_ATTR_IFINDEX'] > 0
    assert a['NL80211_ATTR_IFTYPE'] == M.value('nl80211_iftype', 'NL80211_IFTYPE_MONITOR')
    assert (a['NL80211_ATTR_WIPHY_FREQ'], a['NL80211_ATTR_CHANNEL_WIDTH'], a['NL80211_ATTR_CENTER_FREQ1']) == \
        (2437, 0, 2437)
    assert a['NL80211_ATTR_MAC'] == '02:00:00:00:00:01'


def test_the_adapter_advertises_only_commands_of_the_kernels_list(rec):
    # api/nl80211.map.json advertised_commands is the kernel's frozen SUPPORTED_COMMANDS list (rule C3 checks
    # every x-requires cmd against it); the real dump must fit it
    msgs = rec.replay(rec.find('NL80211_CMD_GET_WIPHY', {'NL80211_ATTR_SPLIT_WIPHY_DUMP': True}, dump=True))
    have = set()
    for m in msgs:
        have |= set(M.name('nl80211_commands', c) for c in m['attrs'].get('NL80211_ATTR_SUPPORTED_COMMANDS', []))
    assert have and have <= set(M.map['advertised_commands']), have - set(M.map['advertised_commands'])


def test_the_kernel_refusals_as_recorded(rec):
    # the refusals the ops now prevent before sending; kept as the kernel's own answers (v6.1)
    by = dict((f['fixture'], f) for f in rec.by_request.values())
    # Linux errno numbers (the recordings are Linux's; the host running the tests may number them otherwise)
    cases = {'refuse_set_channel_no_channel': (22, 'Channel is disabled'),
             'refuse_set_channel_station': (95, None),
             'refuse_set_interface_flags_station': (22, None)}
    for name, (err, extack) in cases.items():
        with pytest.raises(TransportError) as e:
            rec.replay(by[name])
        assert (e.value.errno, e.value.extack) == (err, extack), name
    with pytest.raises(TransportError) as e:
        rec.replay(by['error_get_interface_enodev'])
    assert e.value.message == 'No such device'


def _state(name):
    """{ifindex: attrs} of the interface dump and of each GET_INTERFACE by ifindex recorded in the state NAME."""
    r = recorded.Recordings(M, directory=os.path.join(recorded.FIXTURES, name))
    dump = dict((m['attrs']['NL80211_ATTR_IFINDEX'], m['attrs'])
                for m in r.replay(r.find('NL80211_CMD_GET_INTERFACE', {}, dump=True)))
    doit = [r.replay(f)[0]['attrs'] for f in r.by_request.values()
            if f['request']['cmd'] == 'NL80211_CMD_GET_INTERFACE' and not f['request']['dump'] and not f['error']]
    return dump, doit


def _but(a, b, keys):
    """The attributes A and B differ in, other than KEYS."""
    return sorted(k for k in set(a) | set(b) if k not in keys and a.get(k) != b.get(k))


IDS = ('NL80211_ATTR_IFINDEX', 'NL80211_ATTR_IFNAME', 'NL80211_ATTR_MAC', 'NL80211_ATTR_WDEV',
       'NL80211_ATTR_GENERATION')


def test_the_states_hold_the_roles_the_fake_gives_them():
    """What tests/fake.py replays per state: one interface's GET_INTERFACE is its message of the dump; a station is
    recorded alike up and down; the monitor vif is recorded alike present and down, and differs from the adapter's
    monitor interface only in its ids (its channel is the adapter's)."""
    top, _ = _state('')
    (ifindex, wlan0), = top.items()
    for name in ('', 'station_up', 'station_down', 'with_vif', 'vif_down'):
        dump, doit = _state(name)
        assert doit and all(d == dump[d['NL80211_ATTR_IFINDEX']] for d in doit), name
    up, _ = _state('station_up')
    down, _ = _state('station_down')
    assert _but(up[ifindex], down[ifindex], ('NL80211_ATTR_GENERATION',)) == []
    assert up[ifindex]['NL80211_ATTR_IFTYPE'] == M.value('nl80211_iftype', 'NL80211_IFTYPE_STATION')
    assert 'NL80211_ATTR_WIPHY_FREQ' not in up[ifindex]
    with_vif, _ = _state('with_vif')
    vif_down, _ = _state('vif_down')
    (v1,), (v2,) = ([a for i, a in s.items() if i != ifindex] for s in (with_vif, vif_down))
    assert _but(v1, v2, IDS) == []
    assert _but(v1, wlan0, IDS) == []
    assert _but(with_vif[ifindex], wlan0, ('NL80211_ATTR_GENERATION',)) == []


def test_genetlink_refuses_an_unprivileged_write_alike_for_every_command(rec):
    """The fake gives every nl80211 write of an unprivileged caller the recorded EPERM: genetlink checks
    GENL_ADMIN_PERM before the command's handler, and the two commands recorded answer alike."""
    by = dict((f['fixture'], f) for f in rec.by_request.values())
    got = []
    for name in ('refuse_set_interface_unprivileged', 'refuse_set_channel_unprivileged'):
        with pytest.raises(TransportError) as e:
            rec.replay(by[name])
        got.append((e.value.errno, e.value.extack))
    assert got == [(1, None), (1, None)]

# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""A kernel value of a closed uAPI enum that the vendored names lack: every decode site reports unknown:<N> (the
result twin of the catalog allows it) and one warning naming the field and N, never None, a dropped entry or a
known name.

No recording can hold such a value (the rig's kernel is the vendored one), so a newer kernel is the fake's recorded
answer with that one attribute rewritten, here in the test, as the codec hands it over (a number the vendored names
lack stays a number)."""
import copy

import fake
from rtl8814au import _schema, ops
from rtl8814au.manifest import load

M = load()


def newer(enum):
    """A value of ENUM past every vendored name: what a newer kernel may send."""
    return max(v for _, v in M.enums[enum]) + 5


class NewerKernel(fake.FakeTransport):
    """The fake transport whose nl80211 replies go through REWRITE(cmd, attrs) first."""

    def __init__(self, rewrite, w=None):
        super().__init__(w if w is not None else fake.world())
        self.rewrite = rewrite

    def nl80211(self, cmd, attrs=None, dump=False):
        # copies: the fake hands out its recordings, which other tests read unchanged
        out = [dict(msg, attrs=dict(msg['attrs'])) for msg in super().nl80211(cmd, attrs, dump)]
        for msg in out:
            self.rewrite(cmd, msg['attrs'])
        return out


def call(op, rewrite, args=None):
    return ops.Caller(M, ops.REGISTRY, NewerKernel(rewrite)).call(op, args or {})


def valid(env):
    assert env['ok'] is True, env
    assert _schema.validate(env['result'], M.methods[env['op']]['result']['schema'], M.schemas) == []
    return env['result']


def one_warning(env, n, field):
    hits = [x for x in env['warnings'] if 'unknown:%d' % n in x]
    assert len(hits) == 1, env['warnings']
    assert field in hits[0], hits[0]


IFTYPE = newer('nl80211_iftype')


def iftype_of(ifname):
    def rewrite(cmd, a):
        if cmd == 'NL80211_CMD_GET_INTERFACE' and a.get('NL80211_ATTR_IFNAME') == ifname:
            a['NL80211_ATTR_IFTYPE'] = IFTYPE
    return rewrite


def test_iface_list_names_an_unknown_iftype():
    env = call('iface.list', iftype_of('wlan0'))
    r = valid(env)
    assert [i['iftype'] for i in r['interfaces'] if i['ifname'] == 'wlan0'] == ['unknown:%d' % IFTYPE]
    one_warning(env, IFTYPE, 'iftype of wlan0')


def test_iface_info_names_an_unknown_iftype():
    env = call('iface.info', iftype_of('wlan0'), {'ifname': 'wlan0'})
    assert valid(env)['iftype'] == 'unknown:%d' % IFTYPE
    one_warning(env, IFTYPE, 'iftype of wlan0')


def test_another_driver_s_interface_warns_nothing():
    env = call('iface.list', iftype_of('wlan9'))
    valid(env)
    assert not [x for x in env['warnings'] if 'unknown:' in x], env['warnings']


def test_capabilities_name_an_unknown_iftype():
    def rewrite(cmd, a):
        if cmd == 'NL80211_CMD_GET_WIPHY' and 'NL80211_ATTR_SUPPORTED_IFTYPES' in a:
            a['NL80211_ATTR_SUPPORTED_IFTYPES'] = list(a['NL80211_ATTR_SUPPORTED_IFTYPES']) + [IFTYPE]
    env = call('adapter.capabilities', rewrite, {'adapter': fake.PHY})
    r = valid(env)
    assert r['iftypes'][-1] == 'unknown:%d' % IFTYPE
    one_warning(env, IFTYPE, 'iftypes')


def test_capabilities_name_an_unknown_command():
    cmd = newer('nl80211_commands')

    def rewrite(c, a):
        if c == 'NL80211_CMD_GET_WIPHY' and 'NL80211_ATTR_SUPPORTED_COMMANDS' in a:
            a['NL80211_ATTR_SUPPORTED_COMMANDS'] = list(a['NL80211_ATTR_SUPPORTED_COMMANDS']) + [cmd]
    env = call('adapter.capabilities', rewrite, {'adapter': fake.PHY})
    r = valid(env)
    assert 'unknown:%d' % cmd in r['commands'] and 'NL80211_CMD_SET_CHANNEL' in r['commands']
    one_warning(env, cmd, 'commands')


WIDTH = newer('nl80211_chan_width')


def width_of(ifname):
    def rewrite(cmd, a):
        if cmd == 'NL80211_CMD_GET_INTERFACE' and a.get('NL80211_ATTR_IFNAME') == ifname \
                and 'NL80211_ATTR_CHANNEL_WIDTH' in a:
            a['NL80211_ATTR_CHANNEL_WIDTH'] = WIDTH
    return rewrite


def test_iface_info_names_an_unknown_width():
    env = call('iface.info', width_of('wlan0'), {'ifname': 'wlan0'})
    assert valid(env)['width'] == 'unknown:%d' % WIDTH
    one_warning(env, WIDTH, 'width of wlan0')


def test_set_channel_names_an_unknown_previous_width():
    t = NewerKernel(width_of('wlan0'))
    env = ops.Caller(M, ops.REGISTRY, t).call('iface.set_channel', {'ifname': 'wlan0', 'freq': 2412}, dry_run=True)
    assert env['ok'] is True, env
    assert env['previous']['width'] == 'unknown:%d' % WIDTH
    assert _schema.validate(env['previous'], M.methods['iface.set_channel']['x-previous'], M.schemas) == []
    one_warning(env, WIDTH, 'width of wlan0')


REGION = newer('nl80211_dfs_regions')


def test_reg_get_names_an_unknown_dfs_region():
    def rewrite(cmd, a):
        if cmd == 'NL80211_CMD_GET_REG' and 'NL80211_ATTR_WIPHY' not in a:
            a['NL80211_ATTR_DFS_REGION'] = REGION
    env = call('reg.get', rewrite)
    assert valid(env)['global']['dfs_region'] == 'unknown:%d' % REGION
    one_warning(env, REGION, 'dfs_region')


def test_an_absent_dfs_region_is_the_kernel_s_unset():
    # nl80211_put_regdom puts NL80211_ATTR_DFS_REGION only when it is not 0 (NL80211_DFS_UNSET)
    def rewrite(cmd, a):
        if cmd == 'NL80211_CMD_GET_REG':
            a.pop('NL80211_ATTR_DFS_REGION', None)
    env = call('reg.get', rewrite)
    assert valid(env)['global']['dfs_region'] == M.uapi_word('nl80211_dfs_regions', 0) == 'unset'
    assert not [x for x in env['warnings'] if 'unknown:' in x]


STATE = newer('nl80211_dfs_state')


def test_reg_get_names_an_unknown_dfs_state():
    hit = []

    def rewrite(cmd, a):
        if cmd != 'NL80211_CMD_GET_WIPHY' or 'NL80211_ATTR_WIPHY_BANDS' not in a or hit:
            return
        bands = copy.deepcopy(a['NL80211_ATTR_WIPHY_BANDS'])
        for b in bands.values():
            for f in b.get('NL80211_BAND_ATTR_FREQS') or []:
                if not hit and 'NL80211_FREQUENCY_ATTR_FREQ' in f:
                    f['NL80211_FREQUENCY_ATTR_DFS_STATE'] = STATE
                    hit.append(f['NL80211_FREQUENCY_ATTR_FREQ'])
        a['NL80211_ATTR_WIPHY_BANDS'] = bands
    env = call('reg.get', rewrite)
    r = valid(env)
    assert hit
    ch = [c for c in r['adapters'][0]['channels'] if c['freq'] == hit[0]]
    assert [c['dfs_state'] for c in ch] == ['unknown:%d' % STATE]
    one_warning(env, STATE, 'dfs_state of %d MHz' % hit[0])

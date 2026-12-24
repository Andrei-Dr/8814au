# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""adapter.wiphy_params and adapter.set_wiphy_params over the fake kernel: the request as nl80211 carries it, the
values in force read back, and each refusal typed."""
import errno

import fake
from rtl8814au import _schema, ops
from rtl8814au.manifest import load

M = load()
SHORT = 'NL80211_ATTR_WIPHY_RETRY_SHORT'
LONG = 'NL80211_ATTR_WIPHY_RETRY_LONG'
RTS = 'NL80211_ATTR_WIPHY_RTS_THRESHOLD'
FRAG = 'NL80211_ATTR_WIPHY_FRAG_THRESHOLD'
OFF = 0xffffffff  # nl80211: (u32)-1 turns a threshold off

# the recorded wiphy: retry 7/4 and both thresholds off (recorded on a module before this tree published its own)
RECORDED = {'retry_short': 7, 'retry_long': 4, 'rts_threshold': None, 'frag_threshold': None, 'coverage_class': None}


def caller(w=None):
    t = fake.FakeTransport(w if w is not None else fake.world())
    return ops.Caller(M, ops.REGISTRY, t), t


def valid(env):
    assert env['ok'] is True, env
    assert _schema.validate(env['result'], M.methods[env['op']]['result']['schema'], M.schemas) == []
    return env['result']


def view(**kw):
    """The result of adapter.wiphy_params on the recorded adapter with KW in force."""
    d = dict(RECORDED, **kw)
    raw = dict((k, OFF if d[k] is None and k in ('rts_threshold', 'frag_threshold') else d[k]) for k in RECORDED)
    return dict({'wiphy': fake.WIPHY, 'phy': fake.PHY, 'raw': raw, 'standing': 'reported'}, **d)


def test_the_read_gives_the_values_in_force_with_off_as_null_and_the_raw_values_beside():
    c, t = caller()
    for ref in (fake.PHY, 'wlan0'):
        assert valid(c.call('adapter.wiphy_params', {'adapter': ref})) == view()
    assert t.sent == []


def test_the_read_of_another_drivers_adapter_is_not_our_driver():
    c, _ = caller()
    env = c.call('adapter.wiphy_params', {'adapter': 'phy1'})
    assert env['ok'] is False and env['error']['code'] == 'not_our_driver'


def test_the_retry_limits_go_out_on_the_wiphy_and_read_back():
    c, t = caller()
    env = c.call('adapter.set_wiphy_params', {'adapter': fake.PHY, 'retry_short': 48, 'retry_long': 48})
    assert valid(env) == view(retry_short=48, retry_long=48)
    assert t.sent == [{'cmd': 'NL80211_CMD_SET_WIPHY',
                       'attrs': {'NL80211_ATTR_WIPHY': fake.WIPHY, SHORT: 48, LONG: 48}}]
    assert env['changed'] is True
    assert env['previous'] == RECORDED
    assert env['warnings'] == []


def test_a_threshold_is_bytes_and_off_is_sent_as_the_uapis_off():
    c, t = caller()
    env = c.call('adapter.set_wiphy_params', {'adapter': 'wlan0', 'rts_threshold': 500, 'frag_threshold': 'off'})
    assert valid(env) == view(rts_threshold=500)
    assert t.sent[-1]['attrs'] == {'NL80211_ATTR_WIPHY': fake.WIPHY, RTS: 500, FRAG: OFF}
    env = c.call('adapter.set_wiphy_params', {'adapter': 'wlan0', 'rts_threshold': 'off'})
    assert valid(env) == view()
    assert t.sent[-1]['attrs'] == {'NL80211_ATTR_WIPHY': fake.WIPHY, RTS: OFF}
    assert env['previous']['rts_threshold'] == 500


def test_the_drivers_fragmentation_threshold_is_taken():
    c, _ = caller()
    env = c.call('adapter.set_wiphy_params', {'adapter': fake.PHY, 'frag_threshold': fake.DRIVER_FRAG_MAX})
    assert valid(env) == view(frag_threshold=fake.DRIVER_FRAG_MAX)


def test_the_same_values_again_change_nothing():
    c, _ = caller()
    c.call('adapter.set_wiphy_params', {'adapter': fake.PHY, 'retry_short': 30})
    env = c.call('adapter.set_wiphy_params', {'adapter': fake.PHY, 'retry_short': 30})
    assert valid(env) == view(retry_short=30)
    assert env['changed'] is False


def refused(args, code, w=None):
    c, t = caller(w)
    env = c.call('adapter.set_wiphy_params', dict({'adapter': fake.PHY}, **args))
    assert env['ok'] is False, env
    assert env['error']['code'] == code, env['error']
    assert code in [e['message'] for e in M.methods['adapter.set_wiphy_params']['errors']], 'the catalog lists no %s' % code
    assert valid(c.call('adapter.wiphy_params', {'adapter': fake.PHY})) == view()  # nothing moved
    return env['error'], t


def test_a_retry_limit_past_the_drivers_is_its_invalid_argument():
    e, t = refused({'retry_long': 64}, 'invalid_argument')
    assert e['errno'] == errno.EINVAL and len(t.sent) == 1


def test_an_rts_threshold_past_the_drivers_is_its_invalid_argument():
    e, _ = refused({'rts_threshold': 70000}, 'invalid_argument')
    assert e['errno'] == errno.EINVAL


def test_a_fragmentation_threshold_under_the_drivers_maximum_is_unsupported_and_says_why():
    e, _ = refused({'frag_threshold': 1000}, 'unsupported')
    assert e['errno'] == errno.EOPNOTSUPP
    assert 'frag_threshold' in e['message'] and 'coverage_class' not in e['message']


def test_a_fragmentation_threshold_past_the_drivers_maximum_is_its_invalid_argument():
    e, _ = refused({'frag_threshold': fake.DRIVER_FRAG_MAX + 2}, 'invalid_argument')
    assert e['errno'] == errno.EINVAL


def test_a_fragmentation_threshold_under_256_is_the_kernels_invalid_argument():
    e, _ = refused({'frag_threshold': 200}, 'invalid_argument')
    assert e['errno'] == errno.EINVAL


def test_a_coverage_class_is_unsupported_and_says_why():
    e, t = refused({'coverage_class': 1, 'retry_short': 20}, 'unsupported')
    assert e['errno'] == errno.EOPNOTSUPP and 'coverage_class' in e['message']
    assert t.sent[0]['attrs']['NL80211_ATTR_WIPHY_COVERAGE_CLASS'] == 1


def test_a_retry_limit_the_driver_cannot_queue_is_busy_and_changes_nothing():
    w = fake.world()
    w['cmd_queue_refused'] = True  # no command thread, or the device going away (world knob)
    e, t = refused({'retry_short': 20}, 'busy', w)
    assert e['errno'] == errno.EBUSY and len(t.sent) == 1


def test_a_retry_limit_of_zero_fails_its_schema_and_sends_nothing():
    e, t = refused({'retry_short': 0}, 'invalid_argument')
    assert t.sent == []


def test_a_request_without_a_parameter_sends_nothing():
    e, t = refused({}, 'invalid_argument')
    assert t.sent == []


def test_a_dry_run_sends_nothing_and_says_what_it_would_send():
    c, t = caller()
    env = c.call('adapter.set_wiphy_params', {'adapter': fake.PHY, 'rts_threshold': 'off'}, dry_run=True)
    assert env['ok'] is True and t.sent == []
    assert env['would_send'] == [{'kind': 'nl80211', 'cmd': 'NL80211_CMD_SET_WIPHY',
                                  'attrs': {'NL80211_ATTR_WIPHY': fake.WIPHY, RTS: OFF}}]
    assert env['previous'] == RECORDED

# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""install_check.py's verdicts on what the installed entry points answer (the install itself needs network and
runs in make check-install; these pin what each host must answer)."""
import os
import sys

import pytest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import install_check as ic  # noqa: E402

sys.path.pop(0)
API = '1.0+6145f1643d3b'
METHODS = ['iface.set_type', 'ops.list']


def env(op, ok=True, **kw):
    d = {'ok': ok, 'op': op, 'api': {'sdk': API, 'driver': None, 'match': 'not_loaded'}}
    d.update(kw)
    return d


def ops_ok(names=METHODS):
    return 0, env('ops.list', result={'ops': [{'name': n, 'available': False, 'reason': 'x'} for n in names]},
                  warnings=[])


def refusal(op, code, errno_name=None):
    return 1, env(op, ok=False, error={'code': code, 'errno_name': errno_name, 'message': 'm', 'hint': 'h'})


def doctor(admin):
    return 0, env('driver.doctor', result={'capabilities': {'CAP_NET_ADMIN': admin, 'CAP_NET_RAW': admin}})


OFF = (refusal('driver.doctor', 'unsupported', 'EOPNOTSUPP'), refusal('ops.list', 'unsupported', 'EOPNOTSUPP'),
       refusal('iface.set_type', 'unsupported', 'EOPNOTSUPP'))
LINUX = doctor(True), ops_ok(), refusal('iface.set_type', 'not_found')
UNPRIVILEGED = doctor(False), ops_ok(), refusal('iface.set_type', 'permission')


def test_the_dry_run_names_an_interface_no_host_has():
    assert ic.DRY_RUN[:3] == ['iface.set_type', '--ifname', ic.NO_IFACE] and ic.DRY_RUN[-1] == '--dry-run'
    assert len(ic.NO_IFACE) <= 15


def test_off_linux_both_answer_needs_linux():
    assert 'unsupported' in ic.judge_answers('darwin', API, METHODS, *OFF)


def test_on_linux_ops_lists_every_method_and_the_dry_run_finds_no_interface():
    assert 'not_found' in ic.judge_answers('linux', API, METHODS, *LINUX)


def test_on_linux_without_cap_net_admin_the_dry_run_answers_permission():
    assert 'permission' in ic.judge_answers('linux', API, METHODS, *UNPRIVILEGED)
    with pytest.raises(ic.Failed) as e:
        ic.judge_answers('linux', API, METHODS, UNPRIVILEGED[0], LINUX[1], LINUX[2])
    assert 'not permission' in str(e.value)


@pytest.mark.parametrize('platform, answers, text', [
    ('darwin', (OFF[0], ops_ok(), OFF[2]), 'ops answered'),
    ('darwin', (OFF[0], OFF[1], refusal('iface.set_type', 'kernel')), 'dry run answered'),
    ('darwin', (doctor(True), OFF[1], OFF[2]), 'doctor answered'),
    ('linux', OFF, 'doctor answered'),
    ('linux', (LINUX[0], OFF[1], LINUX[2]), 'ops answered'),
    ('linux', (LINUX[0], ops_ok(['ops.list']), LINUX[2]), 'ops lists'),
    ('linux', (LINUX[0], LINUX[1], (0, env('iface.set_type', dry_run=True, would_send=[{}], result={}))),
     'dry run answered'),
    ('linux', (LINUX[0], (1, LINUX[1][1]), LINUX[2]), 'exit code'),
    ('linux', (LINUX[0], LINUX[1], (1, dict(LINUX[2][1], op='iface.info'))), 'op'),
    ('linux', (LINUX[0], (0, dict(LINUX[1][1], api={'sdk': 'other'})), LINUX[2]), 'api.sdk'),
])
def test_anything_else_fails(platform, answers, text):
    with pytest.raises(ic.Failed) as e:
        ic.judge_answers(platform, API, METHODS, *answers)
    assert text in str(e.value)


def test_the_fake_half_pins_the_dry_run():
    good = {'rc': 0, 'env': {'ok': True, 'op': 'iface.set_type', 'dry_run': True, 'would_send': [{'kind': 'nl80211'}],
                             'result': {'iftype': 'monitor'}},
            'object_would_send': [{'kind': 'nl80211'}], 'sent': [], 'file': '/v/lib/site-packages/rtl8814au/__init__.py'}
    assert 'would send 1 request' in ic.judge_fake(good)
    for bad, text in ((dict(good, sent=[{}]), 'sent'), (dict(good, object_would_send=[]), 'object API'),
                      (dict(good, file='/repo/python/src/rtl8814au/__init__.py'), 'not the installed'),
                      (dict(good, rc=1), 'exit code')):
        with pytest.raises(ic.Failed) as e:
            ic.judge_fake(bad)
        assert text in str(e.value)

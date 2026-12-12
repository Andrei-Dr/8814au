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


# ---- the skill a wheel carries, and what a fresh install serves ----

WHEEL_SKILL = ['rtl8814au/_skill/manifest.json', 'rtl8814au/_skill/SKILL.md', 'rtl8814au/_skill/references/index.md',
               'rtl8814au/_skill_mcp/manifest.json', 'rtl8814au/_skill_mcp/SKILL.md']
WHEEL = (['rtl8814au/__init__.py', 'rtl8814au/_api/openrpc.json', 'x.dist-info/METADATA',
          'x.dist-info/licenses/python/LICENSE', 'x.dist-info/licenses/LICENSES/ISC.txt'] + WHEEL_SKILL)


def skill_tree(root):
    """A checkout's two skills under ROOT (skills/rtl8814au, skills/rtl8814au-mcp) and the wheel members of them."""
    files = {'skills/rtl8814au/SKILL.md': b'# sdk\n', 'skills/rtl8814au/manifest.json': b'{}\n',
             'skills/rtl8814au/references/index.md': b'# index\n', 'skills/rtl8814au-mcp/SKILL.md': b'# mcp\n',
             'skills/rtl8814au-mcp/manifest.json': b'{}\n'}
    for rel, data in files.items():
        p = root / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(data)
    return dict((n, files[n.replace('rtl8814au/_skill_mcp/', 'skills/rtl8814au-mcp/').replace(
        'rtl8814au/_skill/', 'skills/rtl8814au/')]) for n in WHEEL_SKILL)


def test_a_wheel_without_the_skill_index_fails():
    assert ic.check_wheel(WHEEL) == 'x.dist-info/METADATA'
    with pytest.raises(ic.Failed) as e:
        ic.check_wheel([n for n in WHEEL if n != 'rtl8814au/_skill/references/index.md'])
    assert 'rtl8814au/_skill/references/index.md' in str(e.value)


def test_the_wheels_skill_bytes_are_the_trees(tmp_path):
    members = skill_tree(tmp_path)
    assert 'byte for byte' in ic.check_skill_bytes(members, str(tmp_path))
    with pytest.raises(ic.Failed) as e:
        ic.check_skill_bytes(dict(members, **{'rtl8814au/_skill/SKILL.md': b'# other\n'}), str(tmp_path))
    assert 'rtl8814au/_skill/SKILL.md' in str(e.value) and 'differs' in str(e.value)


def test_a_tree_skill_file_the_wheel_lacks_fails(tmp_path):
    members = skill_tree(tmp_path)
    (tmp_path / 'skills' / 'rtl8814au' / 'references' / 'more.md').write_bytes(b'# more\n')
    with pytest.raises(ic.Failed) as e:
        ic.check_skill_bytes(members, str(tmp_path))
    assert 'rtl8814au/_skill/references/more.md' in str(e.value)


def installed_skill(tmp_path, names=('SKILL.md', 'references/index.md')):
    import json
    d = tmp_path / 'site' / 'rtl8814au' / '_skill'
    (d / 'references').mkdir(parents=True)
    (d / 'manifest.json').write_text(json.dumps({'files': {'SKILL.md': {}, 'references/index.md': {}}}))
    for n in names:
        (d / n).write_text('x')
    return str(d)


def test_skill_path_of_a_fresh_install_names_a_directory_with_the_whole_skill(tmp_path):
    d = installed_skill(tmp_path)
    assert d in ic.judge_skill_path(0, {'path': d})
    with pytest.raises(ic.Failed) as e:
        ic.judge_skill_path(0, {'path': installed_skill(tmp_path / 'b', names=('references/index.md',))})
    assert 'SKILL.md' in str(e.value)
    with pytest.raises(ic.Failed):
        ic.judge_skill_path(0, {'path': installed_skill(tmp_path / 'c', names=('SKILL.md',))})
    with pytest.raises(ic.Failed):
        ic.judge_skill_path(1, {'path': d})
    with pytest.raises(ic.Failed):
        ic.judge_skill_path(0, {'ok': False})


def mcp_replies(tools):
    return [{'jsonrpc': '2.0', 'id': 0, 'result': {'protocolVersion': '2025-06-18',
                                                   'serverInfo': {'name': 'rtl8814au', 'version': '1'}}},
            {'jsonrpc': '2.0', 'id': 1, 'result': {'tools': [{'name': n} for n in tools]}}]


def test_the_stdio_server_of_a_fresh_install_answers_the_core_tools():
    core = ['rtl8814au_driver_identity', 'rtl8814au_ops_list', 'rtl8814au_do']
    assert '3 core tools' in ic.judge_mcp(mcp_replies(core), core)
    for bad in (mcp_replies(core[:2]), mcp_replies(core)[:1], [mcp_replies(core)[1], mcp_replies(core)[0]],
                [{'jsonrpc': '2.0', 'id': 0, 'error': {'code': -32603, 'message': 'x'}}, mcp_replies(core)[1]]):
        with pytest.raises(ic.Failed):
            ic.judge_mcp(bad, core)

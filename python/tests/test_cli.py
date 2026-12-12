# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The JSON command line and the tool export: thin layers over call(), the catalog the only source."""
import io
import json

import fake
import pytest

import rtl8814au
from rtl8814au import _schema, cli, export, ops
from rtl8814au.manifest import load

M = load()


def run(argv, w=None):
    out = io.StringIO()
    t = fake.FakeTransport(w)
    rc = cli.main(argv, caller=ops.Caller(M, ops.REGISTRY, t), stdout=out)
    text = out.getvalue()
    assert text.endswith('\n') and text.count('\n') == 1, text
    return rc, json.loads(text), t, text


def test_an_op_with_args_json():
    rc, env, _, text = run(['iface.info', '--args', '{"ifname": "wlan0"}'])
    assert rc == 0 and env['ok'] is True and env['result']['ifname'] == 'wlan0'
    assert text == json.dumps(env, sort_keys=True) + '\n'


def test_an_op_with_flags_typed_by_the_catalog():
    rc, env, _, _ = run(['params.read', '--names', 'rtw_led_ctrl'])
    assert rc == 0 and [p['name'] for p in env['result']['params']] == ['rtw_led_ctrl']
    rc, env, t, _ = run(['link.set_state', '--ifname', 'wlan0', '--up', 'false', '--allow', 'disruptive'])
    assert rc == 0 and env['result'] == {'ifname': 'wlan0', 'up': False}


def test_an_op_error_exits_1_with_the_envelope():
    rc, env, t, _ = run(['link.set_state', '--ifname', 'wlan0', '--up', 'false'])
    assert rc == 1 and env['ok'] is False and env['error']['code'] == 'invalid_argument' and t.sent == []


def slow_kernel(monkeypatch, seconds):
    """Every read of the fake kernel takes SECONDS on a clock the test holds, as on a loaded machine."""
    clock = [100.0]
    monkeypatch.setattr(ops.time, 'monotonic', lambda: clock[0])
    for name in ('nl80211', 'read'):
        def slowed(self, *a, _f=getattr(fake.FakeTransport, name), **k):
            clock[0] += seconds
            return _f(self, *a, **k)
        monkeypatch.setattr(fake.FakeTransport, name, slowed)


def test_dry_run_and_timeout_and_no_strict(monkeypatch):
    # the timeout bounds the dry run's reads too: the flag's value leaves a slow machine room for them
    slow_kernel(monkeypatch, 0.150)
    rc, env, t, _ = run(['iface.set_type', '--dry-run', '--timeout-ms', '60000', '--no-strict',
                         '--args', '{"ifname": "wlan0", "iftype": "monitor"}'])
    assert rc == 0 and env['dry_run'] is True and t.sent == [], env


@pytest.mark.parametrize('argv', [[], ['no.such_op'], ['iface.info', '--args', '{bad json'],
                                   ['iface.info', '--ifname'], ['iface.info', '--args', '{}', '--ifname', 'x'],
                                   ['iface.info', '--nope', 'x'], ['describe'], ['tools', '--format', 'xml'],
                                   ['tools', '--format', 'mcp', '--safety', 'BOGUS']])
def test_usage_errors_exit_2_with_json(argv):
    # a usage error is still an Envelope (the catalog's: what every call returns), code invalid_argument; exit 2
    rc, doc, _, _ = run(argv)
    assert rc == 2 and doc['ok'] is False and doc['error']['code'] == 'invalid_argument'
    assert _schema.validate(doc, M.schemas['Envelope'], M.schemas) == [], doc


def test_ops_and_describe():
    rc, env, _, _ = run(['ops', '--available', '--safety', 'disruptive'], w=fake.world(caps=()))
    assert rc == 0 and env['result']['ops'] == []
    rc, doc, _, _ = run(['describe', 'iface.set_channel'])
    assert rc == 0 and doc['name'] == 'iface.set_channel' and doc['x-preconditions']
    assert doc['params'][0]['schema'] == {'type': 'string', 'pattern': '^[A-Za-z0-9_.:-]{1,15}$'}


class _Spy(ops.Caller):
    """A caller that records the timeout_ms of each call, then runs it with the default one: what the CLI passed
    is the assertion, and a tiny timeout must not race the wall clock of a loaded host."""
    seen = None

    def call(self, op, args=None, **kw):
        self.seen.append((op, kw.get('timeout_ms')))
        return ops.Caller.call(self, op, args, **dict(kw, timeout_ms=ops.DEFAULT_TIMEOUT_MS))


def test_ops_takes_a_timeout_as_every_kernel_reading_subcommand_does():
    # ops --available reads the loaded module (ops.list): on a slow board it needs more time than the default
    for argv, want in ((['ops', '--available', '--timeout-ms', '45000'], 45000), (['ops', '--available'], None),
                       (['ops', '--timeout-ms', '7', '--safety', 'read'], 7)):
        spy = _Spy(M, ops.REGISTRY, fake.FakeTransport())
        spy.seen = []
        out = io.StringIO()
        assert cli.main(argv, caller=spy, stdout=out) == 0, out.getvalue()
        assert spy.seen == [('ops.list', want if want is not None else ops.DEFAULT_TIMEOUT_MS)]
    for argv in (['ops', '--timeout-ms'], ['ops', '--timeout-ms', 'x'], ['ops', '--timeout-ms', '0']):
        rc, doc, _, _ = run(argv)
        assert rc == 2 and doc['error']['code'] == 'invalid_argument', argv


def test_describe_and_tools_read_only_the_catalog():
    # so they need no timeout: neither touches the kernel
    for argv in (['describe', 'driver.identity'], ['tools', '--format', 'mcp'], ['--version']):
        rc, _, t, _ = run(argv)
        assert rc == 0 and t.calls == [], (argv, t.calls)


def test_version():
    rc, doc, _, _ = run(['--version'])
    assert rc == 0 and doc == {'package': rtl8814au.__version__, 'rtw_api': M.rtw_api, 'url': rtl8814au.__url__}


def test_tools_takes_only_a_safety_class_of_the_catalog():
    # as ops --safety does (its schema is Safety): a class the catalog does not name is refused, never an empty list
    with pytest.raises(ValueError, match='safety'):
        export.tools(M, 'mcp', 'BOGUS')
    rc, doc, _, _ = run(['tools', '--format', 'mcp', '--safety', 'BOGUS'])
    assert rc == 2 and 'read' in doc['error']['message'] and 'persistent' in doc['error']['message'], doc
    rc, tools, _, _ = run(['tools', '--format', 'mcp', '--safety', 'read'])
    assert rc == 0 and tools and all('Safety: read' in t['description'] for t in tools)


@pytest.mark.parametrize('fmt', ['anthropic', 'openai', 'mcp'])
def test_tools_export_every_op(fmt):
    rc, tools, _, _ = run(['tools', '--format', fmt])
    # the methods this build implements: a pending one is not offered as a tool
    assert rc == 0 and len(tools) == len([n for n in M.methods if n in ops.REGISTRY.ops])
    for t in tools:
        spec = {'anthropic': lambda x: (x['name'], x['description'], x['input_schema']),
                'openai': lambda x: (x['function']['name'], x['function']['description'], x['function']['parameters']),
                'mcp': lambda x: (x['name'], x['description'], x['inputSchema'])}[fmt](t)
        name, desc, schema = spec
        assert name.startswith('rtl8814au_') and '.' not in name
        assert schema['type'] == 'object' and schema['additionalProperties'] is False
        assert '$ref' not in json.dumps(schema)
        assert 'Safety:' in desc and 'Privilege:' in desc


def test_tools_export_by_safety_and_its_text():
    tools = export.tools(M, 'anthropic', safety='read')
    assert {t['name'] for t in tools} == {'rtl8814au_' + m['name'].replace('.', '_')
                                          for m in M.catalog['methods']
                                          if m['x-safety'] == 'read' and m['name'] in ops.REGISTRY.ops}
    t = [x for x in export.tools(M, 'anthropic') if x['name'] == 'rtl8814au_iface_set_type'][0]
    assert t['input_schema']['required'] == ['ifname', 'iftype']
    assert '(runs only with "allow": ["disruptive"] in its arguments; "dry_run": true needs none)' in t['description']
    assert '--allow' not in t['description']
    assert t['input_schema']['properties']['iftype']['enum'] == M.schemas['Iftype']['enum']
    c = [x for x in export.tools(M, 'anthropic') if x['name'] == 'rtl8814au_iface_set_channel'][0]
    assert 'wrong_state' in c['description'] and 'iface.set_type' in c['description']
    s = [x for x in export.tools(M, 'anthropic') if x['name'] == 'rtl8814au_monitor_sample'][0]
    assert 'Needs the interface up' in s['description'] and 'link.set_state' in s['description']


def caller_over(w=None):
    return ops.Caller(M, ops.REGISTRY, fake.FakeTransport(w))


def test_tool_schemas_carry_the_call_options():
    by = dict((t['name'], t['input_schema']) for t in export.tools(M, 'anthropic'))
    s = by['rtl8814au_iface_set_type']
    assert s['properties']['allow'] == {'type': 'array', 'items': {'enum': ['disruptive']},
                                        'description': export.OPTION_TEXT['allow']}
    assert s['properties']['dry_run']['type'] == 'boolean'
    assert s['properties']['timeout_ms']['minimum'] == 1
    assert 'allow' not in s['required'] and 'dry_run' not in s['required']
    capture = export.input_schema(M.methods['monitor.capture'], M.schemas)
    assert 'dry_run' in capture['properties'] and 'allow' not in capture['properties']
    r = by['rtl8814au_iface_info']
    assert 'allow' not in r['properties'] and 'dry_run' not in r['properties'] and 'timeout_ms' in r['properties']


def test_dispatch_runs_a_tool_call_through_call():
    c = caller_over(fake.world(iftype='station'))
    env = export.dispatch('rtl8814au_iface_set_type', {'ifname': 'wlan0', 'iftype': 'monitor', 'dry_run': True}, c)
    assert env['ok'] is True and env['dry_run'] is True and env['op'] == 'iface.set_type'
    env = export.dispatch('rtl8814au_iface_set_type', {'ifname': 'wlan0', 'iftype': 'monitor'}, c)
    assert env['error']['code'] == 'invalid_argument' and 'allow' in env['error']['message']
    env = export.dispatch('rtl8814au_iface_set_type',
                          {'ifname': 'wlan0', 'iftype': 'monitor', 'allow': ['disruptive'], 'timeout_ms': 60000}, c)
    assert env['ok'] is True and env['changed'] is True
    env = export.dispatch('rtl8814au_no_such_tool', {}, c)
    assert env['ok'] is False and env['error']['code'] == 'invalid_argument' and 'tools' in env['error']['hint']


def test_a_timeout_below_1_ms_is_refused():
    env = caller_over().call('iface.info', {'ifname': 'wlan0'}, timeout_ms=0)
    assert env['error']['code'] == 'invalid_argument' and 'timeout_ms' in env['error']['message']


def test_dispatch_runs_only_the_tools_that_were_exported():
    # an agent given the read tools must not reach a write op by naming its tool, allow or not
    c = caller_over(fake.world(with_vif=True))
    env = export.dispatch('rtl8814au_iface_del', {'ifname': 'mon0', 'allow': ['disruptive']}, c, safety='read')
    assert env['ok'] is False and env['error']['code'] == 'invalid_argument'
    assert 'not among the tools exported' in env['error']['message']
    t = caller_over(fake.world(with_vif=True)).t
    c = ops.Caller(M, ops.REGISTRY, t)
    export.dispatch('rtl8814au_iface_del', {'ifname': 'mon0', 'allow': ['disruptive']}, c,
                    names={'rtl8814au_iface_info'})
    assert t.sent == []
    assert export.dispatch('rtl8814au_iface_info', {'ifname': 'wlan0'}, c, safety='read')['ok'] is True


def test_dispatch_never_raises_on_odd_arguments():
    c = caller_over()
    env = export.dispatch('rtl8814au_iface_info', '{"ifname": "wlan0"}', c)  # OpenAI hands JSON text
    assert env['ok'] is True
    for bad in ('{not json', '[1]', ['wlan0'], 7):
        env = export.dispatch('rtl8814au_iface_info', bad, c)
        assert env['ok'] is False and env['error']['code'] == 'invalid_argument', bad


def test_dispatch_refuses_a_tool_name_that_is_not_text():
    c = caller_over()
    for tool in (['rtl8814au_iface_info'], {'name': 'rtl8814au_iface_info'}, None, 7):
        env = export.dispatch(tool, {'ifname': 'wlan0'}, c)
        assert env['ok'] is False and env['error']['code'] == 'invalid_argument', tool
        assert 'tool name' in env['error']['message'], tool


def test_dispatch_holds_the_call_options_to_the_tool_input_schema():
    # every option is checked against the schema the tool was exported with, before anything is sent
    w = fake.world(iftype='station')
    cases = [
        ('rtl8814au_iface_set_type', {'dry_run': 'yes'}, 'dry_run'),
        ('rtl8814au_iface_set_type', {'dry_run': 1}, 'dry_run'),
        ('rtl8814au_iface_set_type', {'timeout_ms': '2000'}, 'timeout_ms'),
        ('rtl8814au_iface_set_type', {'timeout_ms': True}, 'timeout_ms'),
        ('rtl8814au_iface_set_type', {'allow': 'disruptive'}, 'allow'),
        ('rtl8814au_iface_set_type', {'allow': ['persistent']}, 'allow'),
        ('rtl8814au_iface_set_type', {'allow': [['disruptive']]}, 'allow'),
        ('rtl8814au_iface_info', {'dry_run': False}, 'dry_run'),
        ('rtl8814au_iface_info', {'allow': ['disruptive']}, 'allow'),
    ]
    for tool, opts, name in cases:
        t = fake.FakeTransport(w)
        args = dict({'ifname': 'wlan0'}, **opts)
        if tool == 'rtl8814au_iface_set_type':
            args['iftype'] = 'monitor'
        env = export.dispatch(tool, args, ops.Caller(M, ops.REGISTRY, t))
        assert env['ok'] is False and env['error']['code'] == 'invalid_argument', (tool, opts)
        assert name in env['error']['message'], (tool, opts, env['error'])
        assert t.sent == [], (tool, opts)


def test_call_refuses_a_dry_run_that_is_not_a_bool():
    t = fake.FakeTransport(fake.world(iftype='station'))
    env = ops.Caller(M, ops.REGISTRY, t).call('iface.set_type', {'ifname': 'wlan0', 'iftype': 'monitor'},
                                               dry_run='no', allow=['disruptive'])
    assert env['error']['code'] == 'invalid_argument' and 'dry_run' in env['error']['message']
    assert t.sent == []


def test_call_refuses_an_allow_that_is_not_a_list_of_names():
    for allow in ('disruptive', [['disruptive']], [7]):
        env = caller_over().call('iface.info', {'ifname': 'wlan0'}, allow=allow)
        assert env['error']['code'] == 'invalid_argument' and 'allow' in env['error']['message'], allow

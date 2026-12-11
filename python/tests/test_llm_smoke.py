# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The LLM smoke (PLAN 6.1 acceptance): an agent that knows only AGENTS.md and the exported tools of one format
(anthropic, openai, mcp: names, descriptions, input schemas, as `python -m rtl8814au tools --format F` prints
them) and reads only the JSON results a harness hands back from export.dispatch, against the recorded fake
transport. Each format's tool call reaches the harness in its own wire shape (OpenAI's arguments as a JSON
string, the others as objects). From AGENTS.md the agent takes the tool naming rule, the call options a tool
input carries, and per error code what to do (the generated error table); it acts on a refusal as that text
says, so a change of AGENTS.md that leaves an agent without its way forward fails the smoke.

The agent is a script, not a model: CI makes no network call, so the run is deterministic. It discovers
(ops.list, iface.list), plans from a tool's description and schema, dry runs each write first, and acts on a
refusal by its code: wrong_state -> run the op the hint names (as the contract says the hint does), then repeat;
invalid_argument naming allow -> pass the class the tool's schema offers; unsupported -> stop, the module cannot
do it. Every input it writes is checked against the tool's own input schema before the harness runs it.

What it proves: the tool export alone is enough to drive the SDK from discovery to a changed channel through the
three refusals that route meets (wrong_state, invalid_argument for allow, unsupported), in every format, with
every refused or dry-run write sending nothing. What it does not prove: the other error codes (busy, timeout,
no_device and the rest have no route here), or how a real model reads the descriptions.
"""
import copy
import io
import json
import os
import re

import fake
import pytest

from rtl8814au import _schema, cli, export, ops
from rtl8814au.manifest import load

M = load()
REFS = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'skills', 'rtl8814au', 'references')
ROW = re.compile(r'^\| `(\w+)` \| [^|]* \| ([^|]*) \| (?:yes|no) \|$', re.M)


def reference(name):
    with open(os.path.join(REFS, name + '.md'), encoding='utf-8') as f:
        return f.read()


def contract():
    """What the agent takes from the skill: the tool naming rule, the call options, and per code what to do."""
    harness = reference('llm-harness')
    assert 'named `rtl8814au_<op with dots as underscores>`' in harness
    assert '`dry_run`' in harness and '`allow`' in harness and 'dispatch' in harness
    text = reference('error-codes')
    block = text[text.index('<!-- errors:begin -->'):text.index('<!-- errors:end -->')]
    todo = dict((m.group(1), m.group(2).strip()) for m in ROW.finditer(block))
    assert set(todo) == set(M.catalog['x-error-codes'])
    return todo


def exported(fmt):
    out = io.StringIO()
    assert cli.main(['tools', '--format', fmt], caller=ops.Caller(M, ops.REGISTRY, fake.FakeTransport()),
                    stdout=out) == 0
    tools = {}
    for t in json.loads(out.getvalue()):
        if fmt == 'openai':
            assert t['type'] == 'function'
            t = t['function']
            tools[t['name']] = (t['description'], t['parameters'])
        elif fmt == 'anthropic':
            tools[t['name']] = (t['description'], t['input_schema'])
        else:
            tools[t['name']] = (t['description'], t['inputSchema'])
    return tools


class Agent(object):
    def __init__(self, fmt, harness):
        self.fmt = fmt
        self.tools = exported(fmt)
        self.harness = harness
        self.transcript = []
        self.todo = contract()

    def tool(self, op_text):
        """The tool for an op named in a description or a hint (the export names tools rtl8814au_<group>_<verb>)."""
        want = 'rtl8814au_' + op_text.replace('.', '_')
        assert want in self.tools, op_text
        return want

    def use(self, name, inp):
        desc, schema = self.tools[name]
        errs = _schema.validate(inp, schema, {})
        assert errs == [], (name, errs)
        wire = json.dumps(inp) if self.fmt == 'openai' else json.loads(json.dumps(inp))
        out = json.loads(self.harness(name, wire))
        self.transcript.append((name, inp, out['ok'] and 'ok' or out['error']['code']))
        return out

    def ensure(self, name, inp):
        """Dry run a write first, then run it; act on each refusal by its code. Returns the final envelope."""
        desc, schema = self.tools[name]
        props = schema['properties']
        if 'dry_run' in props:
            out = self.use(name, dict(inp, dry_run=True))
            if not out['ok']:
                return self.recover(name, inp, out)
            assert out['dry_run'] is True and out['would_send']
        out = self.use(name, inp)
        if not out['ok']:
            return self.recover(name, inp, out)
        return out

    def recover(self, name, inp, out):
        """Act on a refusal as AGENTS.md's error table says for its code."""
        err = out['error']
        code = err['code']
        todo = self.todo[code]
        if 'hint names' in todo and 'repeat the call' in todo:
            fix = [t for t in self.tools if t != name and t[len('rtl8814au_'):].replace('_', '.', 1) in err['hint']]
            assert len(fix) == 1, err['hint']
            fix_inp = json.loads(err['hint'][err['hint'].index('{'):err['hint'].index('}') + 1])
            assert self.ensure(fix[0], fix_inp)['ok']
            return self.ensure(name, inp)
        assert 'Do not retry unchanged' in todo, (code, todo)
        if 'Fix the argument the message' in todo and 'allow' in err['message'] and 'allow' not in inp:
            allow = self.tools[name][1]['properties']['allow']['items']['enum']
            assert allow[0] in self.tools[name][0]
            return self.ensure(name, dict(inp, allow=allow))
        assert not err['retryable'], err  # nothing left to do: stop, as the table says
        return out


@pytest.mark.parametrize('fmt', export.FORMATS)
def test_an_agent_with_the_tool_export_alone(fmt):
    t = fake.FakeTransport(fake.world(iftype='station'))
    # the module's manifest says the driver reads no monitor flag, so fcsfail is refused as unsupported; pinned
    # here and not taken from today's facts, which change when the driver's fcsfail lands
    m = copy.copy(M)
    m.nl80211 = dict(M.nl80211, monitor_flags_read=[])
    caller = ops.Caller(m, ops.REGISTRY, t)

    def harness(name, arguments):
        # what a harness does with a tool call of this format: anthropic's tool_use input and MCP's tools/call
        # arguments arrive as objects, OpenAI's function.arguments as a JSON string
        if fmt == 'openai':
            arguments = json.loads(arguments)
        # the harness runs only what it exported (names), the way an agent given a subset must be held to it
        return json.dumps(export.dispatch(name, arguments, caller, names=set(a.tools)), sort_keys=True)

    a = Agent(fmt, harness)
    # discover
    listed = a.use('rtl8814au_ops_list', {})['result']['ops']
    assert {o['name'] for o in listed} == set(M.methods)
    ifname = a.use('rtl8814au_iface_list', {})['result']['interfaces'][0]['ifname']
    # a channel this adapter lists (no frequency is assumed): the first one of its highest band
    bands = a.use('rtl8814au_adapter_capabilities', {'adapter': ifname})['result']['bands']
    freq = bands[sorted(bands)[-1]]['freqs'][0]
    # plan from the tool's description: set_channel needs a monitor interface, the fix op is named there
    desc, _ = a.tools['rtl8814au_iface_set_channel']
    assert 'wrong_state' in desc and 'iface.set_type' in desc
    out = a.ensure('rtl8814au_iface_set_channel', {'ifname': ifname, 'freq': freq})
    assert out['ok'] and out['changed'] is True and out['result']['freq'] == freq
    # a flag this module cannot honor: refused as unsupported, nothing sent, and the agent stops
    out = a.ensure('rtl8814au_iface_set_monitor_flags', {'ifname': ifname, 'flags': ['fcsfail']})
    assert out['ok'] is False and out['error']['code'] == 'unsupported'
    profile = a.use('rtl8814au_monitor_profile', {'ifname': ifname})['result']
    assert profile['flags']['fcsfail'] != 'honored'
    info = a.use('rtl8814au_iface_info', {'ifname': ifname})['result']
    assert (info['iftype'], info['freq']) == ('monitor', freq)

    assert [(n[len('rtl8814au_'):], 'dry_run' in i, 'allow' in i, r) for n, i, r in a.transcript] == [
        ('ops_list', False, False, 'ok'),
        ('iface_list', False, False, 'ok'),
        ('adapter_capabilities', False, False, 'ok'),
        ('iface_set_channel', True, False, 'wrong_state'),
        ('iface_set_type', True, False, 'ok'),
        ('iface_set_type', False, False, 'invalid_argument'),
        ('iface_set_type', True, True, 'ok'),
        ('iface_set_type', False, True, 'ok'),
        ('iface_set_channel', True, False, 'ok'),
        ('iface_set_channel', False, False, 'ok'),
        ('iface_set_monitor_flags', True, False, 'unsupported'),
        ('monitor_profile', False, False, 'ok'),
        ('iface_info', False, False, 'ok'),
    ]
    # only the two real writes reached the kernel, in order
    assert [s['cmd'] for s in t.sent] == ['NL80211_CMD_SET_INTERFACE', 'NL80211_CMD_SET_CHANNEL']

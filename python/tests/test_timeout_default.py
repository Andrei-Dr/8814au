# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""One default op timeout for every layer (the call path, call(), the object API, the CLI, the tool export), long
enough for the slowest board the SDK supports: on a Raspberry Pi 1 driver.identity takes about 8 s."""
import inspect
import io
import os

import fake

import rtl8814au
from rtl8814au import cli, export, ops
from rtl8814au.manifest import load
from rtl8814au.objects import ClientBase

M = load()
REFS = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'skills', 'rtl8814au', 'references')


def test_the_default_leaves_a_pi_1_room():
    assert ops.DEFAULT_TIMEOUT_MS == 30000


def test_every_layer_takes_the_one_default():
    assert inspect.signature(ops.Caller.call).parameters['timeout_ms'].default == ops.DEFAULT_TIMEOUT_MS
    assert inspect.signature(rtl8814au.call).parameters['timeout_ms'].default == ops.DEFAULT_TIMEOUT_MS
    assert ClientBase(caller=object())._timeout_ms == ops.DEFAULT_TIMEOUT_MS
    seen = []

    class Spy(ops.Caller):
        def call(self, op, args=None, **kw):
            seen.append(kw['timeout_ms'])
            return ops.Caller.call(self, op, args, **kw)
    cli.main(['driver.identity'], caller=Spy(M, ops.REGISTRY, fake.FakeTransport()), stdout=io.StringIO())
    assert seen == [ops.DEFAULT_TIMEOUT_MS]


def test_the_exported_tools_state_the_default_the_call_takes():
    for fmt in ('anthropic', 'openai'):
        for t in export.tools(M, fmt):
            schema = t['input_schema'] if fmt == 'anthropic' else t['function']['parameters']
            text = schema['properties']['timeout_ms']['description']
            assert text.endswith('Default %d.' % ops.DEFAULT_TIMEOUT_MS), text


def test_the_mcp_server_states_the_default_in_its_instructions_not_its_tools():
    from rtl8814au import mcp
    s = mcp.Server(ops.Caller(M, ops.REGISTRY, fake.FakeTransport()), profile='full')
    init = s.handle({'jsonrpc': '2.0', 'id': 0, 'method': 'initialize', 'params': {'protocolVersion': '2025-06-18'}})
    assert 'default %d ms' % ops.DEFAULT_TIMEOUT_MS in init['result']['instructions']
    assert 'Default %d' % ops.DEFAULT_TIMEOUT_MS not in mcp.head_bytes(s.tools).decode()


def ref(name):
    with open(os.path.join(REFS, name + '.md'), encoding='utf-8') as f:
        return ' '.join(f.read().split())  # a value may wrap across lines


def test_the_docs_state_the_default():
    cli, obj = ref('cli'), ref('object-api')
    assert 'timeout_ms=%d' % ops.DEFAULT_TIMEOUT_MS in cli
    for text in (cli, obj):
        assert '%d ms by default' % ops.DEFAULT_TIMEOUT_MS in text
        assert 'timeout_ms=5000' not in text and '5000 ms by default' not in text

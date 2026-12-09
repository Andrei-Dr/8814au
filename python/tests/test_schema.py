# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Arguments are checked against the catalog's params before anything is sent."""
import pytest

from rtl8814au import _schema
from rtl8814au.manifest import load

COMP = {'Ifname': {'type': 'string', 'pattern': '^[a-z0-9]{1,15}$'}, 'Flag': {'enum': ['fcsfail']}}
METHOD = {'params': [
    {'name': 'ifname', 'required': True, 'schema': {'$ref': '#/components/schemas/Ifname'}},
    {'name': 'width', 'required': False, 'schema': {'enum': [20, 40, 80, 160], 'default': 20}},
    {'name': 'flags', 'required': False, 'schema': {'type': 'array', 'items': {'$ref': '#/components/schemas/Flag'}}},
]}


def test_binds_and_fills_defaults():
    out, errs = _schema.bind_params(METHOD, {'ifname': 'wlan1'}, COMP)
    assert errs == []
    assert out == {'ifname': 'wlan1', 'width': 20, 'flags': None}


@pytest.mark.parametrize('args,want', [
    ({}, '$.ifname: required'),
    ({'ifname': 'wlan1', 'nope': 1}, '$.nope: no such parameter'),
    ({'ifname': 'WLAN 1'}, '$.ifname'),
    ({'ifname': 'wlan1', 'width': 30}, '$.width: 30 is not one of'),
    ({'ifname': 'wlan1', 'flags': ['control']}, '$.flags[0]'),
    ({'ifname': 'wlan1', 'width': True}, '$.width'),
])
def test_refuses(args, want):
    _, errs = _schema.bind_params(METHOD, args, COMP)
    assert any(e.startswith(want) for e in errs), errs


def test_args_must_be_an_object():
    assert _schema.bind_params(METHOD, ['wlan1'], COMP)[1] == ['$: arguments must be an object']


def test_unknown_keyword_and_ref_fail_closed():
    with pytest.raises(_schema.SchemaError):
        _schema.validate(1, {'multipleOf': 2}, {})
    with pytest.raises(_schema.SchemaError):
        _schema.validate(1, {'$ref': '#/components/schemas/Nope'}, {})


def test_every_catalog_schema_uses_only_checked_keywords():
    m = load()
    for meth in m.methods.values():
        for p in meth['params']:
            _schema.validate(None, p['schema'], m.schemas)
        _schema.validate(None, meth['result']['schema'], m.schemas)
    for s in m.schemas.values():
        _schema.validate(None, s, m.schemas)


BOUNDED = {'params': [
    {'name': 'ifname', 'required': True, 'schema': {'type': 'string'}},
    {'name': 'max_frames', 'required': False, 'schema': {'type': 'integer', 'minimum': 1}},
    {'name': 'duration_ms', 'required': False, 'schema': {'type': 'integer', 'minimum': 1}},
], 'x-params-any-of': [['max_frames', 'duration_ms']]}


def test_a_call_gives_at_least_one_param_of_each_any_of_group():
    _, errs = _schema.bind_params(BOUNDED, {'ifname': 'wlan1'}, COMP)
    assert errs == ['$: give at least one of max_frames, duration_ms']
    for one in ({'max_frames': 5}, {'duration_ms': 100}, {'max_frames': 5, 'duration_ms': 100}):
        out, errs = _schema.bind_params(BOUNDED, dict(one, ifname='wlan1'), COMP)
        assert errs == [] and out['ifname'] == 'wlan1'

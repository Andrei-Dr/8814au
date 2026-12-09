# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""manifest.get: the manifest describes the source superset, so everything the live module shows is in it."""
from ..kernel import SYS_MOD

OP = 'manifest.get'


def case_live_parameters_are_in_the_manifest(ctx):
    names = set(p['name'] for p in ctx.result(OP, {'part': 'params'})['params'])
    live = set(ctx.listdir(SYS_MOD + '/parameters'))
    ctx.require(live, 'the module shows no parameters')
    ctx.expect(live <= names, 'live parameters the manifest does not know: %s' % sorted(live - names))


def case_live_counters_are_in_the_manifest(ctx):
    names = set(c['name'] for c in ctx.result(OP, {'part': 'counters'})['counters'])
    live = set(c['name'] for c in ctx.result('counters.read', {'ifname': ctx.need_iface()})['counters'])
    ctx.expect(live <= names, 'live counters the manifest does not know: %s' % sorted(live - names))


def case_catalog_part_is_the_catalog(ctx):
    methods = sorted(m['name'] for m in ctx.result(OP, {'part': 'catalog'})['methods'])
    listed = sorted(o['name'] for o in ctx.result('ops.list')['ops'])
    ctx.expect(methods == listed, 'catalog %s, ops.list %s' % (methods, listed))


def case_unknown_part_is_refused(ctx):
    ctx.error(OP, {'part': 'secrets'}, 'invalid_argument')

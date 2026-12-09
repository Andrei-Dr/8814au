# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""params.read: the module's parameter directory, name for name and value for value."""
from ..kernel import SYS_MOD

OP = 'params.read'
DIR = SYS_MOD + '/parameters'


def case_names_are_the_parameter_directory(ctx):
    got = sorted(p['name'] for p in ctx.result(OP)['params'])
    want = ctx.listdir(DIR)
    ctx.expect(got == want, 'only in the op: %s; only in sysfs: %s'
               % (sorted(set(got) - set(want)), sorted(set(want) - set(got))))


def case_values_are_the_files(ctx):
    for p in ctx.result(OP)['params']:
        v = ctx.read('%s/%s' % (DIR, p['name']))
        ctx.expect(p['value'] == v, '%s: op %r, sysfs %r' % (p['name'], p['value'], v))


def case_unlabeled_without_rtw_api(ctx):
    ctx.only_when(ctx.read(DIR + '/rtw_api') is None, 'the module reports rtw_api')
    ctx.expect(ctx.result(OP)['labeled'] is False, 'parameters labeled for a module without rtw_api')


def case_names_filter(ctx):
    names = ctx.listdir(DIR)
    ctx.require(names, 'the module has no parameters')
    got = [p['name'] for p in ctx.result(OP, {'names': [names[0]]})['params']]
    ctx.expect(got == [names[0]], 'asked for %s, got %s' % (names[0], got))


def case_unknown_name(ctx):
    ctx.error(OP, {'names': ['rtw_no_such_parameter']}, 'not_found')

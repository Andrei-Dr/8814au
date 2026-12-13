# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The catalog's examples are runs over the recorded adapter (catalog_examples.py), never typed (decision 44)."""
import json
import os
import shlex

import catalog_examples as ce
import pytest

from rtl8814au import cli
from rtl8814au.manifest import load


def catalog_text():
    with open(ce.CATALOG, encoding='utf-8') as f:
        return f.read()


def test_the_catalog_holds_what_the_runs_answer_now():
    have = catalog_text()
    assert ce.render(have) == have, 'run python/tests/catalog_examples.py --write'


def test_the_runs_answer_the_same_on_a_host_with_the_capture_helper(monkeypatch):
    from rtl8814au._capture import _impl

    class Helper:
        VERSION = 'x'
    for _job, names in _impl._JOBS:
        for name in names:
            setattr(Helper, name, None)
    monkeypatch.setattr(_impl, '_installed', lambda: Helper)
    have = catalog_text()
    assert ce.render(have) == have, 'the examples depend on whether this host built the C capture helper'


def test_rule_c6_reads_every_description_the_runs_write():
    cat = json.loads(catalog_text())
    with open(os.path.join(ce.ROOT, ce.docs.OWED), encoding='utf-8') as f:
        owed = set(x['id'] for x in json.load(f)['owed'])
    fixtures = ce.docs.fixture_files(os.path.join(ce.ROOT, ce.docs.FIXTURES))
    assert ce.docs.source_problems(cat, ce.docs.pending_ops(ce.ROOT), fixtures, owed) == []


def test_every_published_cli_example_runs_as_written(monkeypatch):
    """The CLI line every example publishes parses as written through the real CLI parser, and it rebuilds the
    example's call: a secret (x-secret) is carried as --<secret>-env NAME, never as a value on the line (the CLI
    refuses it elsewhere, so a line that shows it in --args is a published example that does not run)."""
    m = load()
    cat = json.loads(catalog_text())
    seen = 0
    for meth in cat['methods']:
        secret = sorted(p['name'] for p in meth['params'] if p.get('x-secret'))
        for ex in meth.get('examples', []):
            params = ex.get('params', [])
            line = ce.docs.cli_line(meth['name'], params, meth['x-safety'], secret)
            argv = shlex.split(line)
            assert argv[:4] == ['python', '-m', 'rtl8814au', meth['name']], line
            for p in params:
                if p['name'] not in secret:
                    continue
                flag = '--%s-env' % p['name'].replace('_', '-')
                assert flag in argv, '%s: %s must come from the environment, not the line: %s' % (
                    ex['name'], p['name'], line)
                assert str(p['value']) not in line, '%s: the secret value shows on the line: %s' % (ex['name'], line)
                monkeypatch.setenv(argv[argv.index(flag) + 1], str(p['value']))
            got, _opts = cli._op_args(m, m.methods[meth['name']], argv[4:])
            assert got == dict((p['name'], p['value']) for p in params), line
            seen += 1
    assert seen == sum(len(meth.get('examples', [])) for meth in cat['methods'])
    assert seen


CAPS = {'bands': {
    'b1': {'freqs': [10, 20, 30], 'disabled': [40], 'flags': {'10': ['no_ir']}, 'widths': [20, 40]},
    'b2': {'freqs': [21, 110], 'disabled': [], 'flags': {}, 'widths': [20]}}}


def test_the_channel_is_one_the_sdk_accepts_from_the_adapters_bands():
    ch = ce.channel_choice(CAPS, lambda f, w: True)
    assert (ch['freq'], ch['width'], ch['band'], ch['disabled'], ch['too_wide']) == (20, 40, 'b1', 40, 80)
    ch = ce.channel_choice(CAPS, lambda f, w: (f, w) != (20, 40))
    assert (ch['freq'], ch['width']) == (30, 40)
    ch = ce.channel_choice(CAPS, lambda f, w: w == 20)
    assert (ch['freq'], ch['width'], ch['band']) == (20, 20, 'b1')


def test_the_unlisted_frequency_is_in_no_band():
    assert ce.channel_choice(CAPS, lambda f, w: True)['unlisted'] == 22


def test_no_channel_the_sdk_accepts_is_an_error():
    with pytest.raises(ce.ExampleError):
        ce.channel_choice(CAPS, lambda f, w: False)


def test_a_run_that_breaks_its_promise_fails_the_generator(monkeypatch):
    real = ce.recipes

    def broken():
        return [r[:5] + ('busy',) if r[1] == 'take the link down' else r for r in real()]
    monkeypatch.setattr(ce, 'recipes', broken)
    with pytest.raises(ce.ExampleError, match='take the link down'):
        ce.examples(json.loads(catalog_text()))


def test_a_recording_is_named_by_its_path_under_the_fixtures(tmp_path):
    (tmp_path / 'station_up').mkdir()
    (tmp_path / 'get_wiphy.json').write_text('{"fixture": "get_wiphy", "n": 1}')
    (tmp_path / 'station_up' / 'get_interface.json').write_text('{"fixture": "get_interface", "n": 2}')
    paths = ce.fixture_paths(str(tmp_path))
    assert paths[ce.content_key({'fixture': 'get_interface', 'n': 2})] == 'station_up/get_interface.json'
    assert paths[ce.content_key({'n': 1, 'fixture': 'get_wiphy'})] == 'get_wiphy.json'


def test_the_recordings_named_are_the_ones_the_call_replayed():
    env, used, modeled = ce.run('manifest.get', {}, ce.lone())
    assert env['ok'] and used == []


def test_render_keeps_the_layout_around_an_examples_block():
    lines = catalog_text().split('\n')
    i = next(n for n, x in enumerate(lines) if x.strip() == '"examples": [')
    j = next(n for n in range(i, len(lines)) if lines[n].strip() in (']', '],'))
    variant = lines[:i] + [lines[i].replace('[', '[]')] + lines[j + 1:]
    assert ce.render('\n'.join(variant)) == ce.render(catalog_text())


def test_a_method_without_a_recipe_fails_the_render():
    cat = json.loads(catalog_text())
    cat['methods'].append(dict(cat['methods'][0], name='nothing.here'))
    with pytest.raises(ce.ExampleError, match='nothing.here'):
        ce.render(json.dumps(cat))

# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The catalog's examples are runs over the recorded adapter (catalog_examples.py), never typed (decision 44)."""
import json

import catalog_examples as ce
import pytest


def catalog_text():
    with open(ce.CATALOG, encoding='utf-8') as f:
        return f.read()


def test_the_catalog_holds_what_the_runs_answer_now():
    have = catalog_text()
    assert ce.render(have) == have, 'run python/tests/catalog_examples.py --write'


def test_every_example_of_an_implemented_op_is_generated():
    cat = json.loads(catalog_text())
    pending = ce.pending_ops()
    for m in cat['methods']:
        for ex in m.get('examples', []):
            if m['name'] in pending:
                assert ex['description'].startswith(ce.WRITTEN % m['name']), (m['name'], ex['name'])
            else:
                assert ex['description'].startswith(ce.GENERATED), (m['name'], ex['name'])


def test_the_channel_comes_from_the_adapters_bands():
    caps = {'bands': {
        'b1': {'freqs': [10, 20, 30], 'disabled': [40], 'flags': {'10': ['no_ir']}, 'widths': [20, 40]},
        'b2': {'freqs': [100, 110], 'disabled': [], 'flags': {}, 'widths': [20]}}}
    ch = ce.channel_choice(caps)
    assert (ch['freq'], ch['width'], ch['disabled'], ch['too_wide']) == (20, 40, 40, 80)
    assert ch['unlisted'] not in (10, 20, 30, 40)


def test_no_usable_frequency_is_an_error():
    with pytest.raises(ce.ExampleError):
        ce.channel_choice({'bands': {'b': {'freqs': [10], 'disabled': [10], 'flags': {}, 'widths': [20]}}})


def test_a_method_without_a_recipe_fails_the_render():
    cat = json.loads(catalog_text())
    cat['methods'].append(dict(cat['methods'][0], name='nothing.here'))
    with pytest.raises(ce.ExampleError, match='nothing.here'):
        ce.render(json.dumps(cat))

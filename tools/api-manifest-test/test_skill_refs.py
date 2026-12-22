# SPDX-License-Identifier: GPL-2.0
"""docs.py: the skill's generated references (op-*.md, schema-*.md, index.md) come from api/openrpc.json (rule C6)."""
import contextlib
import copy
import io
import json
import os
import re
import shutil
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'api-manifest'))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import docs  # noqa: E402
from test_docs import AGENTS, CATALOG, GEN  # noqa: E402

REFS = 'skills/rtl8814au/references/'
BIG = {'channels': [{'freq': 2412 + 5 * i, 'flags': {'disabled': False, 'no_ir': i % 2 == 0}} for i in range(40)]}


def files(cat=CATALOG, cap=docs.CAP, hand=(), kept=None):
    return dict(docs.skill_outputs(copy.deepcopy(cat), (), cap=cap, hand=hand, kept=kept or {}))


def head(text):
    """The lines after the leading comments: H1, blank, description, blank, Parent skill."""
    lines = text.split('\n')
    while lines and lines[0].startswith('<!--'):
        lines.pop(0)
    return lines[:5]


def big_example_catalog():
    cat = copy.deepcopy(CATALOG)
    m = next(x for x in cat['methods'] if x['name'] == 'iface.info')
    m['examples'] = [{'description': GEN, 'name': 'many channels', 'params': [{'name': 'ifname', 'value': 'wlan1'}],
                      'result': {'name': 'out', 'value': BIG}}]
    return cat


class Fold(unittest.TestCase):
    def test_unbounded_fold_is_pretty(self):
        for v in (BIG, CATALOG, [], {}, [1, [2, {'a': None}]], 'x'):
            self.assertEqual(docs.fold(v, None), docs.pretty(v))

    def test_values_deeper_than_depth_are_compact(self):
        self.assertEqual(docs.fold({'a': {'b': [1, 2]}, 'c': 3}, 1), '{\n  "a": {"b": [1, 2]},\n  "c": 3\n}')

    def test_depth_zero_is_one_line(self):
        self.assertEqual(docs.fold({'a': [1]}, 0), '{"a": [1]}')


class Layout(unittest.TestCase):
    def test_a_namespace_that_fits_is_one_file_with_an_h2_per_op(self):
        f = files()
        text = f[REFS + 'op-iface.md']
        for op in ('iface.info', 'iface.set_channel', 'iface.set_type', 'iface.del'):
            self.assertIn('\n## %s\n' % op, text)
        self.assertIn(REFS + 'op-monitor.md', f)
        self.assertNotIn(REFS + 'op-iface.info.md', f)

    def test_every_file_opens_with_comments_then_h1_line_and_parent(self):
        for rel, text in files().items():
            self.assertTrue(text.startswith(docs.HEADER), rel)
            h = head(text)
            self.assertTrue(h[0].startswith('# '), (rel, h))
            self.assertEqual(h[1], '', rel)
            self.assertTrue(h[2] and not h[2].startswith('#'), (rel, h))
            self.assertEqual(h[3], '', rel)
            self.assertEqual(h[4], 'Parent skill: rtl8814au', rel)

    def test_a_namespace_over_the_cap_splits_into_one_file_per_op(self):
        whole = files()[REFS + 'op-iface.md'].count('\n')
        f = files(cap=whole - 1)
        self.assertNotIn(REFS + 'op-iface.md', f)
        for op in ('iface.info', 'iface.set_channel', 'iface.set_type', 'iface.del'):
            text = f[REFS + 'op-%s.md' % op]
            self.assertEqual(head(text)[0], '# %s' % op)
            self.assertEqual(head(text)[2], 'Summary of %s.' % op)
            self.assertEqual(text.count('Summary of %s.' % op), 1)
            self.assertNotIn('\n## %s\n' % op, text)

    def test_a_released_namespace_file_keeps_the_ops_it_held_when_the_namespace_outgrows_it(self):
        """A served reference name never goes away in an additive bump: the namespace file keeps the ops it was
        released with and each other op of the namespace gets its own file."""
        whole = files()[REFS + 'op-iface.md'].count('\n')
        f = files(cap=whole - 1, kept={'iface': ['iface.info', 'iface.set_channel']})
        text = f[REFS + 'op-iface.md']
        self.assertEqual(head(text)[0], '# iface ops')
        for op in ('iface.info', 'iface.set_channel'):
            self.assertIn('\n## %s\n' % op, text)
            self.assertNotIn(REFS + 'op-%s.md' % op, f)
        for op in ('iface.set_type', 'iface.del'):
            self.assertNotIn('\n## %s\n' % op, text)
            self.assertEqual(head(f[REFS + 'op-%s.md' % op])[0], '# %s' % op)
        self.assertEqual(files(kept={'iface': ['iface.info']})[REFS + 'op-iface.md'], files()[REFS + 'op-iface.md'])

    def test_a_kept_namespace_file_that_names_an_unknown_op_or_does_not_fit_is_refused(self):
        whole = files()[REFS + 'op-iface.md'].count('\n')
        for kept in ({'iface': ['iface.nope']}, {'nope': ['nope.list']}):
            with self.assertRaises(docs.DocsError):
                files(cap=whole - 1, kept=kept)
        with self.assertRaises(docs.DocsError):
            files(cap=whole - 1, kept={'iface': ['iface.info', 'iface.set_channel', 'iface.set_type', 'iface.del']})

    def test_an_op_over_the_cap_moves_its_examples_out(self):
        f = files(cap=40)
        op = f[REFS + 'op-iface.set_channel.md']
        ex = f[REFS + 'op-iface.set_channel-examples.md']
        self.assertNotIn('Example: channel 36', op)
        self.assertIn('[op-iface.set_channel-examples.md](op-iface.set_channel-examples.md)', op)
        self.assertEqual(head(ex)[0], '# iface.set_channel examples')
        self.assertIn('Example: channel 36', ex)
        self.assertIn('Example: on a station interface', ex)

    def test_a_file_still_over_the_cap_folds_its_json_losslessly(self):
        cap = 60
        f = files(big_example_catalog(), cap=cap)
        ex = f[REFS + 'op-iface.info-examples.md']
        self.assertLessEqual(ex.count('\n'), cap)
        blocks = re.findall(r'^```json\n(.*?)^```', ex, re.M | re.S)
        self.assertEqual(json.loads(blocks[0]), BIG)

    def test_a_file_that_cannot_fit_fails_closed(self):
        with self.assertRaises(docs.DocsError):
            files(big_example_catalog(), cap=8)

    def test_an_op_without_examples_over_the_cap_fails_closed_with_no_examples_file(self):
        cat = copy.deepcopy(CATALOG)
        next(x for x in cat['methods'] if x['name'] == 'iface.info')['description'] = '\n'.join(['Long.'] * 60)
        with self.assertRaises(docs.DocsError) as e:
            files(cat, cap=40)
        self.assertIn('op-iface.info.md', str(e.exception))

    def test_no_file_exceeds_the_cap(self):
        for cap in (docs.CAP, 60, 40):
            for rel, text in files(big_example_catalog(), cap=cap).items():
                self.assertLessEqual(text.count('\n'), cap, rel)


class Schemas(unittest.TestCase):
    def test_ops_link_schemas_as_reference_files(self):
        f = files()
        self.assertIn('[Ifname](schema-Ifname.md)', f[REFS + 'op-iface.md'])
        self.assertNotIn('](#ifname)', f[REFS + 'op-iface.md'])
        s = f[REFS + 'schema-Ifname.md']
        self.assertEqual(head(s)[0], '# Ifname')
        self.assertEqual(json.loads(re.findall(r'^```json\n(.*?)^```', s, re.M | re.S)[0]),
                         CATALOG['components']['schemas']['Ifname'])

    def test_api_md_keeps_its_anchors(self):
        self.assertIn('[Ifname](#ifname)', docs.api_md(copy.deepcopy(CATALOG)))


class Index(unittest.TestCase):
    def test_index_lists_every_reference_with_its_line(self):
        f = files()
        index = f[REFS + 'index.md']
        self.assertEqual(head(index)[0], '# rtl8814au references')
        for rel, text in f.items():
            if rel == REFS + 'index.md':
                continue
            name = rel[len(REFS):]
            self.assertIn('- [%s](%s): %s' % (name, name, head(text)[2]), index)

    def test_index_lists_hand_written_references_too(self):
        hand = [(REFS + 'envelope.md', '# Envelope\n\nThe answer every op gives.\n\nParent skill: rtl8814au\n')]
        self.assertIn('- [envelope.md](envelope.md): The answer every op gives.', files(hand=hand)[REFS + 'index.md'])

    def test_index_groups_topics_then_ops_then_schemas(self):
        hand = [(REFS + 'envelope.md', '# Envelope\n\nThe answer every op gives.\n\nParent skill: rtl8814au\n')]
        index = files(hand=hand)[REFS + 'index.md']
        topics, ops, schemas = index.index('## Topics\n'), index.index('## Ops\n'), index.index('## Schemas\n')
        self.assertLess(topics, index.index('[envelope.md]'))
        self.assertLess(index.index('[envelope.md]'), ops)
        self.assertLess(ops, index.index('[op-iface.md]'))
        self.assertLess(index.index('[op-iface.md]'), schemas)
        self.assertLess(schemas, index.index('[schema-Ifname.md]'))

    def test_every_generated_name_is_flat_and_fits_the_contract(self):
        for rel in files():
            self.assertTrue(rel.startswith(REFS), rel)
            name = rel[len(REFS):]
            self.assertNotIn('/', name)
            self.assertRegex(name[:-3], docs.REF_NAME)


class Root(unittest.TestCase):
    """A scratch root with the catalog and AGENTS.md; run_main runs docs.py on it."""

    def setUp(self):
        self.root = tempfile.mkdtemp()
        os.makedirs(os.path.join(self.root, 'api'))
        with open(os.path.join(self.root, 'api', 'openrpc.json'), 'w') as f:
            json.dump(CATALOG, f)
        with open(os.path.join(self.root, 'AGENTS.md'), 'w') as f:
            f.write(AGENTS)
        self.addCleanup(shutil.rmtree, self.root)

    def run_main(self, *args):
        with contextlib.redirect_stdout(io.StringIO()) as out:
            rc = docs.main(list(args) + ['--root', self.root])
        self.out = out.getvalue()
        return rc

    def path(self, rel):
        return os.path.join(self.root, REFS, rel)


class WriteCheck(Root):
    def test_write_makes_the_references_and_check_passes(self):
        self.assertEqual(self.run_main('--write'), 0)
        self.assertTrue(os.path.isfile(self.path('op-iface.md')))
        self.assertTrue(os.path.isfile(self.path('index.md')))
        self.assertEqual(self.run_main('--check'), 0)

    def test_hand_edit_of_an_ops_file_fails_check(self):
        self.run_main('--write')
        with open(self.path('op-iface.md'), 'a') as f:
            f.write('hand edit\n')
        self.assertEqual(self.run_main('--check'), 1)
        self.assertIn('op-iface.md differs', self.out)

    def test_a_stray_file_in_a_generated_directory_fails_check_and_write_removes_it(self):
        self.run_main('--write')
        with open(self.path('op-iface.info.md'), 'w') as f:
            f.write('left over from a split\n')
        self.assertEqual(self.run_main('--check'), 1)
        self.assertIn('op-iface.info.md is not generated', self.out)
        self.assertEqual(self.run_main('--write'), 0)
        self.assertFalse(os.path.exists(self.path('op-iface.info.md')))
        self.assertEqual(self.run_main('--check'), 0)

    def released(self, names):
        os.makedirs(os.path.join(self.root, 'tools', 'api-manifest'), exist_ok=True)
        with open(os.path.join(self.root, 'tools', 'api-manifest', 'released-refs.json'), 'w') as f:
            json.dump({'about': 'test', 'release': 'v0.1.0', 'names': {'rtl8814au': names}}, f)

    def test_a_reference_a_release_served_that_is_made_no_more_fails_both_modes(self):
        """A client reads a reference by its name: a name the last release served must still be made, so a split or
        a rename cannot pass by running --write."""
        self.released(['references/op-iface.md', 'references/op-iface.info.md'])
        self.assertEqual(self.run_main('--write'), 1)
        self.assertIn('docs: skills/rtl8814au/references/op-iface.info.md: served by release v0.1.0', self.out)
        self.assertEqual(self.run_main('--check'), 1)
        self.assertIn('docs: skills/rtl8814au/references/op-iface.info.md: served by release v0.1.0', self.out)
        self.assertNotIn('op-iface.md: served', self.out)

    def test_a_release_whose_names_are_all_made_passes(self):
        self.released(['references/op-iface.md', 'references/index.md'])
        self.assertEqual(self.run_main('--write'), 0)
        self.assertEqual(self.run_main('--check'), 0, self.out)

    def test_a_hand_written_reference_joins_the_index(self):
        self.run_main('--write')
        with open(self.path('envelope.md'), 'w') as f:
            f.write('# Envelope\n\nThe answer every op gives.\n\nParent skill: rtl8814au\n')
        self.assertEqual(self.run_main('--check'), 1)
        self.assertIn('index.md differs', self.out)
        self.assertEqual(self.run_main('--write'), 0)
        self.assertTrue(os.path.isfile(self.path('envelope.md')))
        self.assertEqual(self.run_main('--check'), 0)

    def test_a_reference_in_a_subdirectory_fails_both_modes_and_is_kept(self):
        self.run_main('--write')
        os.makedirs(self.path('ops'))
        with open(self.path('ops/iface.md'), 'w') as f:
            f.write('left over from the old layout\n')
        self.assertEqual(self.run_main('--check'), 1)
        self.assertIn('references/ops/iface.md: not a flat references/<name>.md', self.out)
        self.assertEqual(self.run_main('--write'), 1)
        self.assertTrue(os.path.exists(self.path('ops/iface.md')))

    def test_a_reference_name_outside_the_contract_fails(self):
        self.run_main('--write')
        with open(self.path('Bad name.md'), 'w') as f:
            f.write('# Bad\n\nx\n\nParent skill: rtl8814au\n')
        self.assertEqual(self.run_main('--check'), 1)
        self.assertIn('references/Bad name.md: not a flat references/<name>.md', self.out)


class ReleasedNames(unittest.TestCase):
    """The tree's baseline of released reference names (tools/api-manifest/released-refs.json)."""

    def test_the_tree_holds_the_baseline_of_both_entries(self):
        root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
        with open(os.path.join(root, 'tools', 'api-manifest', 'released-refs.json'), encoding='utf-8') as f:
            base = json.load(f)
        self.assertRegex(base['release'], r'^v[0-9]+\.[0-9]+\.[0-9]+$')
        self.assertEqual(sorted(base['names']), ['rtl8814au', 'rtl8814au-mcp'])
        for names in base['names'].values():
            self.assertIn('references/op-station.md', names)   # the namespace file kept-refs.json keeps
            self.assertTrue(all(re.match(r'^references/[^/]+\.md$', n) for n in names), names)


if __name__ == '__main__':
    unittest.main()

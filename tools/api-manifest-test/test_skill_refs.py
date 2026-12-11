# SPDX-License-Identifier: GPL-2.0
"""docs.py: the skill's generated references (ops/, schemas/, index.md) come from api/openrpc.json (rule C6)."""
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


def files(cat=CATALOG, cap=docs.CAP, hand=()):
    return dict(docs.skill_outputs(copy.deepcopy(cat), (), cap=cap, hand=hand))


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
        text = f[REFS + 'ops/iface.md']
        for op in ('iface.info', 'iface.set_channel', 'iface.set_type', 'iface.del'):
            self.assertIn('\n## %s\n' % op, text)
        self.assertIn(REFS + 'ops/monitor.md', f)
        self.assertNotIn(REFS + 'ops/iface.info.md', f)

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
        whole = files()[REFS + 'ops/iface.md'].count('\n')
        f = files(cap=whole - 1)
        self.assertNotIn(REFS + 'ops/iface.md', f)
        for op in ('iface.info', 'iface.set_channel', 'iface.set_type', 'iface.del'):
            text = f[REFS + 'ops/%s.md' % op]
            self.assertEqual(head(text)[0], '# %s' % op)
            self.assertEqual(head(text)[2], 'Summary of %s.' % op)
            self.assertEqual(text.count('Summary of %s.' % op), 1)
            self.assertNotIn('\n## %s\n' % op, text)

    def test_an_op_over_the_cap_moves_its_examples_out(self):
        f = files(cap=40)
        op = f[REFS + 'ops/iface.set_channel.md']
        ex = f[REFS + 'ops/iface.set_channel-examples.md']
        self.assertNotIn('Example: channel 36', op)
        self.assertIn('[iface.set_channel-examples.md](iface.set_channel-examples.md)', op)
        self.assertEqual(head(ex)[0], '# iface.set_channel examples')
        self.assertIn('Example: channel 36', ex)
        self.assertIn('Example: on a station interface', ex)

    def test_a_file_still_over_the_cap_folds_its_json_losslessly(self):
        cap = 60
        f = files(big_example_catalog(), cap=cap)
        ex = f[REFS + 'ops/iface.info-examples.md']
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
        self.assertIn('ops/iface.info.md', str(e.exception))

    def test_no_file_exceeds_the_cap(self):
        for cap in (docs.CAP, 60, 40):
            for rel, text in files(big_example_catalog(), cap=cap).items():
                self.assertLessEqual(text.count('\n'), cap, rel)


class Schemas(unittest.TestCase):
    def test_ops_link_schemas_as_reference_files(self):
        f = files()
        self.assertIn('[Ifname](../schemas/Ifname.md)', f[REFS + 'ops/iface.md'])
        self.assertNotIn('](#ifname)', f[REFS + 'ops/iface.md'])
        s = f[REFS + 'schemas/Ifname.md']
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


class WriteCheck(unittest.TestCase):
    def setUp(self):
        self.root = tempfile.mkdtemp()
        os.makedirs(os.path.join(self.root, 'api'))
        with open(os.path.join(self.root, 'api', 'openrpc.json'), 'w') as f:
            json.dump(CATALOG, f)
        with open(os.path.join(self.root, 'AGENTS.md'), 'w') as f:
            f.write(AGENTS)
        self.addCleanup(shutil.rmtree, self.root)

    def run_main(self, *args):
        worked, docs.WORKED = docs.WORKED, ('iface.set_channel',)
        self.addCleanup(setattr, docs, 'WORKED', worked)
        with contextlib.redirect_stdout(io.StringIO()) as out:
            rc = docs.main(list(args) + ['--root', self.root])
        self.out = out.getvalue()
        return rc

    def path(self, rel):
        return os.path.join(self.root, REFS, rel)

    def test_write_makes_the_references_and_check_passes(self):
        self.assertEqual(self.run_main('--write'), 0)
        self.assertTrue(os.path.isfile(self.path('ops/iface.md')))
        self.assertTrue(os.path.isfile(self.path('index.md')))
        self.assertEqual(self.run_main('--check'), 0)

    def test_hand_edit_of_an_ops_file_fails_check(self):
        self.run_main('--write')
        with open(self.path('ops/iface.md'), 'a') as f:
            f.write('hand edit\n')
        self.assertEqual(self.run_main('--check'), 1)
        self.assertIn('ops/iface.md differs', self.out)

    def test_a_stray_file_in_a_generated_directory_fails_check_and_write_removes_it(self):
        self.run_main('--write')
        with open(self.path('ops/iface.info.md'), 'w') as f:
            f.write('left over from a split\n')
        self.assertEqual(self.run_main('--check'), 1)
        self.assertIn('ops/iface.info.md is not generated', self.out)
        self.assertEqual(self.run_main('--write'), 0)
        self.assertFalse(os.path.exists(self.path('ops/iface.info.md')))
        self.assertEqual(self.run_main('--check'), 0)

    def test_a_hand_written_reference_joins_the_index(self):
        self.run_main('--write')
        with open(self.path('envelope.md'), 'w') as f:
            f.write('# Envelope\n\nThe answer every op gives.\n\nParent skill: rtl8814au\n')
        self.assertEqual(self.run_main('--check'), 1)
        self.assertIn('index.md differs', self.out)
        self.assertEqual(self.run_main('--write'), 0)
        self.assertTrue(os.path.isfile(self.path('envelope.md')))
        self.assertEqual(self.run_main('--check'), 0)


if __name__ == '__main__':
    unittest.main()

# SPDX-License-Identifier: GPL-2.0
"""preserve.py (rule C19): the units of the old agent docs, and the check that each is kept, moved, restated
(the phrase checked in its file) or dropped with a one-line reason."""
import json
import os
import shutil
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'api-manifest'))
import preserve  # noqa: E402

CAT = {'methods': [{'name': 'driver.identity'}, {'name': 'iface.set_type'}],
       'x-error-codes': {'wrong_state': {}, 'busy': {}}}
OLD = ('<!-- SPDX-License-Identifier: MIT -->\n# Title\n\n'
       'Run **`driver.identity` first.** Then act.\n'
       'A wrapped sentence goes on\nhere.\n\n'
       '- an item, `wrong_state` named\n  with its continuation\n\n'
       '| op | class |\n| --- | --- |\n| `iface.set_type` | disruptive |\n\n'
       '```sh\npython -m rtl8814au driver.identity\n```\n\n'
       '<!-- ops:begin -->\nA generated line.\n<!-- ops:end -->\n')


def texts(base):
    return [x['text'] for x in base]


class Units(unittest.TestCase):
    def test_sentences_rows_and_code_lines_with_headings_separators_and_comments_aside(self):
        us = preserve.units('AGENTS.md', preserve.without_blocks(OLD))
        self.assertEqual([u for at, kind, u in us], [
            'run driver.identity first', 'then act', 'a wrapped sentence goes on here',
            'an item, wrongstate named with its continuation', 'op | class', 'iface.settype | disruptive',
            'python -m rtl8814au driver.identity'])
        self.assertEqual([kind for at, kind, u in us], ['prose'] * 4 + ['row', 'row', 'code'])
        self.assertEqual(us[0][0], 'AGENTS.md:4')

    def test_a_generated_block_is_left_out(self):
        self.assertNotIn('generated', ' '.join(u for a, k, u in preserve.units('A.md', preserve.without_blocks(OLD))))

    def test_normalization_folds_links_quotes_and_dashes(self):
        self.assertEqual(preserve.unit('- See [the “guide”](x.md) — *now*.'), 'see the "guide" - now')


class Check(unittest.TestCase):
    def setUp(self):
        self.root = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, self.root)
        self.put('api/openrpc.json', json.dumps(CAT))
        self.base = {'base': 'b', 'files': ['AGENTS.md'], 'ops': ['driver.identity'], 'errors': ['wrong_state'],
                     'units': [{'at': 'AGENTS.md:4', 'kind': 'prose', 'text': 'run driver.identity first'},
                               {'at': 'AGENTS.md:9', 'kind': 'prose', 'text': 'it holds one fact'},
                               {'at': 'AGENTS.md:12', 'kind': 'prose', 'text': 'see the old guide'}]}
        self.put('AGENTS.md', 'Run `driver.identity`\nfirst, on `wrong_state` too.\n')
        self.put('skills/rtl8814au/references/x.md', 'Here it holds one fact. And says it in other words.\n')

    def put(self, rel, text):
        p = os.path.join(self.root, rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, 'w', encoding='utf-8') as f:
            f.write(text)

    def check(self, drops):
        return preserve.check(self.root, self.base, drops)

    def test_kept_moved_dropped_pass_and_count(self):
        bad, summary, rows = self.check({'see the old guide': {'dropped': 'a pointer to a deleted file'}})
        self.assertEqual(bad, [])
        self.assertEqual([r[1] for r in rows], ['kept', 'moved to skills/rtl8814au/references/x.md', 'dropped'])
        self.assertIn('1 kept, 1 moved, 0 restated, 1 dropped', summary)

    def test_a_lost_unit_fails(self):
        bad = self.check({})[0]
        self.assertEqual(bad, ['AGENTS.md:12: lost (in no file of the new tree, no drop names it): see the old guide'])

    def test_a_restatement_is_checked_in_its_file(self):
        ok = {'see the old guide': {'restated': [['skills/rtl8814au/references/x.md', 'says it in other words']]}}
        self.assertEqual(self.check(ok)[0], [])
        wrong = {'see the old guide': {'restated': [['AGENTS.md', 'says it in other words']]}}
        self.assertIn('which it does not say', self.check(wrong)[0][0])
        gone = {'see the old guide': {'restated': [['docs/gone.md', 'says it in other words']]}}
        self.assertIn('which is no file of the new tree', self.check(gone)[0][0])

    def test_a_restatement_of_too_few_words_fails(self):
        short = {'see the old guide': {'restated': [['skills/rtl8814au/references/x.md', 'other words']]}}
        self.assertIn('fewer than 3 words', self.check(short)[0][0])

    def test_a_drop_needs_a_one_line_reason(self):
        for reason in ('', ' ', 'two\nlines', 3):
            bad = self.check({'see the old guide': {'dropped': reason}})[0]
            self.assertEqual(len(bad), 1, reason)
            self.assertIn('needs a one-line reason', bad[0])

    def test_a_drop_of_another_shape_fails(self):
        for entry in ('a bare reason', {'dropped': 'x', 'restated': []}, {'moved': 'x'}, {'restated': ['x']}):
            bad = self.check({'see the old guide': entry})[0]
            self.assertIn('a drop is {"dropped": reason}', bad[0])

    def test_a_drop_for_a_unit_still_there_fails(self):
        bad = self.check({'see the old guide': {'dropped': 'x'}, 'it holds one fact': {'dropped': 'x'}})[0]
        self.assertEqual(bad, ['AGENTS.md:9: in the drops, yet still in skills/rtl8814au/references/x.md: '
                               'it holds one fact'])

    def test_a_drop_for_a_unit_the_base_does_not_hold_fails(self):
        bad = self.check({'see the old guide': {'dropped': 'x'}, 'never written': {'dropped': 'x'}})[0]
        self.assertEqual(bad, ['%s: a drop names a unit the base does not hold: never written' % preserve.DROPS])

    def test_an_op_or_code_the_old_docs_named_must_stay_named(self):
        self.put('AGENTS.md', 'Run `driver.identity`\nfirst.\n')
        bad = self.check({'see the old guide': {'dropped': 'x'}})[0]
        self.assertEqual(bad, ['error wrong_state: the old docs named it, the new tree does not'])

    def test_names_are_whole_words(self):
        self.assertEqual(preserve.names('x driver.identity_more busy', CAT), ([], ['busy']))


class Committed(unittest.TestCase):
    def test_the_committed_tree_passes(self):
        root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
        load = lambda rel: preserve.load(os.path.join(root, rel))  # noqa: E731
        bad, summary, rows = preserve.check(root, load(preserve.BASE), load(preserve.DROPS))
        self.assertEqual(bad, [])
        self.assertEqual(len(rows), len(load(preserve.BASE)['units']))


if __name__ == '__main__':
    unittest.main()

# SPDX-License-Identifier: GPL-2.0
"""skill.py: the skill's structure rules, read from the tree on disk (C12 size, C13 ops coverage)."""
import contextlib
import io
import json
import os
import shutil
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'api-manifest'))
import skill  # noqa: E402

REFS = 'skills/rtl8814au/references'
HEAD = '<!-- generated -->\n# %s\n\nOne line.\n\nParent skill: rtl8814au\n\n'
CAT = {'methods': [{'name': 'driver.identity'}, {'name': 'driver.doctor'}, {'name': 'iface.info'}]}


class Tree(unittest.TestCase):
    def setUp(self):
        self.root = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, self.root)
        os.makedirs(os.path.join(self.root, 'api'))
        with open(os.path.join(self.root, 'api', 'openrpc.json'), 'w') as f:
            json.dump(CAT, f)
        self.put('op-driver.md', HEAD % 'driver ops' + '## driver.identity\n\nx\n\n## driver.doctor\n\ny\n')
        self.put('op-iface.info.md', HEAD % 'iface.info' + 'z\n')
        self.put('op-iface.info-examples.md', HEAD % 'iface.info examples' + 'Example: one\n')

    def put(self, rel, text):
        p = os.path.join(self.root, REFS, rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, 'w') as f:
            f.write(text)

    def run_rule(self, rule):
        with contextlib.redirect_stdout(io.StringIO()) as out:
            rc = skill.main(['--rule', rule, '--root', self.root])
        self.out = out.getvalue()
        return rc


class Size(Tree):
    def test_files_at_the_cap_pass(self):
        self.put('topic.md', HEAD % 'Topic' + 'x\n' * (skill.CAP - 7))
        self.assertEqual(self.run_rule('C12'), 0, self.out)

    def test_a_reference_over_the_cap_fails(self):
        self.put('examples-capture.md', HEAD % 'Capture' + 'x\n' * skill.CAP)
        self.assertEqual(self.run_rule('C12'), 1)
        self.assertIn('%s/examples-capture.md: %d lines, over %d' % (REFS, skill.CAP + 7, skill.CAP), self.out)

    def test_a_last_line_without_newline_counts(self):
        self.put('topic.md', HEAD % 'Topic' + 'x\n' * (skill.CAP - 7) + 'tail')
        self.assertEqual(self.run_rule('C12'), 1)

    def test_no_references_fails(self):
        shutil.rmtree(os.path.join(self.root, REFS))
        self.assertEqual(self.run_rule('C12'), 1)


class Ops(Tree):
    def test_every_op_heads_one_file(self):
        self.assertEqual(self.run_rule('C13'), 0, self.out)
        self.assertIn('3 ops', self.out)

    def test_an_op_no_file_heads(self):
        self.put('op-iface.info.md', HEAD % 'iface info' + 'z\n')
        self.assertEqual(self.run_rule('C13'), 1)
        self.assertIn('iface.info: no op-*.md reference heads it', self.out)

    def test_an_op_in_two_files(self):
        self.put('op-more.md', HEAD % 'more' + '## driver.doctor\n')
        self.assertEqual(self.run_rule('C13'), 1)
        self.assertIn('driver.doctor: heads 2 files (%s/op-driver.md, %s/op-more.md)' % (REFS, REFS), self.out)

    def test_an_op_twice_in_one_file(self):
        self.put('op-driver.md', HEAD % 'driver ops' + '## driver.identity\n\n## driver.identity\n\n## driver.doctor\n')
        self.assertEqual(self.run_rule('C13'), 1)
        self.assertIn('driver.identity: heads 2 files', self.out)

    def test_a_heading_that_names_no_op(self):
        self.put('op-driver.md', HEAD % 'driver ops' + '## driver.identity\n\n## driver.doctor\n\n## driver.reload\n')
        self.assertEqual(self.run_rule('C13'), 1)
        self.assertIn('%s/op-driver.md: heading driver.reload is no op of api/openrpc.json' % REFS, self.out)

    def test_only_op_references_count(self):
        self.put('cli.md', HEAD % 'CLI' + '## driver.identity\n')
        self.put('schema-Doctor.md', HEAD % 'Doctor' + '## driver.doctor\n')
        self.assertEqual(self.run_rule('C13'), 0, self.out)

    def test_headings_inside_code_blocks_do_not_count(self):
        self.put('op-driver.md', HEAD % 'driver ops' + '## driver.identity\n\n```sh\n# driver.doctor\n```\n')
        self.assertEqual(self.run_rule('C13'), 1)
        self.assertIn('driver.doctor: no op-*.md reference heads it', self.out)


if __name__ == '__main__':
    unittest.main()

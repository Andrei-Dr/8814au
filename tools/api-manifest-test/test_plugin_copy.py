# SPDX-License-Identifier: GPL-2.0
"""docs.py: plugin/skills, the agent-host plugin's copy of both skills (rule C6). A plugin is installed by copying
its directory, so it holds files, never links: --write makes the copy, --check names what differs."""
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'api-manifest'))
import docs  # noqa: E402


def put(root, rel, text):
    p = os.path.join(root, rel)
    os.makedirs(os.path.dirname(p), exist_ok=True)
    with open(p, 'w', encoding='utf-8', newline='\n') as f:
        f.write(text)


def get(root, rel):
    with open(os.path.join(root, rel), encoding='utf-8', newline='') as f:
        return f.read()


class PluginCopy(unittest.TestCase):
    def tree(self, plugin=True):
        root = tempfile.mkdtemp()
        self.addCleanup(__import__('shutil').rmtree, root)
        put(root, 'skills/rtl8814au/SKILL.md', 'the sdk entry\n')
        put(root, 'skills/rtl8814au/manifest.json', '{"old": true}\n')
        put(root, 'skills/rtl8814au/references/index.md', 'index\n')
        put(root, 'skills/rtl8814au/references/hand.md', 'by hand\n')
        put(root, 'skills/rtl8814au/references/op-gone.md', 'a generated file nothing makes any more\n')
        put(root, 'skills/rtl8814au-mcp/SKILL.md', 'the mcp entry\n')
        put(root, 'skills/rtl8814au-mcp/manifest.json', '{}\n')
        if plugin:
            put(root, 'plugin/.mcp.json', '{}\n')
        return root

    # what the generator makes now: a new manifest and index; op-gone.md is a stray it deletes
    OUTS = [('docs/API.md', 'api\n'), ('skills/rtl8814au/manifest.json', '{"new": true}\n'),
            ('skills/rtl8814au/references/index.md', 'index, regenerated\n')]
    GONE = ['skills/rtl8814au/references/op-gone.md']

    def copy(self, root):
        return dict(docs.plugin_outputs(root, self.OUTS, self.GONE))

    def test_the_copy_is_every_file_of_both_skills_as_the_generator_leaves_them(self):
        self.assertEqual(self.copy(self.tree()), {
            'plugin/skills/rtl8814au/SKILL.md': 'the sdk entry\n',
            'plugin/skills/rtl8814au/manifest.json': '{"new": true}\n',
            'plugin/skills/rtl8814au/references/index.md': 'index, regenerated\n',
            'plugin/skills/rtl8814au/references/hand.md': 'by hand\n',
            'plugin/skills/rtl8814au-mcp/SKILL.md': 'the mcp entry\n',
            'plugin/skills/rtl8814au-mcp/manifest.json': '{}\n'})

    def test_a_generated_file_the_tree_does_not_hold_yet_is_copied_too(self):
        root = self.tree()
        outs = self.OUTS + [('skills/rtl8814au/references/op-new.md', 'new\n')]
        self.assertEqual(dict(docs.plugin_outputs(root, outs, self.GONE))['plugin/skills/rtl8814au/references/op-new.md'],
                         'new\n')

    def test_a_tree_without_the_plugin_has_no_copy(self):
        root = self.tree(plugin=False)
        self.assertEqual(docs.plugin_outputs(root, self.OUTS, self.GONE), [])
        self.assertEqual(docs.plugin_strays(root, []), [])

    def test_a_file_of_the_copy_that_no_skill_holds_is_a_stray(self):
        root = self.tree()
        outs = docs.plugin_outputs(root, self.OUTS, self.GONE)
        for rel, text in outs:
            put(root, rel, text)
        self.assertEqual(docs.plugin_strays(root, outs), [])
        put(root, 'plugin/skills/rtl8814au/references/op-gone.md', 'left behind\n')
        put(root, 'plugin/skills/other/SKILL.md', 'not a skill of this tree\n')
        self.assertEqual(docs.plugin_strays(root, outs), ['plugin/skills/other/SKILL.md',
                                                          'plugin/skills/rtl8814au/references/op-gone.md'])

    def test_a_link_anywhere_in_the_plugin_is_a_stray_also_where_a_copied_file_belongs(self):
        root = self.tree()
        outs = docs.plugin_outputs(root, self.OUTS, self.GONE)
        os.makedirs(os.path.join(root, 'plugin/skills/rtl8814au'))
        os.symlink('../../skills/rtl8814au-mcp', os.path.join(root, 'plugin/skills/rtl8814au-mcp'))
        os.symlink('../../../skills/rtl8814au/SKILL.md', os.path.join(root, 'plugin/skills/rtl8814au/SKILL.md'))
        os.symlink('.mcp.json', os.path.join(root, 'plugin/also.json'))
        self.assertEqual(docs.plugin_strays(root, outs), ['plugin/also.json', 'plugin/skills/rtl8814au-mcp',
                                                          'plugin/skills/rtl8814au/SKILL.md'])


class WriteAndCheck(unittest.TestCase):
    """main() over a tree whose other outputs are stubbed: only the plugin copy is at stake."""

    def setUp(self):
        self.root = PluginCopy.tree(self)
        outs = [(rel, get(self.root, rel)) for rel in (
            'skills/rtl8814au/SKILL.md', 'skills/rtl8814au/manifest.json', 'skills/rtl8814au/references/index.md')]
        real = docs.outputs
        docs.outputs = lambda root, now=None: (list(outs), [])
        self.addCleanup(setattr, docs, 'outputs', real)
        os.remove(os.path.join(self.root, 'skills/rtl8814au/references/op-gone.md'))

    def run_main(self, how):
        import contextlib
        import io
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            rc = docs.main([how, '--root', self.root])
        return rc, out.getvalue()

    def test_check_names_a_missing_copy_and_write_makes_it(self):
        rc, said = self.run_main('--check')
        self.assertEqual(rc, 1)
        self.assertIn('drift: plugin/skills/rtl8814au/SKILL.md differs', said)
        self.assertEqual(self.run_main('--write')[0], 0)
        self.assertEqual(get(self.root, 'plugin/skills/rtl8814au/references/hand.md'), 'by hand\n')
        self.assertEqual(get(self.root, 'plugin/skills/rtl8814au-mcp/SKILL.md'), 'the mcp entry\n')
        self.assertEqual(self.run_main('--check')[0], 0)

    def test_check_names_a_copy_edited_by_hand(self):
        self.run_main('--write')
        put(self.root, 'plugin/skills/rtl8814au/references/hand.md', 'by another hand\n')
        rc, said = self.run_main('--check')
        self.assertEqual(rc, 1)
        self.assertIn('drift: plugin/skills/rtl8814au/references/hand.md differs', said)

    def test_check_names_a_skill_file_changed_without_the_copy(self):
        self.run_main('--write')
        put(self.root, 'skills/rtl8814au/references/hand.md', 'by hand, edited\n')
        rc, said = self.run_main('--check')
        self.assertEqual(rc, 1)
        self.assertIn('drift: plugin/skills/rtl8814au/references/hand.md differs', said)

    def test_links_are_named_by_check_and_replaced_by_write_without_touching_what_they_point_at(self):
        skills = os.path.join(self.root, 'plugin/skills')
        os.makedirs(skills)
        for n in ('rtl8814au', 'rtl8814au-mcp'):
            os.symlink(os.path.join('..', '..', 'skills', n), os.path.join(skills, n))
        rc, said = self.run_main('--check')
        self.assertEqual(rc, 1)
        self.assertIn('drift: plugin/skills/rtl8814au is a symbolic link', said)
        self.assertIn('drift: plugin/skills/rtl8814au-mcp is a symbolic link', said)
        self.assertEqual(self.run_main('--write')[0], 0)
        for n in ('rtl8814au', 'rtl8814au-mcp'):
            self.assertFalse(os.path.islink(os.path.join(skills, n)))
            self.assertTrue(os.path.isfile(os.path.join(skills, n, 'SKILL.md')))
        self.assertEqual(get(self.root, 'skills/rtl8814au/SKILL.md'), 'the sdk entry\n')
        self.assertEqual(self.run_main('--check')[0], 0)

    def test_write_removes_a_stray_of_the_copy_and_the_directory_it_empties(self):
        self.run_main('--write')
        put(self.root, 'plugin/skills/other/SKILL.md', 'not a skill of this tree\n')
        rc, said = self.run_main('--check')
        self.assertEqual(rc, 1)
        self.assertIn('drift: plugin/skills/other/SKILL.md is not a file of skills/', said)
        self.assertEqual(self.run_main('--write')[0], 0)
        self.assertFalse(os.path.exists(os.path.join(self.root, 'plugin/skills/other')))
        self.assertEqual(self.run_main('--check')[0], 0)


if __name__ == '__main__':
    unittest.main()

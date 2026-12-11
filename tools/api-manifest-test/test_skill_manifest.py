# SPDX-License-Identifier: GPL-2.0
"""docs.py: skills/rtl8814au/manifest.json, the versions and dates of the skill's files (rule C6)."""
import json
import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'api-manifest'))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import docs  # noqa: E402
from test_skill_refs import Root  # noqa: E402


class Manifest(unittest.TestCase):
    NOW = '2026-12-11T05:00:00Z'
    OLD = '2026-12-01T00:00:00Z'

    def tree(self):
        return {'SKILL.md': b'---\nname: rtl8814au\n---\n', 'references/index.md': b'# x\n', 'references/a.md': b'a\n'}

    def test_versions_are_content_hashes_and_the_tree_version_hashes_them(self):
        import hashlib
        m = json.loads(docs.manifest_json(self.tree(), None, self.NOW))
        self.assertEqual(m['skill'], 'rtl8814au')
        self.assertEqual(sorted(m['files']), ['SKILL.md', 'references/a.md', 'references/index.md'])
        self.assertEqual(m['files']['references/a.md'],
                         {'version': hashlib.sha256(b'a\n').hexdigest()[:16], 'updated_at': self.NOW})
        whole = ''.join('%s\0%s\n' % (p, m['files'][p]['version']) for p in sorted(m['files']))
        self.assertEqual(m['version'], hashlib.sha256(whole.encode()).hexdigest()[:16])

    def test_text_is_sorted_pretty_json_with_a_newline(self):
        text = docs.manifest_json(self.tree(), None, self.NOW)
        self.assertTrue(text.endswith('}\n'))
        self.assertEqual(text, json.dumps(json.loads(text), indent=2, sort_keys=True) + '\n')

    def test_updated_at_is_carried_while_the_version_holds(self):
        prev = json.loads(docs.manifest_json(self.tree(), None, self.OLD))
        t = self.tree()
        t['references/a.md'] = b'changed\n'
        m = json.loads(docs.manifest_json(t, prev, self.NOW))
        self.assertEqual(m['files']['SKILL.md']['updated_at'], self.OLD)
        self.assertEqual(m['files']['references/a.md']['updated_at'], self.NOW)

    def test_a_malformed_carried_date_is_not_kept(self):
        prev = json.loads(docs.manifest_json(self.tree(), None, self.OLD))
        prev['files']['SKILL.md']['updated_at'] = 'yesterday'
        self.assertEqual(json.loads(docs.manifest_json(self.tree(), prev, self.NOW))['files']['SKILL.md']['updated_at'],
                         self.NOW)

    def test_the_manifest_never_lists_itself(self):
        t = self.tree()
        t['manifest.json'] = b'{}'
        self.assertNotIn('manifest.json', json.loads(docs.manifest_json(t, None, self.NOW))['files'])


class ManifestWriteCheck(Root):
    def manifest(self):
        with open(os.path.join(self.root, docs.MANIFEST)) as f:
            return json.load(f)

    def test_write_makes_the_manifest_of_every_file_and_check_diffs_it(self):
        self.run_main('--write')
        m = self.manifest()
        self.assertIn('references/op-iface.md', m['files'])
        self.assertIn('references/index.md', m['files'])
        m['files']['references/index.md']['version'] = '0' * 16
        with open(os.path.join(self.root, docs.MANIFEST), 'w') as f:
            json.dump(m, f)
        self.assertEqual(self.run_main('--check'), 1)
        self.assertIn('manifest.json differs', self.out)

    def test_a_hand_edit_of_a_reference_moves_the_manifest(self):
        self.run_main('--write')
        with open(os.path.join(self.root, docs.SKILL_MD), 'w') as f:
            f.write('---\nname: rtl8814au\n---\n\n## Rules\n\n1. Discover first.\n')
        self.assertEqual(self.run_main('--check'), 1)
        self.assertIn('manifest.json differs', self.out)
        self.assertEqual(self.run_main('--write'), 0)
        self.assertIn('SKILL.md', self.manifest()['files'])
        self.assertEqual(self.run_main('--check'), 0)

    def test_check_is_deterministic_across_runs(self):
        self.run_main('--write')
        before = self.manifest()
        self.assertEqual(self.run_main('--write'), 0)
        self.assertEqual(self.manifest(), before)

    def test_a_file_the_manifest_cannot_list_fails(self):
        self.run_main('--write')
        with open(os.path.join(self.root, docs.SKILL_DIR, 'notes.txt'), 'w') as f:
            f.write('x\n')
        self.assertEqual(self.run_main('--check'), 1)
        self.assertIn('skills/rtl8814au/notes.txt: the skill holds only SKILL.md, references/<name>.md and '
                      'manifest.json', self.out)


if __name__ == '__main__':
    unittest.main()

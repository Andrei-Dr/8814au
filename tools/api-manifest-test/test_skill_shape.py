# SPDX-License-Identifier: GPL-2.0
"""skill.py: the skill's shape rules, read from the tree on disk (C14 SKILL.md, C15 headers, C16 reachability,
C17 links, C18 op names, C20 what the MCP entry serves)."""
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

SKILL = 'skills/rtl8814au/'
REFS = SKILL + 'references/'
HEAD = '<!-- SPDX-License-Identifier: MIT -->\n# %s\n\nOne line about it.\n\nParent skill: rtl8814au\n\n'
CAT = {'methods': [{'name': 'driver.identity'}, {'name': 'iface.info'}, {'name': 'monitor.capture'}]}
SKILL_MD = ('---\nname: rtl8814au\ndescription: Drive the adapter.\n---\n\n# rtl8814au\n\n'
            'Rules: run `driver.identity` first.\n\n## References\n\n- `index`: every reference\n'
            '- `envelope`: the answer\n- `cli`: the command line\n')
MCP = 'skills/rtl8814au-mcp/'
MCP_MD = ('---\nname: rtl8814au-mcp\ndescription: Control the adapter with the MCP tools.\n---\n\n# rtl8814au over MCP\n\n'
          'Rules: call `driver.identity` first; `"dry_run": true` in args.\n\n## References\n\n'
          '- `index`: every reference\n- `envelope`: the answer\n')
SERVED = ('SKILL.md', 'references/envelope.md', 'references/index.md', 'references/op-iface.md',
          'references/schema-Ifname.md')


class Tree(unittest.TestCase):
    def setUp(self):
        self.root = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, self.root)
        self.put('api/openrpc.json', json.dumps(CAT))
        self.put('api/pending.json', json.dumps({'pending': [{'requires': {'op': 'monitor.capture'}}]}))
        self.put(SKILL + 'SKILL.md', SKILL_MD)
        self.put(REFS + 'envelope.md', HEAD % 'Envelope' + 'See [the index](index.md) and `iface.info`.\n')
        self.put(REFS + 'op-iface.md', HEAD % 'iface ops' + '## iface.info\n\n[Ifname](schema-Ifname.md)\n')
        self.put(REFS + 'schema-Ifname.md', HEAD % 'Ifname' + '```json\n{}\n```\n')
        self.put(REFS + 'index.md', HEAD % 'rtl8814au references' + '## Topics\n\n- [envelope.md](envelope.md): x\n\n'
                 '## Ops\n\n- [op-iface.md](op-iface.md): x\n\n## Schemas\n\n- [schema-Ifname.md](schema-Ifname.md): x\n')
        self.put(REFS + 'cli.md', HEAD % 'CLI' + 'Run `python -m rtl8814au driver.identity --dry-run`; see '
                 '[envelope](envelope.md).\n')
        self.put(MCP + 'SKILL.md', MCP_MD)
        self.manifest(SERVED)
        self.put('AGENTS.md', '# AGENTS\n\nRead [the skill](skills/rtl8814au/SKILL.md).\n')
        self.put('README.md', '# Driver\n\n## Install the driver\n\nSee [install](#install-the-driver) and '
                 '[the SDK](skills/rtl8814au/references/envelope.md#envelope).\n')

    def put(self, rel, text):
        p = os.path.join(self.root, rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, 'w', encoding='utf-8') as f:
            f.write(text)

    def manifest(self, paths):
        self.put(MCP + 'manifest.json', json.dumps({'skill': 'rtl8814au-mcp', 'version': '0' * 16, 'files': dict(
            (p, {'updated_at': '2026-12-11T00:00:00Z', 'version': '0' * 16}) for p in paths)}))

    def edit(self, rel, old, new):
        p = os.path.join(self.root, rel)
        with open(p, encoding='utf-8') as f:
            text = f.read()
        self.assertIn(old, text)
        with open(p, 'w', encoding='utf-8') as f:
            f.write(text.replace(old, new))

    def run_rule(self, rule):
        with contextlib.redirect_stdout(io.StringIO()) as out:
            rc = skill.main(['--rule', rule, '--root', self.root])
        self.out = out.getvalue()
        return rc

    def test_the_sample_tree_passes_every_rule(self):
        for rule in ('C14', 'C15', 'C16', 'C17', 'C18', 'C20'):
            self.assertEqual(self.run_rule(rule), 0, (rule, self.out))


class SkillMd(Tree):
    def test_over_2048_bytes_fails(self):
        self.edit(SKILL + 'SKILL.md', '- `envelope`', '- `envelope`' + 'x' * 2048)
        self.assertEqual(self.run_rule('C14'), 1)
        self.assertIn('SKILL.md: ', self.out)
        self.assertIn('bytes, over 2048', self.out)

    def test_exactly_2048_bytes_passes(self):
        self.put(SKILL + 'SKILL.md', SKILL_MD + 'x' * (2048 - len(SKILL_MD.encode()) - 1) + '\n')
        self.assertEqual(self.run_rule('C14'), 0, self.out)

    def test_no_frontmatter_fails(self):
        self.edit(SKILL + 'SKILL.md', '---\nname: rtl8814au\n', 'name: rtl8814au\n')
        self.assertEqual(self.run_rule('C14'), 1)
        self.assertIn('frontmatter', self.out)

    def test_a_name_that_is_not_the_directory_fails(self):
        self.edit(SKILL + 'SKILL.md', 'name: rtl8814au', 'name: RTL8814AU')
        self.assertEqual(self.run_rule('C14'), 1)
        self.assertIn("name 'RTL8814AU'", self.out)

    def test_a_description_over_200_characters_fails(self):
        self.edit(SKILL + 'SKILL.md', 'description: Drive the adapter.', 'description: ' + 'd' * 201)
        self.assertEqual(self.run_rule('C14'), 1)
        self.assertIn('description: 201 characters, over 200', self.out)

    def test_a_missing_description_fails(self):
        self.edit(SKILL + 'SKILL.md', 'description: Drive the adapter.\n', '')
        self.assertEqual(self.run_rule('C14'), 1)
        self.assertIn('no description', self.out)


class McpEntry(Tree):
    def test_a_missing_mcp_entry_fails(self):
        os.remove(os.path.join(self.root, MCP + 'SKILL.md'))
        self.assertEqual(self.run_rule('C14'), 1)
        self.assertIn('skills/rtl8814au-mcp/SKILL.md: missing', self.out)

    def test_an_mcp_entry_over_2048_bytes_fails(self):
        self.put(MCP + 'SKILL.md', MCP_MD + 'x' * 2048)
        self.assertEqual(self.run_rule('C14'), 1)
        self.assertIn('skills/rtl8814au-mcp/SKILL.md: ', self.out)
        self.assertIn('bytes, over 2048', self.out)

    def test_the_mcp_entry_names_its_own_directory(self):
        self.edit(MCP + 'SKILL.md', 'name: rtl8814au-mcp', 'name: rtl8814au')
        self.assertEqual(self.run_rule('C14'), 1)
        self.assertIn("frontmatter name 'rtl8814au' is not the skill directory, rtl8814au-mcp", self.out)

    def test_the_mcp_entry_must_name_every_shared_reference(self):
        self.edit(MCP + 'SKILL.md', '- `envelope`: the answer\n', '')
        self.assertEqual(self.run_rule('C16'), 1)
        self.assertIn(REFS + 'envelope.md: the MCP entry does not name it', self.out)

    def test_the_mcp_entry_must_name_the_index(self):
        self.edit(MCP + 'SKILL.md', '- `index`: every reference\n', '')
        self.assertEqual(self.run_rule('C16'), 1)
        self.assertIn('the MCP entry does not name index', self.out)

    def test_the_mcp_entry_naming_an_sdk_only_reference_fails(self):
        self.edit(MCP + 'SKILL.md', '- `envelope`: the answer\n', '- `envelope`: the answer\n- `cli`: x\n')
        self.assertEqual(self.run_rule('C16'), 1)
        self.assertIn('the MCP entry names cli, which is SDK only', self.out)

    def test_the_index_listing_an_sdk_only_reference_fails(self):
        self.edit(REFS + 'index.md', '## Ops', '- [cli.md](cli.md): x\n\n## Ops')
        self.assertEqual(self.run_rule('C16'), 1)
        self.assertIn(REFS + 'cli.md: index.md lists it', self.out)


class Served(Tree):
    def test_a_manifest_listing_an_sdk_only_reference_fails(self):
        self.manifest(SERVED + ('references/cli.md',))
        self.assertEqual(self.run_rule('C20'), 1)
        self.assertIn('lists references/cli.md, which the MCP entry does not serve', self.out)

    def test_a_manifest_missing_a_shared_reference_fails(self):
        self.manifest(SERVED[:-1])
        self.assertEqual(self.run_rule('C20'), 1)
        self.assertIn('does not list references/schema-Ifname.md', self.out)

    def test_an_unlabeled_flag_in_a_shared_reference_fails(self):
        self.edit(REFS + 'envelope.md', 'See [the index]', 'Try `--dry-run`. See [the index]')
        self.assertEqual(self.run_rule('C20'), 1)
        self.assertIn(REFS + 'envelope.md:8: CLI-only syntax outside a CLI label', self.out)

    def test_an_unlabeled_cli_line_in_the_mcp_entry_fails(self):
        self.edit(MCP + 'SKILL.md', 'Rules:', 'Run `python -m rtl8814au driver.identity`. Rules:')
        self.assertEqual(self.run_rule('C20'), 1)
        self.assertIn(MCP + 'SKILL.md:8: CLI-only syntax outside a CLI label', self.out)

    def test_labeled_cli_spellings_pass(self):
        self.edit(REFS + 'envelope.md', 'See [the index]',
                  'Dry-run first (CLI: `--dry-run`, Python `dry_run=True`, MCP `"dry_run": true`).\n\n'
                  'Allow it (CLI `--allow disruptive`, Python `allow=["disruptive"]`).\n\n'
                  'CLI: `python -m rtl8814au iface.info --args \'{"ifname": "wlan0"}\'`\n\nCLI:\n\n```sh\n'
                  'python -m rtl8814au driver.identity --timeout-ms 100\n```\n\nServe it: `python -m rtl8814au mcp`. '
                  '<!-- regenerate with docs.py --write -->\nOn the line after its label, CLI:\n'
                  '`rtl8814au driver.identity --timeout-ms 100`\n\n| Surface | Run |\n|:-|:-|\n'
                  '| CLI | `python -m rtl8814au <op>` |\n\nSee [the index]')
        self.assertEqual(self.run_rule('C20'), 0, self.out)

    def test_the_package_named_without_a_cli_call_passes(self):
        self.edit(REFS + 'envelope.md', 'See [the index]',
                  '`import rtl8814au`, `rtl8814au_do`, rtl8814au://skill, `/proc/net/rtl8814au`, the rtl8814au '
                  'skill, `rtl8814au mcp`. See [the index]')
        self.assertEqual(self.run_rule('C20'), 0, self.out)

    def test_the_word_cli_without_a_colon_is_no_label(self):
        self.edit(REFS + 'envelope.md', 'See [the index]', 'Unlike the CLI, pass `--dry-run` first. See [the index]')
        self.assertEqual(self.run_rule('C20'), 1)
        self.assertIn(REFS + 'envelope.md:8: CLI-only syntax outside a CLI label', self.out)

    def test_a_label_two_lines_up_is_no_label(self):
        self.edit(REFS + 'envelope.md', 'See [the index]', 'CLI:\n\nprose\n`--dry-run`. See [the index]')
        self.assertEqual(self.run_rule('C20'), 1)
        self.assertIn(REFS + 'envelope.md:11: CLI-only syntax outside a CLI label', self.out)

    def test_the_console_script_spelling_fails(self):
        for call in ('rtl8814au driver.identity', 'rtl8814au <op>', 'rtl8814au describe iface.info'):
            self.edit(REFS + 'envelope.md', 'See [the index]', 'Run `%s` first. See [the index]' % call)
            self.assertEqual(self.run_rule('C20'), 1, call)
            self.assertIn(REFS + 'envelope.md:8: CLI-only syntax outside a CLI label', self.out)
            self.edit(REFS + 'envelope.md', 'Run `%s` first. ' % call, '')

    def test_another_surface_named_between_the_label_and_the_flag_fails(self):
        self.edit(REFS + 'envelope.md', 'See [the index]', 'CLI: `x`, Python `--dry-run`. See [the index]')
        self.assertEqual(self.run_rule('C20'), 1)
        self.assertIn('CLI-only syntax outside a CLI label', self.out)

    def test_an_unlabeled_cli_block_fails(self):
        self.edit(REFS + 'envelope.md', 'See [the index]', 'Run:\n\n```sh\npython -m rtl8814au driver.identity\n```\n\n'
                  'See [the index]')
        self.assertEqual(self.run_rule('C20'), 1)
        self.assertIn(REFS + 'envelope.md:11: CLI-only syntax outside a CLI label', self.out)

    def test_a_shared_reference_linking_an_sdk_only_one_fails(self):
        self.edit(REFS + 'envelope.md', 'See [the index](index.md)', 'See [the CLI](cli.md)')
        self.assertEqual(self.run_rule('C20'), 1)
        self.assertIn(REFS + 'envelope.md: link cli.md: the MCP entry does not serve it', self.out)

    def test_an_sdk_only_reference_may_use_the_cli_and_link_anything(self):
        self.edit(REFS + 'cli.md', 'see [envelope](envelope.md)', 'see [install](cli.md) and run `--allow x`')
        self.assertEqual(self.run_rule('C20'), 0, self.out)


class Header(Tree):
    def test_a_reference_without_its_parent_line_fails(self):
        self.edit(REFS + 'envelope.md', 'Parent skill: rtl8814au\n', '')
        self.assertEqual(self.run_rule('C15'), 1)
        self.assertIn(REFS + 'envelope.md: ', self.out)

    def test_a_blank_line_between_comments_and_h1_fails(self):
        self.edit(REFS + 'envelope.md', '-->\n# Envelope', '-->\n\n# Envelope')
        self.assertEqual(self.run_rule('C15'), 1)

    def test_a_heading_as_the_description_fails(self):
        self.edit(REFS + 'envelope.md', 'One line about it.', '## Not a line')
        self.assertEqual(self.run_rule('C15'), 1)


class Reach(Tree):
    def test_a_hand_written_reference_skill_md_does_not_name_fails(self):
        self.put(REFS + 'limits.md', HEAD % 'Limits' + 'x\n')
        self.assertEqual(self.run_rule('C16'), 1)
        self.assertIn(REFS + 'limits.md: SKILL.md does not name it', self.out)

    def test_skill_md_naming_a_missing_reference_fails(self):
        self.edit(SKILL + 'SKILL.md', '- `envelope`: the answer\n', '- `envelope`: the answer\n- `gone`: x\n')
        self.assertEqual(self.run_rule('C16'), 1)
        self.assertIn('SKILL.md names gone, which is no reference', self.out)

    def test_skill_md_must_name_the_index(self):
        self.edit(SKILL + 'SKILL.md', '- `index`: every reference\n', '')
        self.assertEqual(self.run_rule('C16'), 1)
        self.assertIn('SKILL.md does not name index', self.out)

    def test_a_generated_reference_the_index_does_not_list_fails(self):
        self.put(REFS + 'op-driver.md', HEAD % 'driver ops' + '## driver.identity\n')
        self.assertEqual(self.run_rule('C16'), 1)
        self.assertIn(REFS + 'op-driver.md: index.md does not list it', self.out)


class Links(Tree):
    def test_a_dead_file_link_fails(self):
        self.edit(REFS + 'envelope.md', '(index.md)', '(gone.md)')
        self.assertEqual(self.run_rule('C17'), 1)
        self.assertIn(REFS + 'envelope.md: link gone.md: no such file', self.out)

    def test_a_dead_anchor_fails(self):
        self.edit('README.md', '#install-the-driver', '#install-it')
        self.assertEqual(self.run_rule('C17'), 1)
        self.assertIn('README.md: link #install-it: no such anchor', self.out)

    def test_a_dead_anchor_in_another_file_fails(self):
        self.edit('README.md', 'envelope.md#envelope', 'envelope.md#nope')
        self.assertEqual(self.run_rule('C17'), 1)
        self.assertIn('no such anchor in skills/rtl8814au/references/envelope.md', self.out)

    def test_external_links_code_and_explicit_anchors_are_fine(self):
        self.put('docs/a.md', '# A\n\n<a id="here"></a>\n\n[web](https://example.com) [mail](mailto:x@example.com)\n'
                 '`[not](a-link.md)`\n\n```\n[not](either.md)\n```\n\n[here](#here) [top](#a)\n')
        self.assertEqual(self.run_rule('C17'), 0, self.out)

    def test_github_slugs_drop_punctuation_and_number_duplicates(self):
        self.put('docs/b.md', '# B\n\n## The engine: `c_extension`, and more\n\n## Twice\n\n## Twice\n\n'
                 '[x](#the-engine-c_extension-and-more) [y](#twice-1)\n')
        self.assertEqual(self.run_rule('C17'), 0, self.out)

    def test_a_dead_link_in_a_new_docs_file_fails(self):
        self.put('docs/c.md', '# C\n\n[x](../nowhere.md)\n')
        self.assertEqual(self.run_rule('C17'), 1)
        self.assertIn('docs/c.md: link ../nowhere.md: no such file', self.out)


class OpNames(Tree):
    def test_an_op_the_catalog_does_not_have_fails(self):
        self.edit(REFS + 'envelope.md', '`iface.info`', '`iface.set_power_save`')
        self.assertEqual(self.run_rule('C18'), 1)
        self.assertIn(REFS + 'envelope.md: iface.set_power_save is no op of api/openrpc.json', self.out)

    def test_skill_md_and_agents_md_are_read_too(self):
        self.edit(SKILL + 'SKILL.md', '`driver.identity`', '`driver.reload`')
        self.edit('AGENTS.md', 'Read', 'Run `iface.scan`, then read')
        self.assertEqual(self.run_rule('C18'), 1)
        self.assertIn('SKILL.md: driver.reload', self.out)
        self.assertIn('AGENTS.md: iface.scan', self.out)

    def test_file_names_and_other_namespaces_are_not_op_names(self):
        self.edit(REFS + 'envelope.md', '`iface.info`', '`iface.info`, `manifest.json`, `rtl8814au.call`, `x.y`')
        self.put('api/openrpc.json', json.dumps({'methods': CAT['methods'] + [{'name': 'manifest.get'}]}))
        self.assertEqual(self.run_rule('C18'), 0, self.out)

    def test_a_pending_op_outside_the_catalog_passes(self):
        self.put('api/pending.json', json.dumps({'pending': [{'requires': {'op': 'iface.scan'}}]}))
        self.edit(REFS + 'envelope.md', '`iface.info`', '`iface.scan`')
        self.assertEqual(self.run_rule('C18'), 0, self.out)

    def test_generated_references_are_not_read(self):
        self.edit(REFS + 'op-iface.md', '[Ifname]', '`iface.bogus` [Ifname]')
        self.assertEqual(self.run_rule('C18'), 0, self.out)


if __name__ == '__main__':
    unittest.main()

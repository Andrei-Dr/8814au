# SPDX-License-Identifier: GPL-2.0
"""docs.py: docs/API.md and the generated blocks (the skill's op and error tables, AGENTS.md's rules) come from
api/openrpc.json and SKILL.md (rule C6)."""
import contextlib
import copy
import io
import json
import os
import shutil
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'api-manifest'))
import docs  # noqa: E402


def method(name, safety='read', privilege='none', errors=(), **extra):
    m = {
        'name': name,
        'summary': 'Summary of %s.' % name,
        'params': [{'name': 'ifname', 'required': True, 'schema': {'$ref': '#/components/schemas/Ifname'}}],
        'result': {'name': 'out', 'schema': {'type': 'object'}},
        'errors': [{'code': c, 'message': n} for c, n in errors],
        'x-transport': [{'kind': 'sysfs', 'paths': ['/sys/module/8814au/version']}],
        'x-privilege': privilege,
        'x-safety': safety,
        'x-idempotent': True,
        'x-requires': [],
        'x-since': '1.0',
        'x-conformance': name.replace('.', '_'),
    }
    m.update(extra)
    return m


GEN = docs.source_text([], [])

CATALOG = {
    'openrpc': '1.3.2',
    'info': {'title': 'rtl8814au control API', 'version': '1.0', 'description': 'The catalog.'},
    'x-envelope': {'ok': '{ok: true, op, result}', 'error': '{ok: false, op, error: {code}}'},
    'x-error-codes': {
        'not_found': {'meaning': 'the interface does not exist', 'hint': 'run iface.list', 'retryable': False},
        'busy': {'meaning': 'the kernel answered EBUSY', 'hint': 'delete the other monitor vif', 'retryable': True},
        'timeout': {'meaning': 'the op did not finish', 'hint': 'raise timeout_ms', 'retryable': True},
        'wrong_state': {'meaning': 'a precondition does not hold', 'hint': 'run the op it names', 'retryable': False},
    },
    'methods': [
        method('iface.info', errors=[(1, 'not_found')]),
        method('iface.set_channel', safety='reversible', privilege='CAP_NET_ADMIN',
               errors=[(1, 'not_found'), (6, 'busy'), (11, 'wrong_state')],
               params=[{'name': 'ifname', 'required': True, 'schema': {'$ref': '#/components/schemas/Ifname'}},
                       {'name': 'freq', 'required': True, 'schema': {'type': 'integer'}}],
               examples=[{'description': GEN, 'name': 'channel 36',
                          'params': [{'name': 'ifname', 'value': 'wlan1'}, {'name': 'freq', 'value': 5180}],
                          'result': {'name': 'channel', 'value': {'freq': 5180}}},
                         {'description': GEN, 'name': 'on a station interface',
                          'params': [{'name': 'ifname', 'value': 'wlan1'}, {'name': 'freq', 'value': 5180}],
                          'x-error': {'code': 'wrong_state', 'hint': 'make it a monitor with iface.set_type'}}],
               **{'x-preconditions': [{'iface_type': 'monitor', 'fixed_by': 'iface.set_type'}]}),
        method('iface.set_type', safety='disruptive', privilege='CAP_NET_ADMIN'),
        method('monitor.capture', params=[
            {'name': 'ifname', 'required': True, 'schema': {'$ref': '#/components/schemas/Ifname'}},
            {'name': 'duration_ms', 'required': False, 'schema': {'type': 'integer'}},
            {'name': 'max_frames', 'required': False, 'schema': {'type': 'integer'}}],
            examples=[{'description': GEN, 'name': 'ten frames', 'params': [{'name': 'ifname', 'value': 'wlan1'},
                                                        {'name': 'max_frames', 'value': 10}],
                       'result': {'name': 'out', 'value': {}}}],
            **{'x-params-any-of': [['duration_ms', 'max_frames']]}),
        method('iface.del', safety='disruptive', privilege='CAP_NET_ADMIN',
               examples=[{'description': GEN, 'name': 'gone', 'params': [{'name': 'ifname', 'value': 'mon0'}],
                          'result': {'name': 'out', 'value': {}}}]),
    ],
    'components': {'schemas': {'Ifname': {'type': 'string', 'pattern': '^[a-z0-9]{1,15}$'}}},
}

AGENTS = '# AGENTS\n\nprose before\n\n<!-- rules:begin -->\nstale rules\n<!-- rules:end -->\n\nprose between\n'
# A text with blocks, for splice().
BLOCKED = ('# AGENTS\n\nprose before\n\n<!-- ops:begin -->\nstale\n<!-- ops:end -->\n\nprose between\n\n'
           '<!-- errors:begin -->\n<!-- errors:end -->\n\nprose after\n')
STALE_TABLE = 'Stale lead-in:\n\n| Surface | Run | Entry |\n|:-|:-|:-|\n| Stale | row | here |\n'
SKILL_MD = ('---\nname: rtl8814au\ndescription: Drive it.\n---\n\n# rtl8814au\n\n' + STALE_TABLE +
            '\nThe CLI runs one op.\n\n## Rules\n\nStale rules.\n\n## References\n\n- `index`: all\n')
MCP_MD = SKILL_MD.replace('name: rtl8814au\n', 'name: rtl8814au-mcp\n')
ENTRIES = {'surfaces': {'intro': 'One API, three surfaces:',
                        'rows': [['CLI', '`python -m rtl8814au <op>`'], ['MCP server', '`python -m rtl8814au mcp`']]},
           'rules': [{'both': 'Discover first.'},
                     {'sdk': 'Dry-run first (`--dry-run`).', 'mcp': 'Dry-run first (`"dry_run": true`).'}]}
TABLE = ('One API, three surfaces:\n\n| Surface | Run |\n|:-|:-|\n| CLI | `python -m rtl8814au <op>` |\n'
         '| MCP server | `python -m rtl8814au mcp` |')
OPERATIONS = ('<!-- SPDX-License-Identifier: MIT -->\n# Operations\n\nEvery op in one table.\n\nParent skill: rtl8814au\n\n'
              '<!-- ops:begin -->\n<!-- ops:end -->\n')
ERRORS = ('<!-- SPDX-License-Identifier: MIT -->\n# Error codes\n\nEvery code.\n\nParent skill: rtl8814au\n\n'
          '<!-- errors:begin -->\n<!-- errors:end -->\n\nprose after the table\n')


class Render(unittest.TestCase):
    def test_api_md_names_every_op_and_schema(self):
        text = docs.api_md(CATALOG)
        for name in ('iface.info', 'iface.set_channel'):
            self.assertIn('\n### %s\n' % name, text)
        self.assertIn('\n### Ifname\n', text)

    def test_api_md_is_deterministic(self):
        self.assertEqual(docs.api_md(CATALOG), docs.api_md(copy.deepcopy(CATALOG)))

    def test_op_table_has_one_row_per_method_in_catalog_order(self):
        rows = [l for l in docs.op_table(CATALOG).splitlines() if l.startswith('| `')]
        self.assertEqual([r.split('`')[1] for r in rows], ['iface.info', 'iface.set_channel', 'iface.set_type', 'monitor.capture', 'iface.del'])
        self.assertIn('reversible', rows[1])
        self.assertIn('CAP_NET_ADMIN', rows[1])

    def test_error_table_lists_every_code_even_those_no_method_names(self):
        rows = [l for l in docs.error_table(CATALOG).splitlines() if l.startswith('| `')]
        self.assertEqual([r.split('`')[1] for r in rows], ['not_found', 'busy', 'timeout', 'wrong_state'])
        self.assertIn('raise timeout_ms', rows[2])
        self.assertTrue(rows[1].rstrip().endswith('| yes |'))
        self.assertTrue(rows[0].rstrip().endswith('| no |'))

    def test_pipe_in_a_summary_is_escaped(self):
        c = copy.deepcopy(CATALOG)
        c['methods'][0]['summary'] = 'a | b'
        self.assertIn('a \\| b', docs.op_table(c))

    def test_example_renders_cli_line_and_result(self):
        text = docs.api_md(CATALOG)
        self.assertIn('python -m rtl8814au iface.set_channel --args \'{"freq": 5180, "ifname": "wlan1"}\'', text)
        self.assertIn('"freq": 5180', text)

    def test_a_parameter_says_who_decides_its_values(self):
        c = copy.deepcopy(CATALOG)
        c['methods'][1]['params'][1]['schema'] = {'type': 'integer', 'x-live': 'the frequencies it lists now'}
        self.assertIn('| `freq` | yes | `{"type": "integer", "x-live": "the frequencies it lists now"}` | '
                      'valid values: the frequencies it lists now |', docs.api_md(c))

    def test_example_says_where_its_values_come_from(self):
        text = docs.api_md(CATALOG)
        self.assertIn('Example: channel 36\n\n' + GEN + '\n\nOp `', text)

    def test_param_ref_names_its_schema(self):
        self.assertIn('[Ifname](#ifname)', docs.api_md(CATALOG))

    def test_the_catalogs_method_fields_are_rendered(self):
        c = copy.deepcopy(CATALOG)
        c['methods'][1].update({'description': 'Why it reads as it does.', 'x-effects': ['file'],
                                'x-previous': {'$ref': '#/components/schemas/Ifname'}})
        text = docs.api_md(c)
        self.assertIn('Why it reads as it does.', text)
        self.assertIn('| Effects | `file` |', text)
        self.assertIn('What it replaced (`previous`): [Ifname](#ifname)', text)


class Requires(unittest.TestCase):
    def test_a_requirement_with_a_role_condition_reads_as_text(self):
        self.assertEqual(docs.requires_text({'monitor_flag': 'FCSFAIL', 'when': {'iface_role': 'vif'}}),
                         '`{"monitor_flag": "FCSFAIL"}` when the target is the monitor vif')

    def test_a_requirement_with_a_param_condition(self):
        self.assertEqual(docs.requires_text({'monitor_flag': 'FCSFAIL', 'when': {'param': 'flags', 'contains': 'fcsfail'}}),
                         '`{"monitor_flag": "FCSFAIL"}` when `{"contains": "fcsfail", "param": "flags"}`')

    def test_a_plain_requirement(self):
        self.assertEqual(docs.requires_text({'cmd': 'NL80211_CMD_SET_CHANNEL'}), '`{"cmd": "NL80211_CMD_SET_CHANNEL"}`')


class Examples(unittest.TestCase):
    def test_refusal_example_renders_its_code_and_hint(self):
        text = docs.api_md(CATALOG)
        self.assertIn('"code": "wrong_state"', text)
        self.assertIn('make it a monitor with iface.set_type', text)

    def test_cli_line_of_a_disruptive_op_carries_allow(self):
        self.assertIn("CLI: `python -m rtl8814au iface.del --allow disruptive --args '{\"ifname\": \"mon0\"}'`",
                      docs.api_md(CATALOG))

    def test_a_secret_goes_on_the_cli_line_as_the_env_flag_never_as_a_value(self):
        line = docs.cli_line('iface.set_channel', [{'name': 'ifname', 'value': 'wlan1'},
                                                   {'name': 'passphrase', 'value': 'seven words here'}],
                             'read', ['passphrase'])
        self.assertEqual(line, "python -m rtl8814au iface.set_channel --passphrase-env PASSPHRASE "
                               "--args '{\"ifname\": \"wlan1\"}'")

    def test_an_example_with_a_secret_publishes_the_env_form_and_keeps_the_value_in_the_call(self):
        c = copy.deepcopy(CATALOG)
        c['methods'][1]['params'].append({'name': 'passphrase', 'x-secret': True,
                                          'schema': {'type': 'string'}})
        c['methods'][1]['examples'][0]['params'].append({'name': 'passphrase', 'value': 'seven words here'})
        text = docs.api_md(c)
        self.assertIn("CLI: `python -m rtl8814au iface.set_channel --passphrase-env PASSPHRASE "
                      "--args '{\"freq\": 5180, \"ifname\": \"wlan1\"}'`", text)
        # the surface-neutral call keeps the passphrase field (the value the example answers with)
        self.assertIn('"passphrase": "seven words here"', text)

    def test_an_example_names_the_op_its_args_and_allow_before_the_cli_spelling(self):
        text = docs.api_md(CATALOG)
        call = 'Op `iface.del`, args `{"ifname": "mon0"}`, allow `disruptive`.'
        self.assertIn(call + "\n\nCLI: `python -m rtl8814au iface.del --allow disruptive", text)
        self.assertNotIn('```sh', text)

    def test_a_read_example_names_no_allow(self):
        self.assertEqual(docs.call_text('iface.info', [{'name': 'ifname', 'value': 'wlan0'}]),
                         'Op `iface.info`, args `{"ifname": "wlan0"}`.')


class FailClosed(unittest.TestCase):
    def bad(self, mutate, want):
        c = copy.deepcopy(CATALOG)
        mutate(c)
        with self.assertRaises(docs.DocsError) as e:
            docs.api_md(c)
        self.assertIn(want, str(e.exception))

    def test_unknown_method_key(self):
        self.bad(lambda c: c['methods'][0].__setitem__('x-new', 1), 'x-new')

    def test_missing_x_field(self):
        self.bad(lambda c: c['methods'][0].pop('x-safety'), 'x-safety')

    def test_unknown_safety_class(self):
        self.bad(lambda c: c['methods'][0].__setitem__('x-safety', 'dangerous'), 'dangerous')

    def test_error_name_not_in_x_error_codes(self):
        self.bad(lambda c: c['methods'][0]['errors'].append({'code': 9, 'message': 'drift'}), 'drift')

    def test_one_name_two_numbers(self):
        self.bad(lambda c: c['methods'][1]['errors'].__setitem__(0, {'code': 7, 'message': 'not_found'}),
                 'not_found')

    def test_error_code_without_hint(self):
        self.bad(lambda c: c['x-error-codes']['busy'].pop('hint'), 'hint')

    def test_error_code_without_retryable(self):
        self.bad(lambda c: c['x-error-codes']['busy'].pop('retryable'), 'retryable')

    def test_example_with_an_unknown_parameter(self):
        self.bad(lambda c: c['methods'][1]['examples'][0]['params'].append({'name': 'bogus', 'value': 1}),
                 'unknown parameter bogus')

    def test_example_result_against_the_result_schema(self):
        def m(c):
            c['methods'][1]['result']['schema'] = {'type': 'object', 'required': ['freq', 'width']}
        self.bad(m, "missing 'width'")

    def test_example_with_result_and_error(self):
        self.bad(lambda c: c['methods'][1]['examples'][1].__setitem__('result', {'name': 'x', 'value': {}}),
                 'exactly one of result and x-error')

    def test_example_error_code_the_method_does_not_declare(self):
        self.bad(lambda c: c['methods'][1]['examples'][1]['x-error'].__setitem__('code', 'timeout'),
                 'does not declare timeout')

    def test_precondition_refusal_the_method_does_not_declare(self):
        def m(c):
            c['methods'][1]['errors'] = [e for e in c['methods'][1]['errors'] if e['message'] != 'wrong_state']
        self.bad(m, 'wrong_state')

    def test_precondition_refusal_with_another_code(self):
        def m(c):
            c['methods'][1]['examples'][1]['x-error']['code'] = 'not_found'
        self.bad(m, 'wrong_state')

    def test_precondition_without_fixed_by(self):
        self.bad(lambda c: c['methods'][1]['x-preconditions'][0].pop('fixed_by'), 'fixed_by')

    def test_fixed_by_names_no_op(self):
        self.bad(lambda c: c['methods'][1]['x-preconditions'][0].__setitem__('fixed_by', 'iface.set_tpye'),
                 'iface.set_tpye')

    def test_precondition_shown_in_api_md(self):
        self.assertIn('| Precondition | `{"fixed_by": "iface.set_type", "iface_type": "monitor"}` |', docs.api_md(CATALOG))

    def test_monitor_only_op_without_a_refusal_example(self):
        self.bad(lambda c: c['methods'][1]['examples'].pop(1), 'iface.set_type')

    def test_refusal_hint_that_does_not_name_set_type(self):
        self.bad(lambda c: c['methods'][1]['examples'][1]['x-error'].__setitem__('hint', 'make it a monitor'),
                 'iface.set_type')

    def test_dangling_ref(self):
        self.bad(lambda c: c['components']['schemas'].pop('Ifname'), 'Ifname')


class AnyOf(unittest.TestCase):
    def test_api_md_names_the_group(self):
        self.assertIn('Give at least one of `duration_ms`, `max_frames`.', docs.api_md(CATALOG))

    def test_a_call_without_any_of_the_group(self):
        p = docs.call_problems(CATALOG, 'x.md', "python -m rtl8814au monitor.capture --args '{\"ifname\": \"wlan1\"}'\n")
        self.assertEqual(len(p), 1)
        self.assertIn('give at least one of duration_ms, max_frames', p[0])

    def test_an_example_without_any_of_the_group(self):
        c = copy.deepcopy(CATALOG)
        c['methods'][3]['examples'][0]['params'].pop()
        with self.assertRaises(docs.DocsError) as e:
            docs.api_md(c)
        self.assertIn('give at least one of', str(e.exception))

    def test_a_group_member_that_is_no_param(self):
        c = copy.deepcopy(CATALOG)
        c['methods'][3]['x-params-any-of'] = [['duration_ms', 'max_bytes']]
        with self.assertRaises(docs.DocsError) as e:
            docs.api_md(c)
        self.assertIn('max_bytes', str(e.exception))


class ExampleSources(unittest.TestCase):
    """Every catalog example is a run over the recorded adapter (python/tests/catalog_examples.py), named in its
    description; an op the SDK does not implement yet keeps hand-written examples until it lands."""
    FX = {'get_wiphy_split.json', 'get_interface.json'}
    OWED = {'files', 'link_state'}

    def problems(self, description, op='iface.set_channel', pending=()):
        c = copy.deepcopy(CATALOG)
        m = [x for x in c['methods'] if x['name'] == op][0]
        for ex in m['examples']:
            if description is None:
                ex.pop('description', None)
            else:
                ex['description'] = description
        return docs.source_problems(c, list(pending), self.FX, self.OWED)

    def test_generated_examples_naming_recordings_that_exist_pass(self):
        self.assertEqual(self.problems(docs.source_text(['get_interface.json', 'get_wiphy_split.json'],
                                                        ['files', 'link_state'])), [])

    def test_a_recording_in_a_state_directory(self):
        self.FX = self.FX | {'station_up/get_interface.json'}
        self.assertEqual(self.problems(docs.source_text(['station_up/get_interface.json'], [])), [])
        self.assertIn('with_vif/get_interface.json',
                      self.problems(docs.source_text(['with_vif/get_interface.json'], []))[0])

    def test_the_fixtures_are_listed_with_their_state_directory(self):
        d = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, d)
        os.makedirs(os.path.join(d, 'station_up'))
        for rel in ('get_wiphy.json', 'station_up/get_interface.json', 'station_up/notes.txt'):
            open(os.path.join(d, rel), 'w').close()
        self.assertEqual(docs.fixture_files(d), {'get_wiphy.json', 'station_up/get_interface.json'})

    def test_the_description_is_the_generators_whole_text(self):
        self.assertTrue(self.problems(docs.GENERATED + '. Hand typed.'))
        self.assertTrue(self.problems(docs.source_text(['get_interface.json'], []) + ' And more.'))

    def test_a_modeled_answer_that_owed_json_does_not_list_fails(self):
        p = self.problems(docs.source_text(['get_interface.json'], ['invented']))
        self.assertIn('invented', p[0])

    def test_an_example_typed_by_hand_fails(self):
        p = self.problems(None)
        self.assertEqual(len(p), 2)
        self.assertIn('catalog_examples.py --write', p[0])

    def test_a_recording_that_does_not_exist_fails(self):
        p = self.problems(docs.source_text(['get_scan.json'], []))
        self.assertIn('get_scan.json', p[0])

    def test_a_pending_op_keeps_hand_written_examples(self):
        self.assertEqual(self.problems(docs.WRITTEN % 'monitor.capture', op='monitor.capture',
                                       pending=['monitor.capture']), [])

    def test_hand_written_examples_of_an_op_that_landed_fail(self):
        self.assertIn('monitor.capture', self.problems(docs.WRITTEN % 'monitor.capture', op='monitor.capture')[0])

    def test_a_pending_op_without_the_hand_written_note_fails(self):
        self.assertTrue(self.problems(GEN, op='monitor.capture', pending=['monitor.capture']))


class OptionDefaults(unittest.TestCase):
    """docs/options.md's option table: each row of a module parameter starts its Default cell with the default
    api/params.json generates from the driver source (8814au.conf), so a changed default cannot leave it behind."""
    PARAMS = {'params': [{'name': 'rtw_led_ctrl', 'default': '1'}, {'name': 'rtw_channel_plan', 'default': '0xFF'}]}

    def problems(self, text):
        return docs.option_default_problems(self.PARAMS, 'docs/options.md', text)

    def test_rows_that_match_pass(self):
        self.assertEqual(self.problems('| `rtw_led_ctrl` | 1 | LED |\n| `rtw_channel_plan` | 0xFF (not set) | plan |\n'
                                       '| `iw dev <if> set txpower auto` | auto | not a module option |\n'), [])

    def test_a_default_the_source_does_not_have(self):
        p = self.problems('| `rtw_led_ctrl` | 2 | LED |\n')
        self.assertEqual(len(p), 1)
        self.assertIn('docs/options.md:1: rtw_led_ctrl', p[0])
        self.assertIn("api/params.json says 1", p[0])

    def test_a_row_of_a_parameter_the_source_does_not_have(self):
        self.assertIn('rtw_gone', self.problems('| `rtw_gone` | 0 | removed |\n')[0])


class Splice(unittest.TestCase):
    def test_replaces_only_between_markers(self):
        out = docs.splice(BLOCKED, 'ops', 'NEW\n')
        self.assertIn('<!-- ops:begin -->\nNEW\n<!-- ops:end -->', out)
        self.assertNotIn('stale', out)
        self.assertTrue(out.startswith('# AGENTS\n\nprose before\n'))
        self.assertTrue(out.endswith('prose after\n'))

    def test_missing_marker_fails_naming_the_file(self):
        with self.assertRaises(docs.DocsError) as e:
            docs.splice(BLOCKED.replace('<!-- ops:end -->\n', ''), 'ops', 'x\n', 'x/operations.md')
        self.assertIn('x/operations.md: the block ops needs one', str(e.exception))

    def test_twice_marked_block_fails(self):
        with self.assertRaises(docs.DocsError):
            docs.splice(BLOCKED + '<!-- ops:begin -->\n<!-- ops:end -->\n', 'ops', 'x\n')


class HandWrittenCalls(unittest.TestCase):
    def problems(self, text):
        return docs.call_problems(CATALOG, 'x.md', text)

    def test_good_cli_and_python_calls_pass(self):
        self.assertEqual(self.problems(
            "python -m rtl8814au iface.info --args '{\"ifname\": \"wlan1\"}'\n"
            'r = rtl8814au.call("iface.info", {"ifname": "wlan1"})\n'
            'python -m rtl8814au ops --available\n'), [])

    def test_unknown_op(self):
        p = self.problems("python -m rtl8814au iface.inf0 --args '{\"ifname\": \"wlan1\"}'\n")
        self.assertEqual(len(p), 1)
        self.assertIn('x.md:1', p[0])
        self.assertIn('iface.inf0', p[0])

    def test_unknown_parameter(self):
        p = self.problems("python -m rtl8814au iface.info --args '{\"ifname\": \"wlan1\", \"type\": 1}'\n")
        self.assertIn('type', p[0])

    def test_missing_required_parameter(self):
        p = self.problems('python -m rtl8814au iface.info\n')
        self.assertIn('ifname', p[0])

    def test_value_against_its_schema(self):
        p = self.problems('x = rtl8814au.call("iface.info", {"ifname": "WLAN 1"})\n')
        self.assertIn('pattern', p[0])

    def test_disruptive_op_without_allow(self):
        p = self.problems("python -m rtl8814au iface.del --args '{\"ifname\": \"mon0\"}'\n")
        self.assertEqual(len(p), 1)
        self.assertIn('--allow disruptive', p[0])

    def test_disruptive_op_with_allow_or_dry_run(self):
        self.assertEqual(self.problems(
            "python -m rtl8814au iface.del --allow disruptive --args '{\"ifname\": \"mon0\"}'\n"
            "python -m rtl8814au iface.del --dry-run --timeout-ms 2000 --args '{\"ifname\": \"mon0\"}'\n"
            'rtl8814au.call("iface.del", {"ifname": "mon0"}, allow=["disruptive"])\n'), [])

    def test_python_disruptive_call_without_allow(self):
        p = self.problems('rtl8814au.call("iface.del", {"ifname": "mon0"})\n')
        self.assertIn('allow=', p[0])

    def test_flag_with_a_value_before_args(self):
        p = self.problems("python -m rtl8814au iface.info --timeout-ms 2000 --args '{\"ifname\": \"wlan1\", \"x\": 1}'\n")
        self.assertIn('unknown parameter x', p[0])

    def test_args_that_are_not_json(self):
        p = self.problems("python -m rtl8814au iface.info --args '{ifname: wlan1}'\n")
        self.assertIn('JSON', p[0])

    # A value the reader takes from the adapter (decision 44) is written as a shell or Python variable: the
    # parameter names are still checked, the value is not.
    def test_parameter_flags_with_shell_variables_pass(self):
        self.assertEqual(self.problems(
            'python -m rtl8814au iface.set_channel --dry-run --ifname wlan1 --freq "$FREQ"\n'), [])

    def test_a_neutral_call_with_a_parameter_the_op_does_not_have(self):
        p = self.problems('- op `iface.del`, args `{"ifname": "mon0", "type": "monitor"}`, allow `disruptive`;\n')
        self.assertEqual(p, ['x.md:1: iface.del: unknown parameter type'])

    def test_a_neutral_call_as_written_passes(self):
        self.assertEqual(self.problems('Op `iface.del`, args `{"ifname": "mon0"}`, allow `disruptive`.\n'), [])

    def test_a_neutral_call_of_a_guarded_op_needs_its_allow_or_a_dry_run(self):
        p = self.problems('Op `iface.del`, args `{"ifname": "mon0"}`.\n')
        self.assertEqual(p, ['x.md:1: iface.del is disruptive: it needs allow `disruptive` (or a dry run)'])
        self.assertEqual(self.problems('Op `iface.del`, args `{"ifname": "mon0"}`, first as a dry run.\n'), [])

    def test_a_neutral_call_value_in_upper_case_is_the_readers(self):
        self.assertEqual(self.problems('Op `iface.set_channel`, args `{"ifname": "wlan1", "freq": FREQ}`.\n'), [])
        p = self.problems('Op `iface.set_channel`, args `{"ifname": "wlan1", "frequency": FREQ}`.\n')
        self.assertIn('x.md:1: iface.set_channel: unknown parameter frequency', p)

    def test_a_neutral_call_may_wrap_and_counts_from_its_op(self):
        p = self.problems('Intro.\nThen op `iface.info`, args\n`{"ifname": "WLAN 1"}`.\n')
        self.assertEqual(len(p), 1)
        self.assertTrue(p[0].startswith('x.md:2: iface.info: '), p)

    def test_a_neutral_mention_without_args_is_not_a_call(self):
        self.assertEqual(self.problems('The hint names op `iface.set_type`.\n'), [])

    def test_a_parameter_flag_the_op_does_not_have(self):
        p = self.problems('python -m rtl8814au iface.set_channel --dry-run --ifname wlan1 --freq "$F" --band 5\n')
        self.assertEqual(len(p), 1)
        self.assertIn('unknown parameter band', p[0])

    def test_a_literal_flag_value_against_its_schema(self):
        p = self.problems('python -m rtl8814au iface.info --ifname "WLAN 1"\n')
        self.assertIn('pattern', p[0])

    def test_flags_and_args_together(self):
        p = self.problems("python -m rtl8814au iface.info --ifname wlan1 --args '{\"ifname\": \"wlan1\"}'\n")
        self.assertIn('not both', p[0])

    def test_a_variable_inside_cli_args_is_not_json(self):
        p = self.problems("python -m rtl8814au iface.set_channel --dry-run --args '{\"ifname\": \"wlan1\", \"freq\": f}'\n")
        self.assertIn('JSON', p[0])

    def test_flags_after_args_are_read_too(self):
        p = self.problems("python -m rtl8814au iface.info --args '{\"ifname\": \"wlan1\"}' --ifname wlan1\n")
        self.assertIn('not both', p[0])
        self.assertEqual(self.problems(
            "python -m rtl8814au iface.del --args '{\"ifname\": \"mon0\"}' --allow disruptive\n"), [])

    def test_flag_values_as_the_command_line_reads_them(self):
        cat = copy.deepcopy(CATALOG)
        cat['methods'][0]['params'].append({'name': 'names', 'required': False,
                                            'schema': {'type': 'array', 'items': {'type': 'string'}}})
        self.assertEqual(docs.cli_flags(cat, 'iface.info', ' --names a,b --names c')[0], {'names': ['a', 'b', 'c']})
        self.assertEqual(docs.flag_value(cat, {'enum': [1, 2]}, '2'), 2)
        self.assertEqual(docs.flag_value(cat, {'enum': [True, False]}, 'true'), True)
        self.assertEqual(docs.cli_flags(cat, 'iface.info', " --ifname 'wlan1'")[0], {'ifname': 'wlan1'})

    def test_inline_code_around_a_command_line(self):
        self.assertEqual(self.problems('Run `python -m rtl8814au iface.info --ifname wlan1`.\n'), [])

    def test_python_call_forms(self):
        p = self.problems("rtl8814au.call('iface.info', {'nme': 'x'})\n")
        self.assertIn('unknown parameter nme', p[0])
        self.assertEqual(self.problems('rtl8814au.call("iface.info", {"ifname": prefix + "1"})\n'), [])
        self.assertEqual(self.problems('rtl8814au.call("iface.del", {"ifname": "mon0"}, allow=ALLOW)\n'), [])

    def test_python_call_with_variables_checks_the_names(self):
        self.assertEqual(self.problems(
            'rtl8814au.call("iface.set_channel", {"ifname": "wlan1", "freq": freq}, dry_run=True)\n'), [])
        p = self.problems('rtl8814au.call("iface.set_channel", {"ifname": "wlan1", "frequency": freq}, '
                          'dry_run=True)\n')
        self.assertIn('unknown parameter frequency', p[0])


class InstallLines(unittest.TestCase):
    def test_the_three_supported_forms_pass(self):
        self.assertEqual(docs.install_problems('x.md', (
            'pip install "git+https://github.com/Andrei-Dr/8814au.git"\n'
            '~/.venvs/r/bin/pip install "git+https://github.com/Andrei-Dr/8814au.git@v1.0.0"\n'
            'pip install rtl8814au --find-links https://github.com/Andrei-Dr/8814au/releases/expanded_assets/v1.0.0\n'
            'pip install -e .\n'
            'pip install "git+https://github.com/Andrei-Dr/8814au.git"   # or @v<version> to pin\n')), [])

    def test_the_old_subdirectory_form_fails(self):
        p = docs.install_problems('x.md', 'pip install "rtl8814au @ git+https://github.com/Andrei-Dr/8814au'
                                          '#subdirectory=python"\n')
        self.assertEqual(len(p), 1)
        self.assertIn('x.md:1', p[0])

    def test_a_pypi_install_fails_while_unpublished(self):
        self.assertEqual(len(docs.install_problems('x.md', 'pip install rtl8814au\n')), 1)

    def test_a_pypi_install_marked_not_yet_published_passes(self):
        self.assertEqual(docs.install_problems(
            'x.md', '- PyPI: not yet published; when it is, `pip install rtl8814au`.\n'), [])

    def test_unrelated_pip_lines_are_not_checked(self):
        self.assertEqual(docs.install_problems('x.md', 'pip install pytest\n'), [])


class WriteCheck(unittest.TestCase):
    def setUp(self):
        self.root = tempfile.mkdtemp()
        os.makedirs(os.path.join(self.root, 'api'))
        with open(os.path.join(self.root, 'api', 'openrpc.json'), 'w') as f:
            json.dump(CATALOG, f)
        with open(os.path.join(self.root, 'AGENTS.md'), 'w') as f:
            f.write(AGENTS)

    def tearDown(self):
        shutil.rmtree(self.root)

    def run_main(self, *args):
        with contextlib.redirect_stdout(io.StringIO()) as out:
            rc = docs.main(list(args) + ['--root', self.root])
        self.out = out.getvalue()
        return rc

    def test_write_then_check_passes(self):
        self.assertEqual(self.run_main('--write'), 0)
        self.assertEqual(self.run_main('--check'), 0)

    def test_hand_edit_of_api_md_fails_check(self):
        self.run_main('--write')
        with open(os.path.join(self.root, 'docs', 'API.md'), 'a') as f:
            f.write('hand edit\n')
        self.assertEqual(self.run_main('--check'), 1)

    def put(self, rel, text):
        p = os.path.join(self.root, rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, 'w') as f:
            f.write(text)

    def read(self, rel):
        with open(os.path.join(self.root, rel)) as f:
            return f.read()

    def test_the_op_and_error_tables_are_written_into_their_references(self):
        self.put(docs.REFS + '/operations.md', OPERATIONS)
        self.put(docs.REFS + '/error-codes.md', ERRORS)
        self.assertEqual(self.run_main('--write'), 0, self.out)
        self.assertIn('| `iface.info` |', self.read(docs.REFS + '/operations.md'))
        errors = self.read(docs.REFS + '/error-codes.md')
        self.assertIn('| `wrong_state` |', errors)
        self.assertTrue(errors.endswith('prose after the table\n'))
        self.assertEqual(self.run_main('--check'), 0, self.out)

    def test_hand_edit_inside_a_reference_block_fails_check(self):
        self.put(docs.REFS + '/operations.md', OPERATIONS)
        self.run_main('--write')
        self.put(docs.REFS + '/operations.md', self.read(docs.REFS + '/operations.md').replace('| `iface.info`',
                                                                                              '| `iface.inf0`'))
        self.assertEqual(self.run_main('--check'), 1)
        self.assertIn('operations.md differs', self.out)

    def entries(self, src=None):
        """A tree with both entries, AGENTS.md and README.md holding stale copies, and the entries' source."""
        self.put(docs.ENTRIES, json.dumps(src or ENTRIES))
        self.put(docs.SKILL_MD, SKILL_MD)
        self.put(docs.MCP_SKILL_MD, MCP_MD)
        self.put('AGENTS.md', AGENTS.replace('prose before\n', 'prose before\n\n' + STALE_TABLE))
        self.put(docs.README_MD, '# README\n\n' + STALE_TABLE + '\nprose after\n')

    def test_the_entries_show_one_table_and_the_rules_spelled_per_surface(self):
        self.entries()
        self.assertEqual(self.run_main('--write'), 0, self.out)
        for rel in (docs.SKILL_MD, docs.MCP_SKILL_MD, 'AGENTS.md', docs.README_MD):
            text = self.read(rel)
            self.assertIn('\n\n' + TABLE + '\n\n', text, rel)
            self.assertNotIn('Stale', text, rel)
        self.assertIn('## Rules\n\n1. Discover first.\n2. Dry-run first (`--dry-run`).\n\n## References',
                      self.read(docs.SKILL_MD))
        self.assertIn('## Rules\n\n1. Discover first.\n2. Dry-run first (`"dry_run": true`).\n\n## References',
                      self.read(docs.MCP_SKILL_MD))
        self.assertIn('<!-- rules:begin -->\n%s\n\n1. Discover first.\n2. Dry-run first (`--dry-run`).\n'
                      '<!-- rules:end -->' % docs.RULES_NOTE, self.read('AGENTS.md'))
        self.assertTrue(self.read(docs.README_MD).endswith('\nprose after\n'))
        self.assertEqual(self.run_main('--check'), 0, self.out)

    def test_a_hand_edited_copy_fails_check(self):
        self.entries()
        self.run_main('--write')
        for rel, old, new in ((docs.MCP_SKILL_MD, '`"dry_run": true`', '`"dry": true`'),
                              ('AGENTS.md', '| CLI |', '| Shell |'),
                              (docs.MCP_SKILL_MD, '| MCP server |', '| MCP |'),
                              (docs.README_MD, 'three surfaces:', 'three ways:'),
                              (docs.SKILL_MD, '1. Discover first.', '1. Discover.')):
            text = self.read(rel)
            self.put(rel, text.replace(old, new, 1))
            self.assertEqual(self.run_main('--check'), 1, rel)
            self.assertIn('drift: %s differs' % rel, self.out)
            self.put(rel, text)

    def test_a_source_edit_moves_every_copy(self):
        self.entries()
        self.run_main('--write')
        src = json.loads(json.dumps(ENTRIES))
        src['rules'][0]['both'] = 'Discover first, always.'
        self.put(docs.ENTRIES, json.dumps(src))
        self.assertEqual(self.run_main('--check'), 1)
        for rel in (docs.SKILL_MD, docs.MCP_SKILL_MD, 'AGENTS.md'):
            self.assertIn('drift: %s differs' % rel, self.out)

    def test_a_rule_of_one_surface_fails(self):
        src = json.loads(json.dumps(ENTRIES))
        src['rules'].append({'sdk': 'Only the SDK has this.'})
        self.entries(src)
        self.assertEqual(self.run_main('--check'), 1)
        self.assertIn('%s: rule 3 is shared ("both") or spelled for each surface (sdk, mcp)' % docs.ENTRIES,
                      self.out)

    def test_a_copy_without_the_table_fails(self):
        self.entries()
        self.put(docs.README_MD, '# README\n\nno table\n')
        self.assertEqual(self.run_main('--write'), 1)
        self.assertIn('README.md: needs one surfaces table', self.out)
        self.put(docs.README_MD, '# README\n\n| Surface | Run |\n|:-|:-|\n')
        self.assertEqual(self.run_main('--write'), 1)
        self.assertIn('README.md: the surfaces table needs its lead-in line, ending ":", a blank line above it',
                      self.out)

    def test_an_entry_without_the_source_fails(self):
        self.put(docs.SKILL_MD, SKILL_MD)
        self.assertEqual(self.run_main('--check'), 1)
        self.assertIn('%s: missing' % docs.ENTRIES, self.out)

    def test_a_long_rule_wraps_between_code_spans(self):
        rule = 'Take ' + ', '.join('`field name %d`' % i for i in range(20)) + ' from the adapter.'
        out = docs.rules_md({'rules': [{'both': rule}]}, 'sdk')
        lines = out.rstrip('\n').split('\n')
        self.assertGreater(len(lines), 1)
        self.assertTrue(all(len(x) <= docs.WRAP for x in lines))
        self.assertTrue(all(x.startswith('   ') and x.count('`') % 2 == 0 for x in lines[1:]))
        self.assertEqual(' '.join(x.strip() for x in lines), '1. ' + rule)

    def test_skill_md_without_its_rules_fails(self):
        self.entries()
        self.put(docs.SKILL_MD, SKILL_MD.replace('## Rules\n', '## Notes\n'))
        self.assertEqual(self.run_main('--check'), 1)
        self.assertIn('needs one ## Rules section', self.out)

    def test_agents_md_without_the_rules_block_fails_once_skill_md_exists(self):
        self.entries()
        self.put('AGENTS.md', '# AGENTS\n\n' + STALE_TABLE + '\nno block\n')
        self.assertEqual(self.run_main('--check'), 1)
        self.assertIn('AGENTS.md: the block rules needs one', self.out)

    def test_wrong_call_in_a_guide_fails_check(self):
        self.run_main('--write')
        self.put(docs.REFS + '/guide.md', '# Guide\n\nA guide.\n\nParent skill: rtl8814au\n\n'
                 "python -m rtl8814au iface.info --args '{\"ifname\": \"wlan1\", \"bogus\": 1}'\n")
        self.assertEqual(self.run_main('--check'), 1)
        self.assertIn('bogus', self.out)

    def test_calls_in_generated_references_are_not_read_as_guides(self):
        self.assertFalse(any(docs.generated(rel) for rel, _ in docs.guide_texts(self.root)))

    def test_prose_edit_outside_blocks_keeps_check_green(self):
        self.run_main('--write')
        p = os.path.join(self.root, 'AGENTS.md')
        with open(p) as f:
            text = f.read()
        with open(p, 'w') as f:
            f.write(text.replace('prose between', 'other prose'))
        self.assertEqual(self.run_main('--check'), 0)


if __name__ == '__main__':
    unittest.main()

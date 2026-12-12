# SPDX-License-Identifier: GPL-2.0
"""api_id.py: RTW_API_ID = "MAJOR.MINOR+<12 hex>" over the structure of the facts, not their doc text."""
import copy
import os
import shutil
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'api-manifest'))
import api_id  # noqa: E402
import gen  # noqa: E402

FACTS = {
    'api/params.json': {'module': {'name': '8814au', 'override': None}, 'count': 1, 'params': [{
        'name': 'rtw_a', 'type': 'int', 'perm': '0644', 'array': None, 'file': 'a.c', 'guard': [],
        'default': '1', 'build_option': None, 'live': False, 'read_after_load': True,
        'pattern': None, 'max_len': None, 'doc': 'Text'}]},
    'api/counters.json': {'source': 'names-initializer', 'count': 1, 'counters': [{
        'name': 'rx_x', 'guard': [], 'kind': None, 'scope': None, 'unit': None, 'domain': None, 'doc': 'x'}]},
    'api/nl80211.json': {'ops': [{'member': 'scan', 'function': 'f', 'guard': []}]},
    'api/radiotap.json': {'rx': {'fields': []}, 'tx': {'fields': ['rate'], 'bits': []}},
}


class ApiId(unittest.TestCase):
    def test_form(self):
        i = api_id.compute(FACTS, '1.0')
        self.assertRegex(i, r'^1\.0\+[0-9a-f]{12}$')

    def test_doc_text_does_not_move_the_id(self):
        f = copy.deepcopy(FACTS)
        f['api/params.json']['params'][0]['doc'] = 'Other text'
        f['api/counters.json']['counters'][0]['doc'] = 'other'
        self.assertEqual(api_id.compute(f, '1.0'), api_id.compute(FACTS, '1.0'))

    def test_structure_moves_the_id(self):
        for path, edit in ((('api/params.json', 'params', 0, 'type'), 'uint'),
                           (('api/params.json', 'params', 0, 'default'), '2'),
                           (('api/counters.json', 'counters', 0, 'name'), 'rx_y'),
                           (('api/nl80211.json', 'ops', 0, 'member'), 'connect')):
            f = copy.deepcopy(FACTS)
            f[path[0]][path[1]][path[2]][path[3]] = edit
            self.assertNotEqual(api_id.compute(f, '1.0'), api_id.compute(FACTS, '1.0'), path)

    def test_a_param_without_the_grammar_fields_reads_as_null(self):
        # the schema makes pattern and max_len optional: a facts document that omits them is a document whose
        # parameters have no grammar, the same structure as carrying them as nulls, and projects without a key error
        f = copy.deepcopy(FACTS)
        for k in ('pattern', 'max_len'):
            del f['api/params.json']['params'][0][k]
        self.assertEqual(api_id.compute(f, '1.0'), api_id.compute(FACTS, '1.0'))

    def test_the_module_name_does_not_move_the_id(self):
        # the name says where the module is found, not what it offers: the id (and the module sha) stay
        f = copy.deepcopy(FACTS)
        f['api/params.json']['module']['name'] = '8814au_x'
        self.assertEqual(api_id.compute(f, '1.0'), api_id.compute(FACTS, '1.0'))

    def test_version_from_the_lock(self):
        self.assertEqual(api_id.version({'api': '1.2'}), '1.2')
        for bad in ({}, {'api': '1'}, {'api': 'x.y'}, {'api': '1.2', 'other': 1}):
            with self.assertRaises(api_id.IdError):
                api_id.version(bad)

    def test_id_file_for_the_sdk(self):
        self.assertEqual(api_id.id_document('1.0+0123456789ab'),
                         {'rtw_api': '1.0+0123456789ab', 'major': 1, 'minor': 0, 'hash': '0123456789ab'})

    def test_header_text(self):
        h = api_id.header('1.0+0123456789ab')
        self.assertIn('#define RTW_API_ID "1.0+0123456789ab"', h)
        self.assertIn('gen.py', h)
        self.assertTrue(h.startswith('/* SPDX-License-Identifier: GPL-2.0 */'))



def doc(api):
    return api_id.id_document(api)


class Bump(unittest.TestCase):
    """Rule C8 (at landing): a changed structure since the base needs a new api.lock version."""

    def test_same_structure_same_version(self):
        self.assertEqual(api_id.bump_errors(doc('1.0+aaaaaaaaaaaa'), doc('1.0+aaaaaaaaaaaa')), [])

    def test_changed_structure_needs_a_bump(self):
        e = api_id.bump_errors(doc('1.0+aaaaaaaaaaaa'), doc('1.0+bbbbbbbbbbbb'))
        self.assertTrue(any('api/api.lock is still 1.0' in x for x in e), e)
        self.assertEqual(api_id.bump_errors(doc('1.0+aaaaaaaaaaaa'), doc('1.1+bbbbbbbbbbbb')), [])
        self.assertEqual(api_id.bump_errors(doc('1.3+aaaaaaaaaaaa'), doc('2.0+bbbbbbbbbbbb')), [])

    def test_a_hand_bump_without_a_structural_change_is_allowed(self):
        # a changed meaning (what a counter counts) moves no structure: review asks for the bump
        self.assertEqual(api_id.bump_errors(doc('1.0+aaaaaaaaaaaa'), doc('1.1+aaaaaaaaaaaa')), [])

    def test_the_version_never_goes_back(self):
        e = api_id.bump_errors(doc('1.2+aaaaaaaaaaaa'), doc('1.1+bbbbbbbbbbbb'))
        self.assertTrue(any('goes back' in x for x in e), e)
        e = api_id.bump_errors(doc('2.0+aaaaaaaaaaaa'), doc('1.9+aaaaaaaaaaaa'))
        self.assertTrue(any('goes back' in x for x in e), e)

    def test_no_manifest_at_the_base_is_its_first_landing(self):
        self.assertEqual(api_id.bump_errors(None, doc('1.0+bbbbbbbbbbbb')), [])



CAT = {'openrpc': '1.3.2', 'info': {'title': 't', 'version': '1.0', 'description': 'd'},
       'methods': [{'name': 'a.b', 'summary': 's', 'params': [{'name': 'ifname', 'required': True,
                                                                  'schema': {'type': 'string'}}],
                    'result': {'name': 'r', 'schema': {'type': 'object'}}, 'x-safety': 'read',
                    'examples': [{'name': 'e', 'params': []}]}],
       'components': {'schemas': {'X': {'type': 'integer', 'description': 'text'},
                                  'E': {'type': 'object', 'description': 'text',
                                        'properties': {'summary': {'type': 'string', 'description': 'text'},
                                                       'hint': {'type': 'string'},
                                                       'properties': {'type': 'integer'}}}}},
       'x-error-codes': {'not_found': {'meaning': 'm', 'hint': 'h', 'retryable': False}}}


class CatalogBump(unittest.TestCase):
    """Rule C8 for the catalog: a structure change since the base needs a new info.version."""

    def test_text_does_not_move_the_catalog_digest(self):
        c = copy.deepcopy(CAT)
        c['methods'][0]['summary'] = 'other'
        c['methods'][0]['x-signature'] = 'other'
        c['methods'][0]['examples'] = []
        c['components']['schemas']['X']['description'] = 'other'
        c['components']['schemas']['E']['properties']['summary']['description'] = 'other'
        c['info']['description'] = 'other'
        self.assertEqual(api_id.catalog_digest(c), api_id.catalog_digest(CAT))

    def test_an_error_codes_text_does_not_move_it_its_code_and_flags_do(self):
        c = copy.deepcopy(CAT)
        c['x-error-codes']['not_found'].update(meaning='other', hint='other')
        self.assertEqual(api_id.catalog_digest(c), api_id.catalog_digest(CAT))
        for edit in (lambda e: e['not_found'].update(retryable=True),
                     lambda e: e.update(other={'meaning': 'm', 'hint': 'h', 'retryable': False}),
                     lambda e: e.update(found=e.pop('not_found'))):
            c = copy.deepcopy(CAT)
            edit(c['x-error-codes'])
            self.assertNotEqual(api_id.catalog_digest(c), api_id.catalog_digest(CAT))

    def test_a_property_named_like_text_is_structure(self):
        for edit in (lambda p: p.pop('summary'),
                     lambda p: p['summary'].update(type='integer'),
                     lambda p: p.pop('hint'),
                     lambda p: p['properties'].update(type='string')):
            c = copy.deepcopy(CAT)
            edit(c['components']['schemas']['E']['properties'])
            self.assertNotEqual(api_id.catalog_digest(c), api_id.catalog_digest(CAT))

    def test_structure_moves_it(self):
        for edit in (lambda c: c['methods'][0]['params'][0].update(name='name'),
                     lambda c: c['methods'][0].update({'x-safety': 'disruptive'}),
                     lambda c: c['components']['schemas']['X'].update(type='string')):
            c = copy.deepcopy(CAT)
            edit(c)
            self.assertNotEqual(api_id.catalog_digest(c), api_id.catalog_digest(CAT))

    def test_a_changed_catalog_needs_a_new_info_version(self):
        c = copy.deepcopy(CAT)
        c['methods'][0]['params'][0]['name'] = 'name'
        e = api_id.catalog_bump_errors(CAT, c)
        self.assertTrue(any('info.version is still 1.0' in x for x in e), e)
        c['info']['version'] = '1.1'
        self.assertEqual(api_id.catalog_bump_errors(CAT, c), [])
        self.assertEqual(api_id.catalog_bump_errors(None, c), [])
        back = copy.deepcopy(CAT)
        back['info']['version'] = '0.9'
        self.assertTrue(any('goes back' in x for x in api_id.catalog_bump_errors(CAT, back)))


@unittest.skipUnless(shutil.which('git'), 'rule C8 reads git; this host has no git')
class AtRef(unittest.TestCase):
    """C8 reads the base's files with git: a file absent at the base is its first landing; a git that fails is an
    error, never read as "absent"."""

    def setUp(self):
        self.tmp = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, self.tmp)

    def git(self, *args):
        env = dict(os.environ, GIT_AUTHOR_NAME='t', GIT_AUTHOR_EMAIL='t@t', GIT_COMMITTER_NAME='t',
                   GIT_COMMITTER_EMAIL='t@t')
        subprocess.run(['git', '-C', self.tmp] + list(args), check=True, env=env, stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL)

    def test_absent_present_and_a_git_error(self):
        self.git('init', '-q')
        with open(os.path.join(self.tmp, 'README'), 'w') as f:
            f.write('x\n')
        self.git('add', 'README')
        self.git('commit', '-q', '-m', 'one')
        self.assertIsNone(gen.at_ref(self.tmp, 'HEAD', 'api/id.json'))
        os.makedirs(os.path.join(self.tmp, 'api'))
        with open(os.path.join(self.tmp, 'api', 'id.json'), 'w') as f:
            f.write('{"rtw_api": "1.0+aaaaaaaaaaaa"}\n')
        self.git('add', 'api/id.json')
        self.git('commit', '-q', '-m', 'two')
        self.assertEqual(gen.at_ref(self.tmp, 'HEAD', 'api/id.json'), {'rtw_api': '1.0+aaaaaaaaaaaa'})
        self.assertIsNone(gen.at_ref(self.tmp, 'HEAD~1', 'api/id.json'))
        not_a_repo = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, not_a_repo)
        with self.assertRaises(gen.BumpError):
            gen.at_ref(not_a_repo, 'HEAD', 'api/id.json')
        with self.assertRaises(gen.BumpError):
            gen.at_ref(self.tmp, 'no-such-ref', 'api/id.json')


if __name__ == '__main__':
    unittest.main()

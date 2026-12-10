# SPDX-License-Identifier: GPL-2.0
"""schema.py: the JSON Schema subset the manifest uses (draft-07 words), fail closed."""
import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'api-manifest'))
import schema  # noqa: E402

S = {
    '$schema': 'http://json-schema.org/draft-07/schema#',
    'type': 'object',
    'required': ['name', 'n'],
    'additionalProperties': False,
    'properties': {
        'name': {'type': 'string', 'pattern': '^[a-z_]+$'},
        'n': {'type': 'integer', 'minimum': 0, 'maximum': 9},
        'kind': {'enum': ['counter', 'gauge', None]},
        'tags': {'type': 'array', 'items': {'$ref': '#/definitions/tag'}, 'minItems': 1},
        'opt': {'type': ['string', 'null']},
        'any': {'anyOf': [{'type': 'integer'}, {'const': 'x'}]},
        'map': {'type': 'object', 'additionalProperties': {'type': 'boolean'}},
    },
    'definitions': {'tag': {'type': 'string', 'description': 'a tag'}},
}


class Validate(unittest.TestCase):
    def errs(self, doc):
        return schema.validate(doc, S)

    def test_good(self):
        self.assertEqual(self.errs({'name': 'a_b', 'n': 3, 'kind': None, 'tags': ['x'], 'opt': None, 'any': 'x',
                                    'map': {'k': True}}), [])

    def test_each_rule(self):
        cases = [
            ({'n': 1}, "missing 'name'"),
            ({'name': 'a', 'n': 1, 'zz': 1}, "'zz' not allowed"),
            ({'name': 'A', 'n': 1}, 'pattern'),
            ({'name': 'a', 'n': 10}, 'maximum'),
            ({'name': 'a', 'n': -1}, 'minimum'),
            ({'name': 'a', 'n': True}, 'integer'),
            ({'name': 'a', 'n': 1, 'kind': 'x'}, 'enum'),
            ({'name': 'a', 'n': 1, 'tags': []}, 'minItems'),
            ({'name': 'a', 'n': 1, 'tags': [1]}, 'string'),
            ({'name': 'a', 'n': 1, 'any': 'y'}, 'anyOf'),
            ({'name': 'a', 'n': 1, 'map': {'k': 1}}, 'boolean'),
        ]
        for doc, want in cases:
            e = self.errs(doc)
            self.assertTrue(e and any(want in x for x in e), (doc, e))

    def test_error_names_the_path(self):
        e = self.errs({'name': 'a', 'n': 1, 'tags': ['ok', 2]})
        self.assertIn('$.tags[1]', e[0])

    def test_unknown_keyword_fails_closed(self):
        with self.assertRaises(schema.SchemaError):
            schema.validate({}, {'type': 'object', 'propertyNames': {'pattern': 'x'}})

    def test_unknown_ref_fails_closed(self):
        with self.assertRaises(schema.SchemaError):
            schema.validate('x', {'$ref': '#/definitions/nope', 'definitions': {}})

    def test_catalog_annotations_say_where_values_come_from(self):
        # x-live (the live adapter judges the value), x-policy (an SDK bound) and x-uapi-enum (a vendored uAPI
        # enum) annotate a catalog schema; they constrain nothing beyond the keywords next to them.
        s = {'type': 'integer', 'x-live': 'adapter.capabilities', 'x-policy': 'a bound', 'minimum': 1}
        self.assertEqual(schema.validate(5, s), [])
        self.assertEqual(len(schema.validate(0, s)), 1)
        self.assertEqual(schema.validate('monitor', {'enum': ['monitor'], 'x-uapi-enum': 'nl80211_iftype'}), [])

    def test_the_sdk_reads_the_same_annotations(self):
        # One vocabulary: the SDK's own validator (python/src/rtl8814au/_schema.py) and this one accept the same
        # x- annotations, read from its source without importing it (it needs Python 3.11).
        import ast
        src = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'python', 'src', 'rtl8814au',
                           '_schema.py')
        tree = ast.parse(open(src, encoding='utf-8').read())
        sdk = [ast.literal_eval(n.value.args[0]) for n in ast.walk(tree) if isinstance(n, ast.Assign)
               and any(getattr(t, 'id', None) == 'ANNOTATIONS' for t in n.targets)]
        self.assertEqual(len(sdk), 1)
        self.assertEqual(sorted(a for a in sdk[0] if a.startswith('x-')),
                         sorted(a for a in schema.ANNOTATIONS if a.startswith('x-')))


class Tree(unittest.TestCase):
    def setUp(self):
        from test_params import tree
        self.tree = tree

    def run_tree(self, files):
        return schema.validate_tree(self.tree(files))

    def test_good_tree(self):
        self.assertEqual(self.run_tree({
            'api/a.json': '{"n": 1}', 'api/sub/b.json': '[1]', 'api/api.lock': '{"api": "1.0"}',
            'api/schema/a.schema.json': '{"type": "object"}', 'api/schema/b.schema.json': '{"type": "array"}',
            'api/schema/api.lock.schema.json': '{"type": "object"}'}), [])

    def test_file_without_schema(self):
        e = self.run_tree({'api/a.json': '{}', 'api/schema/b.schema.json': '{}', 'api/b.json': '{}'})
        self.assertTrue(any('api/a.json: no schema' in x for x in e), e)

    def test_schema_without_file(self):
        e = self.run_tree({'api/schema/a.schema.json': '{}'})
        self.assertTrue(any('describes no file' in x for x in e), e)

    def test_invalid_file(self):
        e = self.run_tree({'api/a.json': '{"n": "x"}', 'api/schema/a.schema.json':
                           '{"type": "object", "properties": {"n": {"type": "integer"}}}'})
        self.assertTrue(any(x.startswith('api/a.json: $.n') for x in e), e)

    def test_not_json(self):
        e = self.run_tree({'api/a.json': '{', 'api/schema/a.schema.json': '{}'})
        self.assertTrue(any('api/a.json: not JSON' in x for x in e), e)


class CatalogExamples(unittest.TestCase):
    """A method may carry OpenRPC example pairings: {name, params: [{name, value}], result: {name, value}}."""
    ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'api')

    def setUp(self):
        import copy
        import json
        with open(os.path.join(self.ROOT, 'schema', 'openrpc.schema.json')) as f:
            self.schema = json.load(f)
        with open(os.path.join(self.ROOT, 'openrpc.json')) as f:
            self.cat = json.load(f)
        self.copy = copy.deepcopy

    def with_examples(self, examples):
        cat = self.copy(self.cat)
        cat['methods'][0]['examples'] = examples
        return schema.validate(cat, self.schema)

    def test_a_pairing_is_accepted(self):
        self.assertEqual(self.with_examples([
            {'name': 'the first wiphy', 'summary': 's', 'description': 'd',
             'params': [{'name': 'ifname', 'value': 'wlan1'}],
             'result': {'name': 'identity', 'value': {'any': ['json', 1, None]}}},
            {'name': 'no params, no result', 'params': []}]), [])

    def test_a_pairing_needs_a_name_and_params(self):
        self.assertNotEqual(self.with_examples([{'params': []}]), [])
        self.assertNotEqual(self.with_examples([{'name': 'x'}]), [])

    def test_unknown_keys_fail(self):
        self.assertNotEqual(self.with_examples([{'name': 'x', 'params': [], 'args': {}}]), [])
        self.assertNotEqual(self.with_examples([{'name': 'x', 'params': [{'name': 'a', 'value': 1, 'x': 2}]}]), [])
        self.assertNotEqual(self.with_examples([{'name': 'x', 'params': [], 'result': {'value': 1}}]), [])


if __name__ == '__main__':
    unittest.main()

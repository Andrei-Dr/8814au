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


if __name__ == '__main__':
    unittest.main()

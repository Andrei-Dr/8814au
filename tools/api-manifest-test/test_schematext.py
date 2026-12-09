# SPDX-License-Identifier: GPL-2.0
"""schematext.py: where a parameter's valid values come from, in words (docs/API.md and the object API's docstrings)."""
import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'api-manifest'))
import schematext  # noqa: E402

COMP = {
    'Freq': {'type': 'integer', 'description': 'MHz', 'x-live': 'the frequencies this adapter lists now.'},
    'Iftype': {'enum': ['station', 'monitor'], 'x-uapi-enum': 'nl80211_iftype'},
    'Alias': {'$ref': '#/components/schemas/Freq'},
}


class ValuesText(unittest.TestCase):
    def text(self, s):
        return schematext.values_text(s, COMP)

    def test_live_values_name_their_source(self):
        self.assertEqual(self.text({'$ref': '#/components/schemas/Freq'}),
                         'valid values: the frequencies this adapter lists now')

    def test_a_ref_to_a_ref_is_followed(self):
        self.assertEqual(self.text({'$ref': '#/components/schemas/Alias'}),
                         'valid values: the frequencies this adapter lists now')

    def test_a_uapi_enum_names_the_kernel_enum(self):
        self.assertEqual(self.text({'$ref': '#/components/schemas/Iftype'}),
                         "one of nl80211_iftype's names: station, monitor")

    def test_a_policy_bound_says_it_is_the_sdks(self):
        self.assertEqual(self.text({'type': 'integer', 'minimum': 1, 'maximum': 1000, 'x-policy': 'one call'}),
                         'set by the SDK (one call): 1..1000')
        self.assertEqual(self.text({'type': 'integer', 'minimum': 4096, 'x-policy': 'headers'}),
                         'set by the SDK (headers): >= 4096')
        self.assertEqual(self.text({'enum': ['pcapng', 'pcap'], 'x-policy': 'formats'}),
                         'set by the SDK (formats): one of "pcapng", "pcap"')

    def test_array_items(self):
        self.assertEqual(self.text({'type': 'array', 'items': {'$ref': '#/components/schemas/Iftype'}}),
                         "each one of nl80211_iftype's names: station, monitor")

    def test_enum_values_read_as_json(self):
        self.assertEqual(self.text({'enum': [True, None, 'a'], 'x-policy': 'p'}),
                         'set by the SDK (p): one of true, null, "a"')

    def test_a_plain_schema_has_no_values_text(self):
        self.assertEqual(self.text({'type': 'string'}), '')

    def test_a_ref_that_does_not_resolve_fails_closed(self):
        with self.assertRaises(schematext.SchemaTextError):
            self.text({'$ref': '#/components/schemas/Nope'})


if __name__ == '__main__':
    unittest.main()

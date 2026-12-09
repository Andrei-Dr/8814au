# SPDX-License-Identifier: GPL-2.0
"""provenance.py: text the generators copy into the MIT manifest comes from this fork's own commits."""
import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'api-manifest'))
import provenance  # noqa: E402

FORK = 'f' * 40
OURS = 'a' * 40
UPSTREAM = 'b' * 40


class Check(unittest.TestCase):
    def run_check(self, sources, owners):
        """owners: {(path, line): commit}; UPSTREAM and FORK are at or before the fork point, OURS after it."""
        def blame(path):
            return dict((ln, c) for (p, ln), c in owners.items() if p == path)

        def upstream(commit):
            return commit in (FORK, UPSTREAM)
        return provenance.check(sources, blame, upstream)

    def test_all_lines_after_the_fork(self):
        src = [('params', 'rtw_a', '8814au.conf', 3), ('counters', 'tx_acked', 'os_dep/linux/os_intfs.c', 9)]
        self.assertEqual(self.run_check(src, {('8814au.conf', 3): OURS, ('os_dep/linux/os_intfs.c', 9): OURS}), [])

    def test_an_upstream_line_fails(self):
        src = [('params', 'rtw_a', '8814au.conf', 3), ('params', 'rtw_b', '8814au.conf', 4)]
        e = self.run_check(src, {('8814au.conf', 3): OURS, ('8814au.conf', 4): UPSTREAM})
        self.assertEqual(len(e), 1)
        self.assertIn('8814au.conf:4', e[0])
        self.assertIn('rtw_b', e[0])
        self.assertIn(UPSTREAM[:12], e[0])

    def test_the_fork_point_itself_is_upstream(self):
        e = self.run_check([('counters', 'x', 'include/a.h', 1)], {('include/a.h', 1): FORK})
        self.assertEqual(len(e), 1)

    def test_a_line_blame_does_not_know_fails_closed(self):
        e = self.run_check([('counters', 'x', 'include/a.h', 7)], {})
        self.assertEqual(len(e), 1)
        self.assertIn('no blame', e[0])

    def test_blame_output_is_parsed_per_line(self):
        out = ('%s 1) a\n%s 2) b\n%s 3) c\n' % (OURS, UPSTREAM, OURS))
        self.assertEqual(provenance.parse_blame(out), {1: OURS, 2: UPSTREAM, 3: OURS})


class CodeFacts(unittest.TestCase):
    """Guard and condition fields copied from C are exempt only while they are code, not prose."""

    def test_code_facts(self):
        for s in ('CONFIG_80211D', '(CONFIG_IFACE_NUMBER > 2)', '!chains', 'in->have_signal',
                  '(LINUX_VERSION_CODE < KERNEL_VERSION(3, 4, 0)) && !defined(COMPAT_KERNEL_RELEASE)',
                  '(pattrib->encrypt == 1) || (pattrib->encrypt == 5)', 'defined CONFIG_X', '0x1f & MASK',
                  'MLME_IS_MONITOR(padapter) && rtw_hal_rcr_check(padapter, RCR_APPFCS)', 'always', '--left'):
            self.assertTrue(provenance.code_fact(s), s)

    def test_prose_is_not(self):
        for s in ('the upstream comment', 'Realtek: do not change', 'x y', 'CONFIG_A or CONFIG_B',
                  'Copyright (c) Realtek, all-rights-reserved.', 'see-the-manual', 'Realtek.Corporation',
                  'CONFIG_A, CONFIG_B', 'CONFIG_A.'):
            self.assertFalse(provenance.code_fact(s), s)

    def test_facts_files(self):
        facts = {'api/params.json': {'params': [{'name': 'a', 'guard': ['CONFIG_X', 'not code at all']}]},
                 'api/radiotap.json': {'rx': {'fields': [{'field': 'rate', 'when': 'in->rate <= 3'}],
                                              'flags': [{'flag': 'WEP', 'when': 'set by the vendor'}]}}}
        e = provenance.prose_in_code_fields(facts)
        self.assertEqual(len(e), 2)
        self.assertTrue(any('api/params.json' in x and 'not code at all' in x for x in e), e)
        self.assertTrue(any('api/radiotap.json' in x and 'set by the vendor' in x for x in e), e)


if __name__ == '__main__':
    unittest.main()

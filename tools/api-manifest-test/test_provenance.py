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


if __name__ == '__main__':
    unittest.main()

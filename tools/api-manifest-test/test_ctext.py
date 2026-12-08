# SPDX-License-Identifier: GPL-2.0
"""ctext.py: comments out with lines kept, and the #if guard of every line."""
import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'api-manifest'))
import ctext  # noqa: E402


class Strip(unittest.TestCase):
    def test_comments_go_lines_stay(self):
        src = 'a /* x\n y */ b // z\n"s /* not */" c\n'
        out = ctext.strip_comments(src)
        self.assertEqual(out.count('\n'), src.count('\n'))
        self.assertNotIn('x', out.split('\n')[0])
        self.assertIn('b', out.split('\n')[1])
        self.assertNotIn('z', out)
        self.assertIn('"s /* not */"', out)

    def test_char_literal_quote(self):
        out = ctext.strip_comments("x = '\"'; /* c */ y\n")
        self.assertNotIn('c */', out)
        self.assertIn('y', out)


class Guards(unittest.TestCase):
    def guards(self, src):
        return ctext.line_guards(ctext.strip_comments(src))

    def test_ifdef_else_endif(self):
        g = self.guards('a\n#ifdef CONFIG_A\nb\n#else\nc\n#endif\nd\n')
        self.assertEqual(g[0], [])
        self.assertEqual(g[2], ['CONFIG_A'])
        self.assertEqual(g[4], ['!CONFIG_A'])
        self.assertEqual(g[6], [])

    def test_nested_and_if_expr(self):
        g = self.guards('#ifndef CONFIG_B\n#if (RTW_LPS_MODE > 0)\nx\n#endif\n#endif\n')
        self.assertEqual(g[2], ['!CONFIG_B', '(RTW_LPS_MODE > 0)'])

    def test_elif_chain(self):
        g = self.guards('#if A\na\n#elif B\nb\n#else\nc\n#endif\n')
        self.assertEqual(g[1], ['A'])
        self.assertEqual(g[3], ['!(A)', 'B'])
        self.assertEqual(g[5], ['!(A)', '!(B)'])

    def test_defined_and_continuation(self):
        g = self.guards('#if defined(CONFIG_X) && \\\n    defined(CONFIG_Y)\nz\n#endif\n')
        self.assertEqual(g[2], ['defined(CONFIG_X) && defined(CONFIG_Y)'])

    def test_include_guard_is_not_a_guard(self):
        g = self.guards('#ifndef __X_H__\n#define __X_H__\nint a;\n#endif\n')
        self.assertEqual(g[2], [])

    def test_unbalanced_fails_closed(self):
        with self.assertRaises(ctext.CError):
            self.guards('#endif\n')
        with self.assertRaises(ctext.CError):
            self.guards('#ifdef A\n')


class Enclosing(unittest.TestCase):
    SRC = ('void f(void)\n{\n\tx = 1;\n\tif (a)\n\t\tb = 1;\n\telse\n\t\tb = 2;\n'
           '\tfor (i = 1; i < n; i++) {\n\t\tc = 1;\n\t\tif (--left)\n\t\t\td = 1;\n\t}\n'
           '\tif (p) {\n\t\te = 1;\n\t} else {\n\t\te = 2;\n\t}\n}\n')

    def at(self, needle):
        return ctext.enclosing(self.SRC, self.SRC.index(needle))

    def test_chains(self):
        self.assertEqual(self.at('x = 1'), [])
        self.assertEqual(self.at('b = 1'), ['if (a)'])
        self.assertEqual(self.at('b = 2'), ['else'])
        self.assertEqual(self.at('c = 1'), ['for (i = 1; i < n; i++)'])
        self.assertEqual(self.at('d = 1'), ['if (--left)', 'for (i = 1; i < n; i++)'])
        self.assertEqual(self.at('e = 1'), ['if (p)'])
        self.assertEqual(self.at('e = 2'), ['else'])

    def test_condition(self):
        self.assertEqual(ctext.condition('if (a && b)'), 'a && b')
        self.assertEqual(ctext.condition('else if (x)'), 'x')
        self.assertEqual(ctext.condition('else'), 'else')


class Functions(unittest.TestCase):
    def test_body_span(self):
        src = 'int f(void)\n{\n\tif (x) {\n\t\ty();\n\t}\n}\nint g;\n'
        a, b = ctext.function_span(src, 'f')
        self.assertEqual(src[a:b].rstrip().splitlines()[-1], '}')
        self.assertNotIn('int g', src[a:b])

    def test_missing_function_fails_closed(self):
        with self.assertRaises(ctext.CError):
            ctext.function_span('int g;\n', 'f')


if __name__ == '__main__':
    unittest.main()

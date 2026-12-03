"""Export must not change C++ literals or silently drop preprocessor boundaries."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
from source_tools import enable_stable_cleanup, strip_comments


class SourceExportTests(unittest.TestCase):
    def test_literals(self):
        values = ['"https://example.test/*literal*/"', "'/'", r'"a\"//b"',
                  'R"tag(line1//literal\n/*literal*/)tag"', 'u8R"x(中文//)x"']
        for value in values:
            self.assertEqual(strip_comments(value), value)

    def test_comments_keep_lines_and_token_separation(self):
        self.assertEqual(strip_comments('int/*one\ntwo*/x; // tail\n'), 'int \nx;  \n')
        self.assertEqual(strip_comments('#define A 1 // tail\nA\n'), '#define A 1  \nA\n')
        self.assertEqual(strip_comments('x// final'), 'x ')

    def test_rejects_ambiguous_input(self):
        for value in ['/* open', 'R"x(open', '// continued\\\n']:
            with self.assertRaises(ValueError):
                strip_comments(value)

    def test_stable_build_branch(self):
        text = '#ifdef LG_LOOSE_CLEANUP\nstable\n#else\nold\n#endif\n'
        self.assertEqual(enable_stable_cleanup(text), 'stable\n')
        with self.assertRaises(ValueError):
            enable_stable_cleanup('#ifdef LG_LOOSE_CLEANUP\n#if X\ny\n#endif\n#endif\n')


if __name__ == '__main__':
    unittest.main()

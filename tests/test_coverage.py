"""Keep mixed-language CTest commands out of LLVM's binary input list."""
from pathlib import Path
import tempfile
import unittest

from tools.coverage import coverage_objects


class CoverageInputsTests(unittest.TestCase):
    def test_selects_only_project_test_executables(self):
        with tempfile.TemporaryDirectory() as temp:
            build = Path(temp) / 'build'
            cpp = build / 'd20_machine_test'
            windows = build / 'plugin/Release/D20ShellTest.exe'
            listing = {'tests': [
                {'command': [str(cpp)]}, {'command': [str(cpp)]},
                {'command': [str(windows)]},
                {'command': [str(build / 'python'), '-m', 'unittest']},
                {'command': [str(Path(temp) / 'd20_machine_test')]},
                {'command': []},
            ]}
            self.assertEqual(coverage_objects(listing, build), sorted([cpp.resolve(), windows.resolve()]))

    def test_no_instrumented_test_is_an_error(self):
        with self.assertRaisesRegex(RuntimeError, 'No project test binaries'):
            coverage_objects({'tests': [{'command': ['/usr/bin/python3', '-m', 'unittest']}]}, Path('/some/build'))

"""Offline tests: do not launch any .bat, dependency preparations or CMake."""
import contextlib
import io
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import build_windows as build


class BuildTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.work = Path(self.temp.name)
        self.root = self.work / "freshGram"
        self.out = self.root / 'out'
        self.root.mkdir()
        for name, path in dict(ROOT=self.root, OUT=self.out, STAMP=self.out/'fg.sha256',
                               STATUS=self.out/'status.json').items():
            p = patch.object(build, name, path)
            p.start()
            self.addCleanup(p.stop)
        for name, response in [('preflight', 'dummy-vc'), ('tool_env', {}), ('fingerprint', 'ABC')]:
            p = patch.object(build, name, return_value=response)
            p.start()
            self.addCleanup(p.stop)

    def run_silent(self, action):
        with contextlib.redirect_stdout(io.StringIO()):
            return build.run(action, 2)

    def fake_artifact(self):
        (self.out/'Release').mkdir(parents=True)
        (self.out/'Release/freshGram.exe').write_bytes(b'MZtest')

    def test_plan_only(self):
        with patch('subprocess.run') as runner:
            self.assertEqual(self.run_silent('plan'), 0)
            self.assertEqual(self.run_silent('status'), 0)
            self.assertEqual(self.run_silent('check'), 0)
            runner.assert_not_called()
            self.assertFalse(self.out.exists())

    def test_phases_and_cache(self):
        self.fake_artifact()
        with patch('subprocess.run', return_value=subprocess.CompletedProcess([], 0)) as runner:
            self.assertEqual(self.run_silent('build'), 0)
            self.assertEqual(runner.call_count, 3)
            self.assertIn("silent", runner.call_args_list[0].args[0])
            self.assertIn("TDESKTOP_API_TEST=ON", runner.call_args_list[1].args[0])
            self.assertIn("Telegram", runner.call_args_list[2].args[0])
            (self.out/'CMakeCache.txt').write_text('TDESKTOP_API_TEST:BOOL=ON\n')
            runner.reset_mock()
            self.assertEqual(self.run_silent('resume'), 0)
            self.assertEqual(runner.call_count, 1)
            self.assertEqual(runner.call_args.args[0][-2:], ['--parallel','2'])

    def test_fail_closed(self):
        self.fake_artifact()
        with patch('subprocess.run', return_value=subprocess.CompletedProcess([], 11)) as runner:
            self.assertEqual(self.run_silent('build'), 11)
            self.assertEqual(runner.call_count, 1)
            self.assertIn('failed', build.STATUS.read_text())
            self.assertFalse(build.can_resume('ABC'))

    def test_missing_output(self):
        with patch('subprocess.run', return_value=subprocess.CompletedProcess([], 0)):
            self.assertEqual(self.run_silent('build'), 3)
            self.assertIn('missing', build.STATUS.read_text())

    def test_reject_stale_resume(self):
        self.out.mkdir()
        build.STAMP.write_text('other')
        (self.out/'CMakeCache.txt').write_text('TDESKTOP_API_TEST:BOOL=ON\n')
        with patch('subprocess.run') as runner, self.assertRaises(RuntimeError):
            self.run_silent('resume')
            runner.assert_not_called()

    def test_reject_production_cache(self):
        self.out.mkdir()
        build.STAMP.write_text('ABC')
        (self.out/'CMakeCache.txt').write_text('TDESKTOP_API_TEST:BOOL=OFF\n')
        with patch('subprocess.run') as runner:
            with self.assertRaises(RuntimeError):
                self.run_silent('resume')
            runner.assert_not_called()


if __name__ == '__main__':
    unittest.main()

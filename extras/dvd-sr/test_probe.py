# SPDX-License-Identifier: LGPL-2.1-or-later
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch
from probe import probe


class ProbeTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.home = self.root / 'home'
        self.amd = self.root / 'libvlccraft_videosr.so'
        self.nv = self.root / 'libvlccraft_nvidia.so'

    @patch('probe.subprocess.run')
    def test_unavailable(self, run):
        self.assertEqual(probe(self.root, self.home), 0)
        run.assert_not_called()

    @patch('probe.subprocess.run')
    def test_failure_isolation_and_retest(self, run):
        self.amd.touch()
        self.nv.touch()
        ok = subprocess.CompletedProcess([], 0)
        run.side_effect = [subprocess.TimeoutExpired([], 15), ok,
                           ok, subprocess.CompletedProcess([], -11), ok, ok]
        self.assertEqual(probe(self.root, self.home), 2)
        self.assertEqual(probe(self.root, self.home), 1)
        self.assertEqual(probe(self.root, self.home), 3)

    @patch('probe.subprocess.run')
    def test_session_override(self, run):
        self.amd.touch()
        path = self.home / '.local/lib/vlccraft/videosr' / self.amd.name
        path.parent.mkdir(parents=True)
        path.touch()
        run.side_effect = OSError()
        self.assertEqual(probe(self.root, self.home), 0)
        self.assertEqual(run.call_args.args[0][-1], str(path))


if __name__ == '__main__':
    unittest.main()

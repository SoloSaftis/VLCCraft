# SPDX-License-Identifier: LGPL-2.1-or-later
import json
import unittest

from analyze_timing import history, stats, timing


class TimingTest(unittest.TestCase):
    def test_calls(self):
        self.assertEqual(stats(range(20, 0, -1)), (20, 10.5, 19, 20))
        self.assertEqual(stats([0]), (1, 0, 0, 0))

    def test_phase_boundary(self):
        result = timing([
            'vlctime sync 0 3',
            'Renderer status: |input|target|Quality|active',
            'vlctime render 100 30',
            'vlctime upload 160 5',
            'vlctime upload 170 6',
            'vlctime render 200 10',
            'Renderer status: |||fallback',
            'vlctime render 210 2',
            'vlctime render malformed',
        ])
        self.assertEqual(result['startup', 'sync'][1], 3)
        self.assertEqual(result['active', 'render_gap'][1], 100)
        self.assertEqual(result['active', 'upload'][0], 2)
        self.assertEqual(result['fallback', 'render'][0], 1)
        self.assertNotIn(('fallback', 'render_gap'), result)

    def test_submit_to_swap_excludes_submit_duration(self):
        result = timing([
            'vlctime submit 100 5',
            'vlctime send 101 10',
            'vlctime swap 135 3',
            'vlctime swap 160 4',
            'vlctime submit 200 10',
            'Renderer status: |||fallback',
            'vlctime swap 260 1',
        ])
        self.assertEqual(result['startup', 'submit_to_swap_gap'], (1, 30, 30, 30))
        self.assertNotIn(('fallback', 'submit_to_swap_gap'), result)

    def test_session(self):
        row = dict(pid=1, startedMs=0, updatedMs=1000, state='playing',
                   scaleState='active', output=[1280, 720], displayed=1,
                   late=1, dropped=0, audioLost=0)
        rows = [row, dict(row, updatedMs=2000, displayed=61),
                dict(row, updatedMs=3000, scaleState='fallback', displayed=121)]
        report = list(history(map(json.dumps, rows)))
        self.assertIn('(121, 1, 0, 0)', report[0])
        self.assertIn('1.000 s sampled', report[1])
        self.assertIn('0.000 s sampled', report[2])
        with self.assertRaises(ValueError):
            list(history(map(json.dumps, reversed(rows))))
        rows[-1]['pid'] = 2
        with self.assertRaises(ValueError):
            list(history(map(json.dumps, rows)))


if __name__ == '__main__':
    unittest.main()

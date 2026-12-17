# SPDX-License-Identifier: GPL-2.0-or-later
import importlib.util
import os
from pathlib import Path
from types import SimpleNamespace
import unittest
from unittest.mock import patch


spec = importlib.util.spec_from_file_location("episodes", Path(__file__).with_name("bluray-episodes.py"))
episodes = importlib.util.module_from_spec(spec)
spec.loader.exec_module(episodes)


class CatalogTest(unittest.TestCase):
    def setUp(self):
        self.args = SimpleNamespace(disc="Example Disc", tvmaze=123, tmdb=456,
                                    season=2, entry=["00801=4:45:00"], reviewed_runtime=False)
        self.primary = [{"season": 2, "number": 4, "name": "The Crossing", "runtime": 45}]
        self.second = {"episodes": [{"season_number": 2, "episode_number": 4,
                                     "name": "The Crossing", "runtime": 46}]}

    def preview(self):
        with patch.dict(os.environ, {"VLCCRAFT_TMDB_TOKEN": "test-only"}), \
                patch.object(episodes, "fetch", side_effect=[self.primary, self.second]) as fetch:
            rows = episodes.preview(self.args)
            self.assertEqual(fetch.call_args_list[0].args, ("https://api.tvmaze.com/shows/123/episodes",))
            self.assertEqual(fetch.call_args_list[1].args,
                             ("https://api.themoviedb.org/3/tv/456/season/2", "test-only"))
            return rows

    def test_match(self):
        self.assertEqual(self.preview(), ["Example Disc\t00801.mpls\t2700\tS02E04 · The Crossing"])

    def test_disagreement(self):
        self.primary[0]["name"] = "Other"
        with self.assertRaisesRegex(ValueError, "disagree"):
            self.preview()

    def test_schedule(self):
        self.primary[0]["runtime"] = 60
        with self.assertRaisesRegex(ValueError, "Runtime"):
            self.preview()
        self.args.reviewed_runtime = True
        self.assertIn("2700", self.preview()[0])

    def test_ambiguous(self):
        self.primary *= 2
        with self.assertRaisesRegex(ValueError, "Ambiguous"):
            self.preview()

    def test_invalid_text(self):
        self.primary[0]["name"] = "bad\tlabel"
        with self.assertRaisesRegex(ValueError, "Invalid"):
            self.preview()


if __name__ == "__main__":
    unittest.main()

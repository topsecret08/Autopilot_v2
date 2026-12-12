from __future__ import annotations

import unittest

from tools import github_stats as gs


SAMPLE = {
    "repo": "owner/repo",
    "generated_at": "2026-12-12T00:00:00+00:00",
    "info": {
        "full_name": "owner/repo",
        "description": "test <script>alert(1)</script>",
        "html_url": "https://github.com/owner/repo",
        "stars": 12,
        "forks": 3,
        "watchers": 4,
        "open_issues": 5,
        "size_kb": 100,
        "created_at": "2026-01-01T00:00:00Z",
        "pushed_at": "2026-12-01T00:00:00Z",
        "default_branch": "main",
        "license": "MIT",
        "topics": ["esp32", "distillation"],
    },
    "views": {
        "count": 100,
        "uniques": 20,
        "views": [
            {"timestamp": "2026-12-10T00:00:00Z", "count": 60, "uniques": 10},
            {"timestamp": "2026-12-11T00:00:00Z", "count": 40, "uniques": 10},
        ],
    },
    "clones": {
        "count": 30,
        "uniques": 5,
        "clones": [
            {"timestamp": "2026-12-10T00:00:00Z", "count": 20, "uniques": 3},
        ],
    },
    "referrers": [{"referrer": "Google", "count": 7, "uniques": 5}],
    "paths": [{"path": "/owner/repo", "title": "repo", "count": 9, "uniques": 6}],
    "releases": [
        {
            "tag": "v1.0.0",
            "name": "Stable",
            "published_at": "2026-12-01T00:00:00Z",
            "prerelease": False,
            "draft": False,
            "url": "https://github.com/owner/repo/releases/tag/v1.0.0",
            "downloads": 7,
            "assets": [
                {
                    "name": "firmware.bin",
                    "size": 1024 * 1024,
                    "downloads": 7,
                    "url": "https://github.com/owner/repo/releases/download/v1.0.0/firmware.bin",
                    "updated_at": "2026-12-01T00:00:00Z",
                }
            ],
        }
    ],
    "totals": {
        "downloads": 7,
        "assets": 1,
        "releases": 1,
        "views": 100,
        "view_uniques": 20,
        "clones": 30,
        "clone_uniques": 5,
    },
    "rate": {"remaining": 10, "limit": 60},
    "errors": {},
}


class GithubStatsTest(unittest.TestCase):
    def test_parse_remote(self):
        self.assertEqual(
            gs.parse_remote("https://github.com/owner/repo.git"), "owner/repo")
        self.assertEqual(
            gs.parse_remote("git@github.com:owner/repo.git"), "owner/repo")
        self.assertIsNone(gs.parse_remote("https://example.com/owner/repo"))

    def test_format_helpers(self):
        self.assertEqual(gs.format_int(1234), "1 234")
        self.assertEqual(gs.format_int(None), "—")
        self.assertEqual(gs.format_size(1024 * 1024), "1.0 МБ")
        self.assertEqual(gs.format_date("2026-12-12T00:00:00Z"), "12.12.2026")

    def test_series_merges_views_and_clones(self):
        rows = gs._series(SAMPLE["views"], SAMPLE["clones"])
        self.assertEqual([r["day"] for r in rows], ["2026-12-10", "2026-12-11"])
        self.assertEqual(rows[0]["views"], 60)
        self.assertEqual(rows[0]["clones"], 20)
        self.assertEqual(rows[1]["clones"], 0)

    def test_render_contains_totals_and_escapes(self):
        out = gs.render_html(SAMPLE)
        self.assertIn("owner/repo", out)
        self.assertIn("Скачивания релизов", out)
        self.assertIn("firmware.bin", out)
        self.assertIn("1.0 МБ", out)
        self.assertIn("&lt;script&gt;alert(1)&lt;/script&gt;", out)
        self.assertNotIn("<script>alert(1)</script>", out)

    def test_render_without_traffic(self):
        data = dict(SAMPLE)
        data["views"] = None
        data["clones"] = None
        data["errors"] = {"views": "нужен токен"}
        out = gs.render_html(data)
        self.assertIn("нужен токен", out)
        self.assertIn("Нет данных traffic", out)


if __name__ == "__main__":
    unittest.main()

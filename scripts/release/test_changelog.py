"""Unit tests of changelog.py (python3 -I -m unittest discover scripts/release)."""

import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import changelog  # noqa: E402


def commit(subject: str, body: str = "", sha: str = "0123456789abcdef") -> changelog.Commit:
    return changelog.parse(changelog.Commit(sha=sha, subject=subject, body=body))


class ParseTest(unittest.TestCase):
    def test_type_scope_and_description(self):
        c = commit("feat(ui): Filialen windows 78 / 79")
        self.assertEqual((c.type, c.scope, c.desc), ("feat", "ui", "Filialen windows 78 / 79"))
        self.assertEqual(c.breaking, [])

    def test_without_scope(self):
        c = commit("docs: integrate round-3 findings")
        self.assertEqual((c.type, c.scope), ("docs", None))

    def test_bang_and_footer_are_breaking(self):
        self.assertEqual(commit("feat(save)!: new sidecar layout").breaking, ["new sidecar layout"])
        c = commit("fix(mods): stricter manifest", "Details.\n\nBREAKING CHANGE: api 0.x mods are refused\n")
        self.assertEqual(c.breaking, ["api 0.x mods are refused"])

    def test_non_conventional_subject_is_kept(self):
        c = commit("Merge the website work")
        self.assertIsNone(c.type)
        self.assertEqual(c.desc, "Merge the website work")


class RenderTest(unittest.TestCase):
    def setUp(self):
        self.commits = [
            commit("feat(sim): port ships", sha="aaaaaaa1"),
            commit("fix(ui): bank per-cent glyph", sha="bbbbbbb2"),
            commit("ci: cache vcpkg", sha="ccccccc3"),
            commit("feat!: drop the old save format", sha="ddddddd4"),
            commit("Initial import", sha="eeeeeee5"),
        ]

    def test_default_sections(self):
        text = changelog.render(self.commits, "1.0.0", "v0.9.0", include_all=False)
        self.assertTrue(text.startswith("## OpenA4 1.0.0\n"))
        self.assertIn("5 commits since v0.9.0.", text)
        self.assertLess(text.index("### Breaking changes"), text.index("### Features"))
        self.assertIn("- **sim:** port ships (aaaaaaa)", text)
        self.assertIn("- drop the old save format (ddddddd)", text)
        self.assertIn("### Fixes", text)
        self.assertNotIn("cache vcpkg", text)  # ci only with --all
        self.assertIn("### Other changes\n\n- Initial import (eeeeeee)", text)

    def test_all_includes_ci(self):
        text = changelog.render(self.commits, None, None, include_all=True)
        self.assertTrue(text.startswith("## Unreleased changes\n"))
        self.assertIn("since the start of the project", text)
        self.assertIn("### Continuous integration\n\n- cache vcpkg (ccccccc)", text)


if __name__ == "__main__":
    unittest.main()

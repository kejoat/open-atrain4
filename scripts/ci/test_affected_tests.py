"""Unit tests for affected_tests.py (the mapping only; no git, no build)."""

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import affected_tests as at  # noqa: E402

DIRS = {"core", "formats", "sim", "app", "cli", "viewer", "mods", "scripting"}
DEPS = {
    "core": set(),
    "formats": {"core"},
    "sim": {"core"},
    "mods": {"core", "formats", "sim"},
    "scripting": {"core", "mods", "sim"},
    "app": {"core", "sim", "mods", "scripting", "viewer"},
    "cli": {"core", "formats", "sim", "mods", "scripting"},
    "viewer": {"core", "formats", "mods"},
}


class ClassifyTest(unittest.TestCase):
    def test_docs_and_website_select_nothing(self):
        self.assertEqual(at.classify(["docs/building.md", "website/src/a.astro", "README.md"], DIRS),
                         (None, set(), set()))

    def test_modding_docs_select_the_cli_doc_checks(self):
        self.assertEqual(at.classify(["docs/modding/rules.md"], DIRS), (None, {"cli"}, set()))

    def test_source_and_test_files(self):
        reason, dirs, files = at.classify(["src/sim/src/a.cpp", "tests/app/bank_test.cpp", "tests/sim/util.hpp"], DIRS)
        self.assertIsNone(reason)
        self.assertEqual(dirs, {"sim"})
        self.assertEqual(files, {"tests/app/bank_test.cpp"})

    def test_unmapped_paths_run_everything(self):
        for f in ("CMakeLists.txt", "cmake/OpenA4Options.cmake", "vcpkg.json", "tests/test_tmp.hpp", "build.ps1",
                  "tests/CMakeLists.txt", "src/CMakeLists.txt"):
            self.assertIsNotNone(at.classify([f], DIRS)[0], f)

    def test_fuzz_sources(self):
        self.assertEqual(at.classify(["tests/fuzz/png_fuzz.cpp", "tests/mods/fuzz/zip_fuzz.cpp"], DIRS)[1], {"fuzz"})


class GraphTest(unittest.TestCase):
    def test_dependents_are_transitive(self):
        self.assertEqual(at.dependents({"formats"}, DEPS), {"formats", "mods", "scripting", "app", "cli", "viewer"})
        self.assertEqual(at.dependents({"app"}, DEPS), {"app"})

    def test_module_graph_of_the_repository(self):
        deps = at.module_graph(Path(__file__).resolve().parents[2])
        self.assertIn("core", deps["sim"])
        self.assertIn("viewer", deps["app"])  # oa4::viewer_data lives in src/viewer
        self.assertEqual(deps["core"], set())


class SelectTest(unittest.TestCase):
    def test_selection(self):
        tests = [{"name": n} for n in ("a", "b", "cli.x", "viewer.y", "fuzz-smoke.png", "oa4_tests.shuffled", "c")]
        catch = {"a": "C:\\r\\tests\\sim\\a_test.cpp", "b": "../../../tests/app/bank_test.cpp", "c": "/x/tests/ui/c.cpp"}
        self.assertEqual(at.select(tests, catch, {"sim", "cli"}, set()), [1, 3, 5])
        self.assertEqual(at.select(tests, catch, set(), {"tests/app/bank_test.cpp"}), [2])


if __name__ == "__main__":
    unittest.main()

"""Unit tests for check_no_game_data.py. Run: py -3 -I -m unittest discover scripts/ci"""
import base64
import hashlib
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_no_game_data as g  # noqa: E402


class GuardTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.root = Path(self._tmp.name)
        self.addCleanup(self._tmp.cleanup)

    def put(self, name: str, data: bytes) -> str:
        (self.root / name).parent.mkdir(parents=True, exist_ok=True)
        (self.root / name).write_bytes(data)
        return name

    def check(self, name, known=frozenset()):
        return g.check_file(name, self.root, known)

    def test_clean_file(self):
        self.assertEqual(self.check(self.put("src/a.cpp", b"int main() {}\n")), [])

    def test_extension_case_insensitive(self):
        for n in ("a.DAT", "b.dat", "c.Exe", "d.256", "e.iso"):
            self.assertTrue(self.check(self.put(n, b"x")), n)

    def test_size_limit(self):
        self.assertTrue(self.check(self.put("big.txt", b"a" * (g.MAX_BYTES + 1))))
        self.assertEqual(self.check(self.put("ok.txt", b"a" * g.MAX_BYTES)), [])

    def test_size_exempt_keeps_other_checks(self):
        rel = sorted(g.SIZE_EXEMPT)[0]
        data = b"\0" + b"a" * g.MAX_BYTES
        self.assertEqual(self.check(self.put(rel, data)), [])
        self.assertTrue(self.check(self.put(rel, data), frozenset({hashlib.sha256(data).hexdigest()})))

    def test_known_hash_even_when_renamed(self):
        data = b"pretend game file"
        known = frozenset({hashlib.sha256(data).hexdigest()})
        self.assertTrue(self.check(self.put("docs/innocent.txt", data), known))

    def test_deny_word(self):
        word = base64.b64decode(g._DENY_B64[2]).decode()
        self.assertTrue(self.check(self.put("docs/x.md", f"get it from a {word.upper()} site".encode())))
        self.assertTrue(self.check(self.put("docs/y.md", f"{word} ".encode())))

    def test_deny_word_not_in_binary(self):
        self.assertEqual(self.check(self.put("t.png", b"\0\1" + g.DENY_WORDS[0].encode())), [])

    def test_all_words_decode(self):
        self.assertEqual(len(g.DENY_WORDS), 5)
        self.assertTrue(all(w == w.lower() and w for w in g.DENY_WORDS))

    def test_deleted_file_ignored(self):
        self.assertEqual(self.check("does/not/exist.dat"), [])

    def test_load_hashes(self):
        p = self.root / "h.txt"
        p.write_text("# c\n\nABCDEF\n", encoding="utf-8")
        self.assertEqual(g.load_known_hashes(p), frozenset({"abcdef"}))
        with self.assertRaises(FileNotFoundError):
            g.load_known_hashes(self.root / "missing.txt")

    def test_run_exit_codes(self):
        self.assertEqual(g.run(self.root, [self.put("a.txt", b"hi")], frozenset()), 0)
        self.assertEqual(g.run(self.root, [self.put("a.DAT", b"hi")], frozenset()), 1)


if __name__ == "__main__":
    unittest.main()

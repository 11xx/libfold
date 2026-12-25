"""Check the rule lists that script files hand to the C handlers."""

import pathlib
import re
import sys
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))

import foldgen  # noqa: E402


def load(kind: str, value) -> foldgen.Rules:
    rules = foldgen.Rules()
    rules.load("xx", {kind: {"list": value}})
    return rules


class RuleLists(unittest.TestCase):
    def test_every_list_has_a_reader(self) -> None:
        names = re.findall(r"^    (FOLD_RULE_\w+) = \d+,$", (ROOT / "src/fold_rule_names.h").read_text(), re.M)
        names = [name for name in names if name not in
                 ("FOLD_RULE_FIRST_SEQUENCE", "FOLD_RULE_FIRST_SPELLING", "FOLD_RULE_COUNT")]
        handlers = "".join(path.read_text(encoding="utf-8") for path in (ROOT / "src").glob("*.c"))
        unread = [name for name in names if not re.search(rf"\b{name}\b", handlers)]
        self.assertGreater(len(names), 40)
        self.assertEqual(unread, [])

    def test_records(self) -> None:
        self.assertEqual(load("sets", "ba").records(None)[1], [(97, 0), (98, 0)])
        self.assertEqual(load("pairs", {"b": "dc", "a": "e"}).records(None)[1], [(97, 101), (98, 99), (98, 100)])
        self.assertEqual(load("sequences", ["ab", "a"]).records(len)[1], [(2, 0), (1, 0)])
        self.assertEqual(load("spellings", {"b": "x", "a": ""}).records(len)[1], [(97, 0), (98, 1)])

    def test_mistakes_are_refused(self) -> None:
        for kind, value, message in (
            ("sets", "aba", "repeated a"),
            ("sets", "", "expected a string"),
            ("sequences", ["a", "ab"], "can never match"),
            ("sequences", ["a", "a"], "can never match"),
            ("spellings", {"ab": "x"}, "is not one letter"),
            ("spellings", {"a": "X"}, "is not one letter"),
            ("lists", "a", "unknown kind"),
        ):
            with self.subTest(kind=kind, value=value), self.assertRaisesRegex(SystemExit, message):
                load(kind, value)


if __name__ == "__main__":
    unittest.main()

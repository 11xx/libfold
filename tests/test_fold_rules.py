"""Check the rule lists that script files hand to the C handlers."""

import pathlib
import re
import sys
import tempfile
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
        names = re.findall(r"^    (FOLD_(?:SET|PAIRS|LETTERS|SEQUENCE|SPELLING)_\w+) = \d+,$",
                           (ROOT / "src/fold_rule_names.h").read_text(), re.M)
        handlers = "".join(path.read_text(encoding="utf-8") for path in (ROOT / "src").glob("*.c"))
        unread = [name for name in names if not re.search(rf"\b{name}\b", handlers)]
        self.assertGreater(len(names), 40)
        self.assertEqual(unread, [])

    def test_rules_of_every_script_file_are_loaded(self) -> None:
        tables = ROOT / "data/tables"
        declared = 0
        for path in [*tables.glob("*.json"), tables / "han/rules.json", tables / "ja/rules.json"]:
            table = foldgen.load_json(path)
            rules = table if path.name == "rules.json" else table.get("rules", {})
            declared += sum(len(foldgen.without_doc(named)) for named in foldgen.without_doc(rules).values())
        self.assertEqual(len(foldgen.Generator(tables).rules.names()), declared)

    def test_abjad_readings_require_sorted_unique_words_and_known_flags(self) -> None:
        with tempfile.TemporaryDirectory() as folder:
            path = pathlib.Path(folder) / "arabic.tsv"
            for rows in ("ب\tb\tb\nا\ta\ta", "ب\tb\tb\nب\tb\tb", "ب\tb\tb\nا\ta\ta\tother", "ب\tb\tb\tinvalid", "ب\tb\tb\tregional"):
                with self.subTest(rows=rows), self.assertRaises(SystemExit):
                    path.write_text(rows, encoding="utf-8")
                    foldgen.load_abjad_words(path.parent)

    def test_abjad_regional_readings_follow_the_plain_word(self) -> None:
        with tempfile.TemporaryDirectory() as folder:
            for name in ("arabic", "persian", "urdu", "hebrew", "syriac"):
                (pathlib.Path(folder) / f"{name}.tsv").write_text("", encoding="utf-8")
            (pathlib.Path(folder) / "arabic.tsv").write_text("ب\tb\tb\n", encoding="utf-8")
            (pathlib.Path(folder) / "urdu.tsv").write_text("ب\tba\tbe\tregional\n", encoding="utf-8")
            loaded = [(row, flag) for _, row, flag in foldgen.load_abjad_words(pathlib.Path(folder))]
        self.assertEqual(loaded, [(["ب", "b", "b"], ""), (["ب", "ba", "be"], "regional")])

    def test_hebrew_variants(self) -> None:
        for word, reading, variant in (("שחור", "shachor", "shahor"), ("רחמים", "rahamim", "rachamim"),
                                       ("הלכה", "halacha", "halakha"), ("שלום", "shalom", "shalom"),
                                       ("החבר", "hahaver", "hahaver"), ("חכם", "chacham", "chacham"),
                                       ("כתב", "katav", "katav")):
            with self.subTest(word=word):
                self.assertEqual(foldgen.hebrew_variant(word, reading), variant)

    def test_abjad_shape_positions(self) -> None:
        rules = foldgen.Rules()
        rules.load("abjad", {"sequences": {"arabic_patterns": [["CاCC", "1a3i4"], ["CCC", "1a23"]]}})
        groups = rules.lists["sequences"][0][1]
        self.assertEqual(groups[7], ("CCC=1a23", 0))
        self.assertEqual(groups[9], ("CاCC=1a3i4", 0))
        for rows in [[["CاCC", "12"]], [["CC", "13"]], [["CC", "1"], ["CC", "2"]]]:
            with self.subTest(rows=rows), self.assertRaises(SystemExit):
                rules.load("abjad", {"sequences": {"arabic_patterns": rows}})

    def test_indic_words(self) -> None:
        def words(rows):
            rules = foldgen.Rules()
            rules.load("brahmic", {"sequences": {"indic_words": rows}})
            return rules.lists["sequences"][0][1]
        self.assertEqual(words(["राम রাম=ram", "रामू=ramu"]),
                         [("रामू=ramu", 0), ("राम=ram", 0), ("রাম=ram", 0)])
        for rows in (["राम"], ["राम=Ram"], ["राम=ram", "राम=rama"], ["ড়া=ra", "ড়া=da"]):
            with self.subTest(rows=rows), self.assertRaises(SystemExit):
                words(rows)

    def test_records(self) -> None:
        self.assertEqual(load("sets", "ba").records(None)[1], [(97, 0), (98, 0)])
        self.assertEqual(load("pairs", {"b": "dc", "a": "e"}).records(None)[1], [(97, 101), (98, 99), (98, 100)])
        self.assertEqual(load("letters", {"b": "c", "a": "b"}).records(None)[1], [(97, 98), (98, 99)])
        self.assertEqual(load("sequences", ["ab", "a"]).records(len)[1], [(2, 0), (1, 0)])
        self.assertEqual(load("spellings", {"b": "x", "a": ""}).records(len)[1], [(97, 0), (98, 1)])

    def test_the_kind_is_part_of_the_contract(self) -> None:
        as_pairs, as_sequences = load("pairs", {"a": "b"}), load("sequences", ["ab"])
        self.assertNotEqual(as_pairs.digest(), as_sequences.digest())
        self.assertIn("FOLD_PAIRS_XX_LIST", as_pairs.c_names())
        self.assertNotIn("FOLD_PAIRS_XX_LIST", as_sequences.c_names())

    def test_han_readings_fit_the_reader(self) -> None:
        syllables = [first + "a" for first in "bpmfdtnlgkhjqxzcs"]
        foldgen.check_han_reading_counts({"甲": syllables[:16]}, {"甲": syllables[0]}, {})
        foldgen.check_han_reading_counts({"甲": syllables[:9], "乙": syllables[2:16]}, {}, {"甲": "乙"})
        for lists, partners in (({"甲": syllables}, {}), ({"甲": syllables[:9], "乙": syllables[8:]}, {"甲": "乙"})):
            with self.subTest(partners=partners), self.assertRaisesRegex(SystemExit, "^甲: 17 toneless"):
                foldgen.check_han_reading_counts(lists, {}, partners)

    def test_sound_classes(self) -> None:
        def classes(rows):
            return foldgen.Rules._sequences("sound rules: sequences.classes", rows)

        letters = [f"{c}=S" for c in "abcdefghijklmnopqrstuvwxyz"]
        self.assertEqual(classes(["sch=S", "sh=S", "^s=Z", *letters])[18], ("sch=S sh=S ^s=Z s=S", 0))
        for rows in (letters[:-1], letters + ["sh=S"], ["sh=S", "sh=S", *letters],
                     ["sh=S", "^sha=S", *letters], ["sh=SSS", *letters], ["sh=1", *letters],
                     ["sh=A", *letters], ["sh=", *letters], ["SH=S", *letters]):
            with self.subTest(rows=rows), self.assertRaises(SystemExit):
                classes(rows)
        with self.assertRaises(SystemExit):
            foldgen.Rules().load("sound", {"letters": {"long": {"B": "a"}}})

    def test_mistakes_are_refused(self) -> None:
        for kind, value, message in (
            ("sets", "aba", "repeated a"),
            ("sets", "", "expected a string"),
            ("sets", ["a"], "expected a string"),
            ("pairs", {"ab": "c"}, "'ab' is not one letter"),
            ("pairs", {"a": ["c"]}, "expected a string"),
            ("pairs", ["ab"], "expected an object"),
            ("letters", {"a": "bc"}, "'bc' is not one letter"),
            ("sequences", "abc", "expected a list"),
            ("sequences", [""], "is not a string of letters"),
            ("sequences", [3], "3 is not a string of letters"),
            ("sequences", ["a", "ab"], "can never match"),
            ("sequences", ["a", "a"], "can never match"),
            ("spellings", {"ab": "x"}, "'ab' is not one letter"),
            ("spellings", {"a": "X"}, "is not spelled in a-z"),
            ("spellings", {"a": 3}, "is not spelled in a-z"),
            ("spellings", {}, "empty"),
            ("lists", "a", "unknown kind"),
        ):
            with self.subTest(kind=kind, value=value), self.assertRaisesRegex(SystemExit, f"^xx rules.*{message}"):
                load(kind, value)
        for table in (["sets"], {"sets": "abc"}):
            with self.subTest(table=table), self.assertRaisesRegex(SystemExit, "^xx rules.*expected an object"):
                foldgen.Rules().load("xx", table)


if __name__ == "__main__":
    unittest.main()

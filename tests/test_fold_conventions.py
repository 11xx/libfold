"""Check that the generator refuses mistakes in the convention tables."""

import copy
import json
import pathlib
import shutil
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))

import foldgen  # noqa: E402

CONVENTIONS = foldgen.load_json(ROOT / "data/tables/conventions.json")
EXAMPLE = {"id": 255, "default": False, "name": "latin-example", "script": "LatinAlt", "reading": 1, "kind": "transliteration",
           "languages": ["es"], "summary": "n with a tilde as ny"}


class Conventions(unittest.TestCase):
    def test_mistakes_are_refused(self) -> None:
        for change, message in (
            ({"default": 1}, "not a value of type bool"),
            ({"reading": 8}, "does not fit the token style field"),
            ({"id": 0}, "repeated id"),
            ({"id": 256}, "id must be 0 to 255"),
            ({"id": 254}, "id 254 belonged to a retired convention"),
            ({"name": "Spanish"}, "a name is"),
            ({"script": "Latin"}, "script must be one of"),
            ({"reading": 7}, "LatinAlt has no reading 7; it has 1, 2, 3, 4, 5, 6"),
            ({"kind": "other"}, "kind must be"),
            ({"languages": "es"}, "languages is"),
            ({"languages": ["Spanish"]}, "languages are ISO 639 codes"),
            ({"languages": [], "default": True}, "a default convention lists at least one language"),
            ({"reading": True}, "reading is True"),
            ({"summary": 0}, "summary is 0"),
            ({"script": "Greek"}, "only Latin conventions can share a reading"),
        ):
            table = copy.deepcopy(CONVENTIONS)
            table["retired"] = [254]
            table["conventions"].append(EXAMPLE | change)
            with self.subTest(change=change), self.assertRaisesRegex(SystemExit, message):
                foldgen.load_conventions(table)

    def test_a_convention_can_be_left_to_its_name(self) -> None:
        table = copy.deepcopy(CONVENTIONS)
        table["conventions"].append(EXAMPLE | {"languages": []})
        self.assertIn([], [row["languages"] for row in foldgen.load_conventions(table) if row["id"] == EXAMPLE["id"]])

    def test_no_language_selects_what_the_links_did_not_learn(self) -> None:
        languages = {row["name"]: row["languages"] for row in CONVENTIONS["conventions"]}
        self.assertEqual([languages[name] for name in ("arabic-long-vowels", "cyrillic-western")], [[], []])

    def test_cyrillic_languages_follow_the_national_rows(self) -> None:
        row = {"script": "Cyrillic", "reading": 3, "languages": ["sr", "cnr"], "id": 101}
        rows = [row, row | {"reading": 1, "id": 12}]
        self.assertEqual(foldgen.cyrillic_languages(rows), {"sr": 101, "cnr": 101})
        with self.assertRaisesRegex(SystemExit, "multiple national Cyrillic readings for sr"):
            foldgen.cyrillic_languages(rows + [row | {"id": 115}])

    def test_default_is_required(self) -> None:
        table = copy.deepcopy(CONVENTIONS)
        del table["conventions"][0]["default"]
        with self.assertRaisesRegex(SystemExit, "expected the fields .*default"):
            foldgen.load_conventions(table)

    def test_retired_ids_are_numbers(self) -> None:
        with self.assertRaisesRegex(SystemExit, "retired is a list of ids"):
            foldgen.load_conventions(CONVENTIONS | {"retired": ["254"]})

    def test_every_reading_needs_a_name(self) -> None:
        table = copy.deepcopy(CONVENTIONS)
        table["conventions"] = [row for row in table["conventions"] if row["name"] != "lao-french"]
        with self.assertRaisesRegex(SystemExit, "no convention names reading 2 of Lao"):
            foldgen.load_conventions(table)

    def generate(self, letters: dict) -> foldgen.Generator:
        with tempfile.TemporaryDirectory(dir=ROOT / "build") as directory:
            data = pathlib.Path(directory) / "data"
            shutil.copytree(ROOT / "data/tables", data / "tables")
            for name in ("ucd", "unihan"):
                (data / name).symlink_to(ROOT / "data" / name)
            conventions, latin = copy.deepcopy(CONVENTIONS), foldgen.load_json(data / "tables/latin.json")
            conventions["conventions"].append(EXAMPLE)
            latin["alternates"]["latin-example"] = letters
            (data / "tables/conventions.json").write_text(json.dumps(conventions), encoding="utf-8")
            (data / "tables/latin.json").write_text(json.dumps(latin), encoding="utf-8")
            return foldgen.Generator(data / "tables")

    def test_latin_spellings(self) -> None:
        for letters, message in (
            ({"\u00f1": 0}, "is spelled 0, not in a-z"),
            ({"\u00f1": ""}, "is spelled '', not in a-z"),
            ({"\u00d1": "ny"}, "is not one lower-case Latin letter"),
            ({"n\u0303": "ny"}, "is not one lower-case Latin letter"),
            ({"n": "ny"}, "is not one lower-case Latin letter"),
            ({"\u0447": "x"}, "is not one lower-case Latin letter"),
            ({"\ufb03": "ffi"}, "is not one lower-case Latin letter"),
            ({"\uff4e": "ny"}, "is not one lower-case Latin letter"),
            ({"\u00fc": "u"}, "a convention with the same reading spells it ue"),
        ):
            with self.subTest(letters=letters), self.assertRaisesRegex(SystemExit, message):
                self.generate(letters)

    def test_a_vietnamese_letter_stays_vietnamese(self) -> None:
        generator = self.generate({"\u0103": "ah", "\u00f1": "ny"})
        self.assertEqual(generator.script_of("\u0103"), foldgen.S["LatinViAlt"])
        self.assertEqual(generator.script_of("\u00f1"), foldgen.S["LatinAlt"])
        for capital, letter in (("\u0102", "\u0103"), ("\u00d1", "\u00f1")):
            self.assertEqual(generator.entry_for(ord(capital))[1], letter)


if __name__ == "__main__":
    unittest.main()

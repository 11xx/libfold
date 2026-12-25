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
SPANISH = {"id": 200, "name": "latin-spanish", "script": "LatinAlt", "reading": 1, "kind": "transliteration",
           "languages": ["es"], "summary": "n with a tilde as ny"}


class Conventions(unittest.TestCase):
    def test_mistakes_are_refused(self) -> None:
        for change, message in (
            ({"id": 0}, "repeated id"),
            ({"id": 256}, "id must be 0 to 255"),
            ({"id": 77}, "id 77 belonged to a retired convention"),
            ({"name": "Spanish"}, "a name is"),
            ({"script": "Latin"}, "script must be one of"),
            ({"reading": 3}, "LatinAlt has no reading 3; it has 1, 2"),
            ({"kind": "other"}, "kind must be"),
            ({"languages": []}, "one or more ISO 639 codes"),
            ({"script": "Greek"}, "only Latin conventions can share a reading"),
        ):
            table = copy.deepcopy(CONVENTIONS)
            table["retired"] = [77]
            table["conventions"].append(SPANISH | change)
            with self.subTest(change=change), self.assertRaisesRegex(SystemExit, message):
                foldgen.load_conventions(table)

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
            conventions["conventions"].append(SPANISH)
            latin["alternates"]["latin-spanish"] = letters
            (data / "tables/conventions.json").write_text(json.dumps(conventions), encoding="utf-8")
            (data / "tables/latin.json").write_text(json.dumps(latin), encoding="utf-8")
            return foldgen.Generator(data / "tables")

    def test_latin_spellings(self) -> None:
        for letters, message in (
            ({"\u00f1": 0}, "is spelled 0, not in a-z"),
            ({"\u00f1": ""}, "is spelled '', not in a-z"),
            ({"\u00d1": "ny"}, "is not one lower-case letter"),
            ({"n\u0303": "ny"}, "is not one lower-case letter"),
            ({"n": "ny"}, "is not one lower-case letter"),
            ({"\u00fc": "u"}, "a convention with the same reading spells it ue"),
        ):
            with self.subTest(letters=letters), self.assertRaisesRegex(SystemExit, message):
                self.generate(letters)

    def test_a_vietnamese_letter_stays_vietnamese(self) -> None:
        generator = self.generate({"\u0103": "ah", "\u00f1": "ny"})
        self.assertEqual(generator.script_of("\u0103"), foldgen.S["LatinViAlt"])
        self.assertEqual(generator.script_of("\u00f1"), foldgen.S["LatinAlt"])


if __name__ == "__main__":
    unittest.main()

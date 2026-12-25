"""Check tools/ucd.py against Python's own database when both hold one Unicode version."""

import pathlib
import random
import sys
import unicodedata
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent.parent / "tools"))

import ucd  # noqa: E402

FORMS = ("NFC", "NFD", "NFKC", "NFKD")
SCALARS = [cp for cp in range(0x110000) if not 0xD800 <= cp <= 0xDFFF]


class UcdFixedCases(unittest.TestCase):
    def test_properties(self) -> None:
        self.assertEqual(ucd.category("\u4e00"), "Lo")
        self.assertEqual(ucd.category("\u0378"), "Cn")
        self.assertEqual(ucd.name("\ud55c", ""), "HANGUL SYLLABLE HAN")
        self.assertEqual(ucd.name("\u4e00", ""), "CJK UNIFIED IDEOGRAPH-4E00")
        self.assertEqual(ucd.lower("\u0130\u03a3"), "i\u0307\u03c3")

        self.assertEqual(ucd.name("\U00017000", ""), "TANGUT IDEOGRAPH-17000")

    def test_official_normalization_corpus(self) -> None:
        checked = 0
        for row in ucd._rows("NormalizationTest.txt"):
            if len(row) < 5:
                continue
            columns = ["".join(chr(int(cp, 16)) for cp in field.split()) for field in row[:5]]
            for form, expected in (("NFC", (1, 1, 1, 3, 3)), ("NFD", (2, 2, 2, 4, 4)),
                                   ("NFKC", (3,) * 5), ("NFKD", (4,) * 5)):
                for text, want in zip(columns, expected):
                    self.assertEqual(ucd.normalize(form, text), columns[want], f"{form} {row[:5]}")
            checked += 1
        self.assertGreater(checked, 19000)

    def test_normalization(self) -> None:
        self.assertEqual(ucd.normalize("NFC", "\u1112\u1161\u11ab"), "\ud55c")
        self.assertEqual(ucd.normalize("NFD", "\u1ea5"), "a\u0302\u0301")
        self.assertEqual(ucd.normalize("NFC", "\u0915\u093c"), "\u0915\u093c")
        self.assertEqual(ucd.normalize("NFKC", "\ufb01"), "fi")


@unittest.skipUnless(unicodedata.unidata_version == ucd.unidata_version, "Python has another Unicode version")
class UcdMatchesPython(unittest.TestCase):
    def test_every_scalar(self) -> None:
        for ch in map(chr, SCALARS):
            if ucd.name(ch, "").startswith("TANGUT IDEOGRAPH-"):
                continue  # unicodedata leaves these unnamed.
            actual = (ucd.category(ch), ucd.name(ch, ""), ucd.combining(ch), ucd.decimal(ch, None), ucd.lower(ch))
            expected = (unicodedata.category(ch), unicodedata.name(ch, ""), unicodedata.combining(ch),
                        unicodedata.decimal(ch, None), ch.lower())
            self.assertEqual(actual, expected, f"U+{ord(ch):04X}")
            self.assertEqual(ucd.decomposition(ch), unicodedata.decomposition(ch), f"U+{ord(ch):04X}")
            for form in FORMS:
                self.assertEqual(ucd.normalize(form, ch), unicodedata.normalize(form, ch), f"{form} U+{ord(ch):04X}")

    def test_random_sequences(self) -> None:
        rng = random.Random(16)
        marks = [chr(cp) for cp in SCALARS if unicodedata.combining(chr(cp))]
        bases = [chr(cp) for cp in SCALARS if unicodedata.decomposition(chr(cp))]
        jamo = [chr(cp) for cp in range(0x1100, 0x1200)] + ["\uac00", "\ud55c"]
        for _ in range(40000):
            text = "".join(rng.choice(rng.choice((marks, marks, bases, jamo, "aeo"))) for _ in range(rng.randint(2, 7)))
            for form in FORMS:
                self.assertEqual(ucd.normalize(form, text), unicodedata.normalize(form, text), ascii(text))


if __name__ == "__main__":
    unittest.main()

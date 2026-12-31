#!/usr/bin/env python3
"""Compile libfold tables into MZFT binary format and C array includes.

Reads the script JSON tables in data/tables/, authored Han tables in
data/tables/han/, Japanese tables in data/tables/ja/, optional Unihan tables in
data/unihan/, and the Unicode Character Database in data/ucd/, and emits one
little-endian binary blob (MZFT) documented in data/FORMAT.md.

Usage:
  tools/foldgen.py <tables-dir> [--profile full|unlicense-core]
                   [--binary FILE] [--c-array FILE]
"""

import argparse
import bisect
import hashlib
import json
import pathlib
import re
import struct
import sys
from typing import Optional

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))

import ucd  # noqa: E402

# Entry layout (data/FORMAT.md and src/fold_internal.h).

KEEP, CHAR, POOL, DROP, SCRIPT, EXPAND = range(6)

SCRIPTS = [
    "None", "Inherited", "Latin", "LatinAlt", "Greek", "Cyrillic", "CyrillicUk",
    "CyrillicBe", "CyrillicSr", "Armenian", "Georgian", "Hebrew", "Arabic", "Syriac",
    "Thaana", "Brahmic", "Thai", "Lao", "Tibetan", "Kana", "Han", "Hangul", "ArabicFa",
    "LatinVi", "LatinViAlt",
]
S = {name: i for i, name in enumerate(SCRIPTS)}

PAYLOAD_BITS = 17
MAX_LEN = 63

PROFILE_FULL = 1
PROFILE_UNLICENSE_CORE = 2
CORE_HAN_FILES = ("gb2312.tsv", "big5.tsv", "jis.tsv", "ksx.tsv")

# Unified ideograph output ranges; reference graphs may contain other vertices.
UNIFIED_HAN_RANGES = [
    (0x3400, 0x4DBF), (0x4E00, 0x9FFF), (0x20000, 0x2A6DF), (0x2A700, 0x2B73F),
    (0x2B740, 0x2B81F), (0x2B820, 0x2CEAF), (0x2CEB0, 0x2EBEF), (0x2EBF0, 0x2EE5F),
    (0x30000, 0x3134F), (0x31350, 0x323AF),
]

BINARY_MAGIC = b"MZFT"
BINARY_VERSION = 7

KANA_KINDS = [
    "None", "Syllable", "Moraic", "Small", "Sokuon", "Long", "Iteration",
    "VoicedIteration", "Dakuten", "Handakuten",
]
GREEK_PAIR_KINDS = ["Plain", "Initial", "Voicing", "Edge", "Customary"]
THAI_ROLES = [
    "None", "Consonant", "Pre", "Above", "Post", "Tone", "Silencer", "Repeat",
    "Letter", "Cluster", "Space",
]
TIBETAN_ROLES = ["None", "Base", "Subjoined", "Vowel", "Coda", "Tsheg"]
ABJAD_ROLE_NAMES = [
    "None", "Consonant", "Alef", "Ain", "Waw", "Yeh", "Maksura", "Marbuta",
    "Hamza", "VowelLetter", "He", "Shin", "Vowel", "Shadda", "Sukun", "Dagesh",
    "ShinDot", "SinDot", "Rafe", "Geresh", "Sheva",
]
BRAHMIC_ROLES = [
    "None", "Consonant", "Vowel", "Sign", "Virama", "Anusvara", "Candrabindu",
    "Visarga", "Nukta", "Medial", "Final", "Geminate", "Silencer", "Shifter",
    "PreSign",
]
CONVENTION_KINDS = ["transliteration", "expansion"]
MAX_CONVENTIONS = 256
CONVENTION_OPT_IN = 4
MAX_STYLES = 8  # One bit per style, including the primary fold, in a token style field.
MAX_WORD_LENGTH = 63
MAX_HAN_READINGS = 16
# The alternate readings each script handler writes. Each needs a convention.
SCRIPT_READINGS = {
    "LatinAlt": {1, 2, 3, 4, 5, 6}, "Greek": {1, 2, 3, 4, 5}, "Cyrillic": {1, 2, 3, 4, 5, 6, 7},
    "Armenian": {1, 2, 3, 4},
    "Georgian": {1}, "Hebrew": {1, 2, 3, 4}, "Arabic": {1, 2, 3, 4, 5}, "Syriac": {1, 2}, "Thaana": {1, 2},
    "Brahmic": {1, 2, 3, 4, 5}, "Thai": {1, 2, 3, 4, 5}, "Lao": {1, 2, 3, 4, 5}, "Tibetan": {1, 2, 3, 4, 5}, "Kana": {1, 2},
    "Han": {3, 4, 5, 6, 7, 8}, "Hangul": {1, 2, 3},
}

THAI_VOWELS = [
    "A", "I", "II", "UE", "UEE", "U", "UU", "E", "AE", "O", "OO", "IA", "UEA", "UA",
    "OE", "OEI", "AI", "AO", "AM", "IMPLICIT_A", "IMPLICIT_O", "RUE", "LUE", "RI",
]

BRAHMIC_READINGS = ["plain", "north", "bengali", "south", "khmer"]

CEXT_EXTEND = 1
CEXT_LINKER = 2

JA_VERB_CLASSES = {
    "": 0, "0": 0, "raw": 0,
    "1": 1, "v5k": 1,
    "2": 2, "v5g": 2,
    "3": 3, "v5s": 3,
    "4": 4, "v5t": 4,
    "5": 5, "v5n": 5,
    "6": 6, "v5b": 6,
    "7": 7, "v5m": 7,
    "8": 8, "v5r": 8,
    "9": 9, "v5u": 9,
    "10": 10, "v1": 10,
    "11": 11, "adj-i": 11, "adji": 11,
    "12": 12, "v5k-s": 12, "v5k_s": 12, "v5ks": 12,
}


def merge_ranges(ranges: list[tuple[int, int]]) -> list[tuple[int, int]]:
    if not ranges:
        return []
    ordered = sorted(ranges)
    merged: list[tuple[int, int]] = [ordered[0]]
    for lo, hi in ordered[1:]:
        prev_lo, prev_hi = merged[-1]
        if lo <= prev_hi + 1:
            merged[-1] = (prev_lo, max(prev_hi, hi))
        else:
            merged.append((lo, hi))
    return merged


def in_ranges(cp: int, ranges) -> bool:
    return any(lo <= cp <= hi for lo, hi in ranges)


def is_unified_han(ch: str, ranges=None) -> bool:
    """Test whether the vendored Unicode database assigns this ideograph."""
    return (
        len(ch) == 1
        and in_ranges(ord(ch), UNIFIED_HAN_RANGES if ranges is None else ranges)
        and ucd.category(ch) == "Lo"
    )


def pack(kind: int, script: int, payload: int = 0, length: int = 0, decomp: bool = False) -> int:
    assert 0 <= payload < (1 << PAYLOAD_BITS), payload
    assert 0 <= length <= MAX_LEN, length
    return kind | (script << 3) | (int(decomp) << 8) | (length << 9) | (payload << 15)


def unpack(entry: int) -> tuple[int, int, int, int, int]:
    return entry & 7, (entry >> 3) & 31, (entry >> 8) & 1, (entry >> 9) & 63, entry >> 15


# Input loaders.


def load_json(path: pathlib.Path) -> dict:
    def reject_duplicates(pairs):
        seen = {}
        for key, value in pairs:
            if key in seen:
                sys.exit(f"{path}: duplicate key {key!r}")
            seen[key] = value
        return seen

    with open(path, encoding="utf-8") as f:
        return json.load(f, object_pairs_hook=reject_duplicates)


def tsv_rows(path: pathlib.Path, columns: int | tuple[int, ...], *, sections: tuple[str, ...] = ()):
    accepted = (columns,) if isinstance(columns, int) else columns
    expected = " or ".join(str(count) for count in accepted)
    section = sections[0] if sections else None
    with open(path, encoding="utf-8") as f:
        for line_number, line in enumerate(f, 1):
            line = line.rstrip("\n")
            if sections and line.startswith("# ["):
                section = line[3:-1]
                if not line.endswith("]") or section not in sections:
                    sys.exit(f"{path}:{line_number}: invalid section {line!r}")
                continue
            if not line.strip() or line.startswith("#"):
                continue
            fields = line.split("\t")
            if len(fields) not in accepted:
                sys.exit(f"{path}:{line_number}: expected {expected} tab-separated fields")
            yield (line_number, fields, section) if sections else (line_number, fields)


# A single byte that no native spelling has, so a regional record sorts directly after the plain one.
ABJAD_REGIONAL_MARK = "+"


def load_abjad_words(directory: pathlib.Path) -> list[tuple[str, list[str], str]]:
    words = []
    distinct = []
    regional = []
    for language in ("arabic", "persian", "urdu", "hebrew", "syriac"):
        path = directory / (language + ".tsv")
        previous = ""
        for line, fields in tsv_rows(path, (3, 4)):
            label = f"{path}:{line}"
            if not fields[0] or fields[0] <= previous:
                sys.exit(f"{label}: expected a nonempty word in strictly increasing order")
            previous = fields[0]
            flag = fields[3] if len(fields) == 4 else ""
            if flag == "article":
                if language != "arabic" or not fields[0].startswith("ال") or not fields[1]:
                    sys.exit(f"{label}: expected an Arabic name beginning with ال")
                fields[1] = "al" + fields[1]
            elif flag == "regional":
                if language not in ("persian", "urdu"):
                    sys.exit(f"{label}: only a Persian or Urdu reading can be regional")
            elif flag and flag != "exact":
                sys.exit(f"{label}: fourth field must be exact, regional or article")
            if language == "hebrew" and fields[1] == fields[2]:
                fields[2] = hebrew_variant(fields[0], fields[1])
            group = distinct if flag == "exact" else regional if flag == "regional" else words
            group.append((label, fields[:3], flag))
    return words + regional + distinct


def hebrew_variant(word: str, reading: str) -> str:
    """The other common spelling of a guttural: h or ch for het, ch or kh for a soft kaf."""
    het = word.count("ח")
    soft = len(re.findall("[כך]", word))
    if het and not soft:
        if reading.count("ch") == het:
            return reading.replace("ch", "h")
        single = "(?<![cgkpst])h"
        if "ה" not in word and len(re.findall(single, reading)) == het:
            return re.sub(single, "ch", reading)
    elif soft and not het and "'" not in word:
        return reading.replace("ch", "kh")
    return reading


def toneless_pinyin(reading: str) -> Optional[str]:
    plain = "".join(
        ch for ch in ucd.normalize("NFD", reading)
        if not ucd.category(ch).startswith("M")
    ).lower()
    return plain if plain and plain.isascii() and plain.isalpha() else None


def load_authored_han(
    directory: pathlib.Path,
    allowed_files: Optional[tuple[str, ...]] = None,
) -> tuple[dict[str, tuple[list[str], str]], dict[str, tuple[pathlib.Path, int]]]:
    entries: dict[str, tuple[list[str], str]] = {}
    locations: dict[str, tuple[pathlib.Path, int]] = {}
    if allowed_files is None:
        paths = [p for p in sorted(directory.glob("*.tsv")) if p.name != "words.tsv"]
    else:
        paths = [directory / name for name in sorted(allowed_files)]
        for path in paths:
            if not path.exists():
                sys.exit(f"{path}: missing required Han table")
    for path in paths:
        for line_number, fields in tsv_rows(path, 3):
            ideograph, readings_field, simplified = fields
            if not is_unified_han(ideograph):
                sys.exit(f"{path}:{line_number}: expected one Han ideograph")
            if simplified and not is_unified_han(simplified):
                sys.exit(f"{path}:{line_number}: simplified form must be empty or one Han ideograph")
            if readings_field == "-":
                readings: list[str] = []
            else:
                tokens = readings_field.split()
                if not tokens:
                    sys.exit(f"{path}:{line_number}: readings must be '-' or space-separated pinyin")
                readings = []
                for token in tokens:
                    reading = toneless_pinyin(token)
                    if reading is None:
                        sys.exit(f"{path}:{line_number}: invalid Hanyu Pinyin reading {token!r}")
                    readings.append(reading)
            if ideograph in locations:
                first_path, first_line = locations[ideograph]
                sys.exit(
                    f"{path}:{line_number}: duplicate authored ideograph {ideograph!r}; "
                    f"first listed at {first_path}:{first_line}"
                )
            entries[ideograph] = (list(dict.fromkeys(readings)), simplified)
            locations[ideograph] = (path, line_number)
    return entries, locations


def load_han_words(path: pathlib.Path, simplified: dict[str, str]) -> dict[str, tuple[str, str]]:
    """Load Han words under their simplified keys with up to two readings."""
    words: dict[str, tuple[str, str]] = {}
    spellings: dict[str, int] = {}
    first_rows: dict[str, tuple[str, int]] = {}
    for line_number, fields, section in tsv_rows(path, (2, 3), sections=("words", "taiwan", "places")):
        word, *reading_fields = fields
        if not word or any(not is_han(ord(ch)) for ch in word):
            sys.exit(f"{path}:{line_number}: word must contain only Han ideographs")
        normalized_readings = [
            " ".join(ucd.normalize("NFC", field).split())
            for field in reading_fields
        ]
        if len(normalized_readings) == 2 and normalized_readings[0] == normalized_readings[1]:
            sys.exit(f"{path}:{line_number}: second reading must differ from the first")
        plain_readings = []
        for reading_index, reading_field in enumerate(reading_fields):
            syllables = reading_field.split()
            label = "second reading: " if reading_index == 1 else ""
            if len(syllables) != len(word):
                sys.exit(f"{path}:{line_number}: {label}{len(word)} characters but {len(syllables)} syllables")
            plain = []
            for syllable in syllables:
                reading = toneless_pinyin(syllable)
                if reading is None:
                    sys.exit(f"{path}:{line_number}: {label}invalid tone-marked Hanyu Pinyin syllable {syllable!r}")
                plain.append(reading)
            plain_readings.append(" ".join(plain))
        if section == "taiwan":
            if len(plain_readings) != 2 or plain_readings[0] == plain_readings[1]:
                sys.exit(f"{path}:{line_number}: a Taiwan variant needs two distinct toneless readings")
            plain_readings[1] = "tw:" + plain_readings[1]
        elif section == "places":
            plain_readings[0] = "place:" + plain_readings[0]
        if word in spellings:
            sys.exit(f"{path}:{line_number}: duplicate Han word {word!r}; first listed at {path}:{spellings[word]}")
        spellings[word] = line_number
        key = "".join(simplified.get(ch, ch) for ch in word)
        existing = [reading for reading in words.get(key, ()) if reading]
        if existing and existing != plain_readings:
            if section == "places" or existing[0].startswith("place:"):
                sys.exit(f"{path}:{line_number}: conflicting place readings for simplified key {key!r}")
            if section == "taiwan" or existing[-1].startswith("tw:"):
                sys.exit(f"{path}:{line_number}: conflicting Taiwan readings for simplified key {key!r}")
        for reading in plain_readings:
            if reading not in existing:
                existing.append(reading)
        if len(existing) > 2:
            first_word, first_row = first_rows[key]
            sys.exit(
                f"{path}:{line_number}: {word!r} merges with {first_word!r} at {path}:{first_row}; "
                "a word row holds at most two readings"
            )
        first_rows.setdefault(key, (word, line_number))
        words[key] = (existing[0], existing[1] if len(existing) == 2 else "")
    # A single regional character applies both in running text and inside longer dictionary matches.
    regional = {key: (value, other[3:]) for key, (value, other) in words.items()
                if len(key) == 1 and other.startswith("tw:")}
    for key, (value, alternate) in words.items():
        if len(key) == 1 or not any(ch in regional for ch in key):
            continue
        ordinary = value.removeprefix("place:").split()
        syllables = alternate[3:].split() if alternate.startswith("tw:") else ordinary.copy()
        for i, ch in enumerate(key):
            if ch not in regional or ordinary[i] != regional[ch][0]:
                continue
            if alternate and (not alternate.startswith("tw:") or syllables[i] != regional[ch][1]):
                sys.exit(f"{path}:{first_rows[key][1]}: {key!r} conflicts with the Taiwan reading of {ch!r}")
            syllables[i] = regional[ch][1]
        if ordinary != syllables:
            words[key] = (value, "tw:" + " ".join(syllables))
    return words


def ja_word_parts(key: str, reading: str, parts: str) -> str:
    """A leading digit counts the source scalars of the first part. A dot keeps adjacent vowels in separate syllables."""
    pairs = [part.split(":") for part in parts.split("|")]
    if len(pairs) > 2 or any(len(pair) != 2 or not pair[0] or not all(pair[1].split(".")) for pair in pairs):
        raise ValueError("expected key:reading|key:reading or one word with a vowel break")
    keys, readings = zip(*pairs)
    if "".join(keys) != key or "".join(readings).replace(".", "") != reading:
        raise ValueError("parts must spell the complete key and reading")
    if len(keys[0]) > 9 or (len(keys) == 1 and "." not in readings[0]):
        raise ValueError("expected an initial part of at most nine letters or a vowel break")
    if any(y.count(".") >= len(x) for x, y in pairs):
        raise ValueError("a vowel break requires another source character")
    return str(len(keys[0])) + "|".join(readings)


def ja_word_metadata(filename: str, key: str, reading: str, field: str) -> tuple[str, str]:
    """Only a pair of name components can use the internal F and G dictionary keys."""
    role, _, parts = field.partition(" ")
    if filename != "names.tsv" or role not in ("family", "given"):
        return "", ja_word_parts(key, reading, field)
    if not 1 <= len(key) <= 4 or not re.fullmatch("[一-鿿][一-鿿々]*", key):
        raise ValueError("expected a family or given name of one to four kanji")
    if "|" in parts:
        raise ValueError("a name component cannot include another component")
    return ("F" if role == "family" else "G"), ja_word_parts(key, reading, parts) if parts else reading


def check_han_reading_counts(lists: dict[str, list[str]], single: dict[str, str], partners: dict[str, str]) -> None:
    """The reader joins the readings of a character and of its simplified form, in a list of fixed size."""
    for ch in sorted(lists.keys() | partners.keys()):
        both = [ch, partners.get(ch, ch)]
        readings = {reading for part in both for reading in [*lists.get(part, []), single.get(part, "")] if reading}
        if len(readings) > MAX_HAN_READINGS:
            sys.exit(f"{ch}: {len(readings)} toneless readings with its simplified form, at most {MAX_HAN_READINGS} fit")


def load_ja_words(path: pathlib.Path) -> dict[str, tuple[str, str]]:
    """Load Japanese word or name readings: key<TAB>reading[<TAB>alternate]."""
    entries: dict[str, tuple[str, str]] = {}
    if not path.exists():
        return entries
    seen: dict[str, int] = {}
    columns = (2, 3, 4) if path.name in ("names.tsv", "words.tsv") else (2, 3)
    for line_number, fields in tsv_rows(path, columns):
        key = fields[0]
        reading = fields[1]
        alternate = fields[2] if len(fields) >= 3 else ""
        role = ""
        if len(fields) == 4:
            try:
                role, reading = ja_word_metadata(path.name, key, reading, fields[3])
            except ValueError as exc:
                sys.exit(f"{path}:{line_number}: {exc}")
        if not key or not reading:
            sys.exit(f"{path}:{line_number}: key and reading must be non-empty")
        if key in seen:
            sys.exit(f"{path}:{line_number}: duplicate Japanese entry {key!r}; first at line {seen[key]}")
        seen[key] = line_number
        if role:
            entries[role + key] = (reading, alternate)
        if role != "G" and (role != "F" or len(key) > 1):
            entries[key] = (reading, alternate)
    return entries


def add_ja_name_parts(names: dict[str, tuple[str, str]], path: pathlib.Path, role: str) -> None:
    """Add names that count only inside a whole name, under a lower-case role. A listed name gains a second reading."""
    if not path.exists():
        return
    seen: set[str] = set()
    for line_number, fields in tsv_rows(path, (2, 3)):
        key, reading = fields[:2]
        alternate = fields[2] if len(fields) == 3 else ""
        # The digit says that both sides of a dot are one part, and how many letters it has.
        reading, alternate = (f"{len(key)}{text}" if "." in text else text for text in (reading, alternate))
        if key in seen or not all(fields) or not 1 <= len(key) <= 6:
            sys.exit(f"{path}:{line_number}: expected one row for each name, with one or two readings")
        seen.add(key)
        if role + key in names:
            value, second = names[role + key]
            if second or alternate:
                sys.exit(f"{path}:{line_number}: {key} is in names.tsv and can only gain one second reading")
            names[role + key] = (value, reading)
        else:
            names[role.lower() + key] = (reading, alternate)


def write_out_repeats(names: dict[str, tuple[str, str]]) -> None:
    """佐佐木 reads as 佐々木. Ordinary words take no part, or 国々 would read the middle of 米国国会."""
    for key, readings in list(names.items()):
        if "々" in key:
            names.setdefault(re.sub("([一-鿿])々", r"\1\1", key), readings)


def load_ja_okurigana(path: pathlib.Path) -> dict[tuple[str, str], tuple[str, str, int]]:
    """Load Japanese okurigana entries: stem<TAB>okurigana<TAB>reading[<TAB>alternate[<TAB>verb_class]]."""
    entries: dict[tuple[str, str], tuple[str, str, int]] = {}
    if not path.exists():
        return entries
    seen: dict[tuple[str, str], int] = {}
    for line_number, fields in tsv_rows(path, (3, 4, 5)):
        stem, okurigana, reading = fields[0], fields[1], fields[2]
        alternate = fields[3] if len(fields) >= 4 else ""
        class_field = fields[4].strip().lower() if len(fields) == 5 else ""
        if not stem or not okurigana or not reading:
            sys.exit(f"{path}:{line_number}: stem, okurigana, and reading must be non-empty")
        if class_field not in JA_VERB_CLASSES:
            sys.exit(f"{path}:{line_number}: invalid verb_class {fields[4]!r} (expected 0..12 or class name)")
        verb_class = JA_VERB_CLASSES[class_field]
        if not (0 <= verb_class <= 12):
            sys.exit(f"{path}:{line_number}: verb_class {verb_class} out of range 0..12")
        if verb_class >= 1:
            if not reading.endswith(okurigana):
                sys.exit(
                    f"{path}:{line_number}: verb_class {verb_class} requires reading {reading!r} "
                    f"to end with okurigana {okurigana!r}"
                )
            if alternate and not alternate.endswith(okurigana):
                sys.exit(
                    f"{path}:{line_number}: verb_class {verb_class} requires alternate {alternate!r} "
                    f"to end with okurigana {okurigana!r}"
                )
        pair = (stem, okurigana)
        if pair in seen:
            sys.exit(f"{path}:{line_number}: duplicate okurigana entry {pair!r}; first at line {seen[pair]}")
        seen[pair] = line_number
        entries[pair] = (reading, alternate, verb_class)
    return entries


JA_KANJI_STANDALONE_BIT = 0x80000000


def load_ja_kanji(path: pathlib.Path) -> dict[int, tuple[str, str, bool, str]]:
    """Load Japanese single-kanji readings: kanji<TAB>reading[<TAB>alternate[<TAB>standalone[<TAB>on_reading]]]."""
    entries: dict[int, tuple[str, str, bool, str]] = {}
    if not path.exists():
        return entries
    seen: dict[int, int] = {}
    for line_number, fields in tsv_rows(path, (2, 3, 4, 5)):
        kanji = fields[0]
        reading = fields[1]
        alternate = fields[2] if len(fields) >= 3 else ""
        standalone_field = fields[3] if len(fields) >= 4 else "0"
        on_reading = fields[4] if len(fields) == 5 else ""
        if len(kanji) != 1 or not reading:
            sys.exit(f"{path}:{line_number}: expected one kanji scalar and non-empty reading")
        if standalone_field not in ("", "0", "1"):
            sys.exit(f"{path}:{line_number}: standalone flag must be 0 or 1, got {standalone_field!r}")
        cp = ord(kanji)
        if cp in seen:
            sys.exit(f"{path}:{line_number}: duplicate Japanese kanji {kanji!r}; first at line {seen[cp]}")
        seen[cp] = line_number
        entries[cp] = (reading, alternate, standalone_field == "1", on_reading)
    return entries


def load_ja_variants(path: pathlib.Path) -> dict[int, int]:
    """Load Japanese variant-to-modern kanji map: variant<TAB>modern."""
    entries: dict[int, int] = {}
    if not path.exists():
        return entries
    seen: dict[int, int] = {}
    for line_number, fields in tsv_rows(path, 2):
        variant, modern = fields
        if len(variant) != 1 or len(modern) != 1:
            sys.exit(f"{path}:{line_number}: expected one scalar per column")
        vcp, mcp = ord(variant), ord(modern)
        if vcp == mcp:
            sys.exit(f"{path}:{line_number}: variant {variant!r} maps to itself")
        if vcp in seen:
            sys.exit(f"{path}:{line_number}: duplicate variant {variant!r}; first at line {seen[vcp]}")
        seen[vcp] = line_number
        entries[vcp] = mcp
    return entries


def reject_authored_overlap(
    path: pathlib.Path,
    line_number: int,
    ideograph: str,
    locations: dict[str, tuple[pathlib.Path, int]],
) -> None:
    if ideograph in locations:
        authored_path, authored_line = locations[ideograph]
        sys.exit(
            f"{path}:{line_number}: Unihan ideograph {ideograph!r} is also authored at "
            f"{authored_path}:{authored_line}"
        )


def without_doc(table: dict) -> dict:
    return {k: v for k, v in table.items() if k != "_doc"}


def load_conventions(table: dict) -> list[dict]:
    rows = table["conventions"]
    fields = {"id": int, "name": str, "script": str, "reading": int, "kind": str,
              "default": bool, "languages": list, "summary": str}
    if not isinstance(table["retired"], list) or not all(type(value) is int for value in table["retired"]):
        sys.exit("conventions.json: retired is a list of ids")
    for row in rows:
        label = f"conventions.json: {row.get('name', row)}"
        if set(row) != set(fields):
            sys.exit(f"{label}: expected the fields {', '.join(sorted(fields))}")
        for field, kind in fields.items():
            if type(row[field]) is not kind or row[field] == "":
                sys.exit(f"{label}: {field} is {row[field]!r}, not a value of type {kind.__name__}")
        if not re.fullmatch(r"[a-z]{3,}(-[a-z]+)+", row["name"]):
            sys.exit(f"{label}: a name is a script or language, a hyphen and a word")
        if not 0 <= row["id"] < MAX_CONVENTIONS:
            sys.exit(f"{label}: id must be 0 to {MAX_CONVENTIONS - 1}")
        if row["id"] in table["retired"]:
            sys.exit(f"{label}: id {row['id']} belonged to a retired convention")
        if row["script"] not in SCRIPT_READINGS:
            sys.exit(f"{label}: script must be one of {', '.join(SCRIPT_READINGS)}")
        limit = 4 + MAX_STYLES if row["script"] == "Han" else MAX_STYLES
        if not 1 <= row["reading"] < limit:
            sys.exit(f"{label}: reading {row['reading']} does not fit the token style field")
        if row["reading"] not in SCRIPT_READINGS[row["script"]]:
            sys.exit(f"{label}: {row['script']} has no reading {row['reading']}; it has "
                     f"{', '.join(map(str, sorted(SCRIPT_READINGS[row['script']])))}")
        if row["kind"] not in CONVENTION_KINDS:
            sys.exit(f"{label}: kind must be {' or '.join(CONVENTION_KINDS)}")
        if not all(isinstance(code, str) and re.fullmatch(r"[a-z]{2,3}", code) for code in row["languages"]):
            sys.exit(f"{label}: languages are ISO 639 codes")
        if row["default"] and not row["languages"]:
            sys.exit(f"{label}: a default convention lists at least one language")
        shared = row["script"] == "LatinAlt" or (row["script"] == "Cyrillic" and row["reading"] in (3, 7))
        if not shared and sum(
                (other["script"], other["reading"]) == (row["script"], row["reading"]) for other in rows) > 1:
            sys.exit(f"{label}: only Latin conventions can share a reading outside the designated shared styles")
    for field in ("id", "name"):
        values = [row[field] for row in rows]
        if len(set(values)) != len(values):
            sys.exit(f"conventions.json: repeated {field}")
    named = {(row["script"], row["reading"]) for row in rows}
    for script, readings in SCRIPT_READINGS.items():
        for reading in sorted(readings):
            if (script, reading) not in named:
                sys.exit(f"conventions.json: no convention names reading {reading} of {script}, so it is never given")
    return sorted(rows, key=lambda row: row["id"])


def cyrillic_languages(conventions: list[dict]) -> dict[str, int]:
    national = {}
    for row in conventions:
        if row["script"] == "Cyrillic" and row["reading"] == 3:
            for code in row["languages"]:
                if code in national:
                    sys.exit(f"conventions.json: multiple national Cyrillic readings for {code}")
                national[code] = row["id"]
    return national


# UTF-8 string pool and MZFT binary writer.


class Pool:
    """UTF-8 byte pool; identical non-empty strings share one slice."""

    def __init__(self) -> None:
        self.data = bytearray()
        self.index: dict[str, tuple[int, int]] = {}

    def add(self, text: str) -> tuple[int, int]:
        if not text:
            return 0, 0
        if text in self.index:
            return self.index[text]
        raw = text.encode("utf-8")
        off = len(self.data)
        length = len(raw)
        self.data.extend(raw)
        ref = (off, length)
        self.index[text] = ref
        return ref

    def pack_str(self, text: str) -> int:
        """Pack as fold_str = (byte_offset << 8) | byte_length; empty string is 0."""
        if not text:
            return 0
        off, length = self.add(text)
        if off >= (1 << 24):
            sys.exit(f"string pool offset {off} exceeds 24-bit fold_str limit")
        if length > 255:
            sys.exit(f"pooled string byte length {length} exceeds 255: {text!r}")
        return (off << 8) | length


class Binary:
    """Little-endian MZFT sections under a directory of 4-byte ASCII tags."""

    def __init__(self) -> None:
        self.sections: list[tuple[bytes, int, int, bytes]] = []

    def raw(self, tag: str, payload: bytes) -> None:
        self.add(tag, len(payload), 1, payload)

    def u32(self, tag: str, records: list, width: int) -> None:
        """A section of `width` u32 fields per record (an int is a one-field record)."""
        flat: list[int] = []
        for record in records:
            fields = (record,) if isinstance(record, int) else tuple(record)
            assert len(fields) == width, (tag, fields)
            flat.extend(fields)
        self.add(tag, len(records), 4 * width, struct.pack(f"<{len(flat)}I", *flat))

    def u16(self, tag: str, values: list[int]) -> None:
        self.add(tag, len(values), 2, struct.pack(f"<{len(values)}H", *values))

    def add(self, tag: str, count: int, stride: int, payload: bytes) -> None:
        name = tag.encode("ascii")
        assert len(name) == 4 and all(name != s[0] for s in self.sections), tag
        self.sections.append((name, count, stride, payload))

    def digest(self) -> int:
        h = hashlib.sha256()
        for name, count, stride, payload in self.sections:
            h.update(struct.pack("<4sII", name, count, stride))
            h.update(payload)
        return int(h.hexdigest()[:8], 16)

    def render(self) -> bytes:
        digest = self.digest()
        header = struct.pack("<4sIII", BINARY_MAGIC, BINARY_VERSION, digest, len(self.sections))
        offset = len(header) + 16 * len(self.sections)
        directory = b""
        body = b""
        for name, count, stride, payload in self.sections:
            padding = -(offset + len(body)) % 4
            body += b"\0" * padding
            directory += struct.pack("<4sIII", name, offset + len(body), count, stride)
            body += payload
        return header + directory + body


def letter_indexes(data: bytes, sections: dict, names: list[tuple[str, str]]) -> list[str]:
    """Index dense membership rules by bit and spelling rules by one-based row number."""
    positions = [0]
    bits = []
    lines = ["static const letter_index rule_index[FOLD_RULE_COUNT] = {"]

    def index(section, first, count):
        offset, _, stride = sections[section]
        keys = [struct.unpack_from("<I", data, offset + i * stride)[0] for i in range(first, first + count)]
        if not keys or keys[-1] - keys[0] >= 255:
            return 0
        start = len(positions)
        positions.extend([0] * (keys[-1] - keys[0] + 1))
        for i, key in enumerate(keys):
            positions[start + key - keys[0]] = i + 1
        return f"{{{keys[0]}, {keys[-1] - keys[0] + 1}, {start}}}"

    for i, (kind, name) in enumerate(names):
        first, count = struct.unpack_from("<II", data, sections["RDIR"][0] + 8 * i)
        if kind in ("letters", "spelling"):
            start = index("RULE", first, count)
        elif kind in ("set", "pairs"):
            keys = [struct.unpack_from("<II", data, sections["RULE"][0] + 8 * j)
                    for j in range(first, first + count)]
            if kind == "pairs":
                if any(a >> 7 != b >> 7 for a, b in keys):
                    continue
                values = [(a << 7) | (b & 127) for a, b in keys]
            else:
                values = [a for a, _ in keys]
            base = min(values)
            span = max(values) - base + 1
            # Limit a bitmap to 2 KiB and roughly two words per member.
            if span > 16384 or span > 128 * len(values) + 64:
                continue
            start = f"{{{base}, {span}, {len(bits)}}}"
            words = [0] * ((span + 63) // 64)
            for value in values:
                word, bit = divmod(value - base, 64)
                words[word] |= 1 << bit
            bits.extend(words)
        else:
            continue
        if start:
            lines.append(f"    [FOLD_{kind.upper()}_{name.upper()}] = {start},")
    lines += ["};", "static const letter_index cyrillic_index[FOLD_VIEW_ALPH_COUNT] = {"]
    offset, count, stride = sections["CYRS"]
    for first, size in struct.iter_unpack("<II", data[offset:offset + count * stride]):
        start = index("ALPH", first, size)
        if start:
            lines.append(f"    [{first}] = {start},")
    lines += ["};", "static const uint8_t letter_rows[] = {"]
    for i in range(0, len(positions), 24):
        lines.append("    " + ", ".join(map(str, positions[i:i + 24])) + ",")
    lines += ["};", "static const uint64_t rule_bits[] = {"]
    lines.extend(f"    [{i}] = UINT64_C(0x{bits[i]:016x})," for i in range(len(bits)) if bits[i])
    offset, count, stride = sections["BRHB"]
    width = 8 if count <= 255 else 32
    lines += ["};", f"static const uint{width}_t brahmic_pages[] = {{"]
    for i in range(count):
        first, last = struct.unpack_from("<II", data, offset + i * stride)
        for page in range((first + 31) // 32, (last + 1) // 32):
            lines.append(f"    [{page}] = {i + 1},")
    lines.append("};")
    return lines


def word_indexes(data: bytes, sections: dict) -> list[str]:
    """The first scalar of a dictionary key bounds the search in the sorted word table."""
    lines = []
    pool = sections["POOL"][0]
    for name in ("JWRD", "JNAM", "JCNT", "CWRD", "THWD", "CYRW", "ABJW"):
        offset, count, stride = sections[name]
        initial = []
        for i in range(count):
            key, = struct.unpack_from("<I", data, offset + i * stride)
            start = pool + (key >> 8)
            initial.append(ord(data[start:start + (key & 255)].decode()[0]))
        # Index individual letters for small alphabets and pages of 128 characters for Han.
        # Supplementary characters share the last page.
        shift = 0 if initial and initial[-1] - initial[0] < 512 else 7
        pages = [min(cp, 0xffff) >> shift for cp in initial]
        if pages != sorted(pages):
            sys.exit(f"{name}: dictionary keys out of order")
        first, last = (pages[0], pages[-1]) if pages else (0, 0)
        rows = [bisect.bisect_left(pages, page) for page in range(first, last + 2)]
        lines.append(f"static const uint32_t {name}_rows[] = {{")
        for i in range(0, len(rows), 16):
            lines.append("    " + ", ".join(map(str, rows[i:i + 16])) + ",")
        lines += ["};", f"static const word_index {name}_index = {{{first}, {last}, {shift}, {name}_rows}};"]
    return lines


def prefix_indexes(data: bytes, sections: dict, names: list[tuple[str, str]]) -> list[str]:
    """Keep the two BMP letters that order word and rhyme lists together in one comparison key."""
    pool = sections["POOL"][0]
    lists = {"brahmic_indic_words", "brahmic_tamil_parts", "brahmic_khmer_words", "brahmic_khmer_map_words",
             "brahmic_burmese_words", "brahmic_burmese_rhymes"}
    lines = []
    pointers = []
    for i, (kind, name) in enumerate(names):
        if kind != "sequence" or name not in lists:
            continue
        first, count = struct.unpack_from("<II", data, sections["RDIR"][0] + 8 * i)
        pairs = []
        for row in range(first, first + count):
            key, = struct.unpack_from("<I", data, sections["RULE"][0] + 8 * row)
            start = pool + (key >> 8)
            word = data[start:start + (key & 255)].decode()
            pairs.append((ord(word[0]) << 16) | ord(word[1]))
        if pairs != sorted(pairs):
            sys.exit(f"{name}: sequence prefixes out of order")
        lines.append(f"static const uint32_t {name}_prefixes[] = {{")
        for at in range(0, count, 8):
            lines.append("    " + ", ".join(f"0x{pair:08x}" for pair in pairs[at:at + 8]) + ",")
        lines.append("};")
        pointers.append(f"    [FOLD_SEQUENCE_{name.upper()} - FOLD_RULE_FIRST_SEQUENCE] = {name}_prefixes,")
    return lines + ["static const uint32_t *const sequence_prefixes[FOLD_RULE_FIRST_SPELLING - FOLD_RULE_FIRST_SEQUENCE] = {",
                    *pointers, "};"]


def c_view(data: bytes, names: list[tuple[str, str]]) -> str:
    """Emit the positions and lookup indexes for a compiled-in blob."""
    sections = {}
    _, _, digest, section_count = struct.unpack_from("<4sIII", data)
    lines = [f"#define FOLD_VIEW_DIGEST UINT32_C(0x{digest:08X})"]
    for index in range(section_count):
        tag, offset, count, stride = struct.unpack_from("<4sIII", data, 16 + 16 * index)
        name = tag.decode("ascii").strip()
        sections[name] = offset, count, stride
        if name == "META":
            words = struct.unpack_from(f"<{stride // 4}I", data, offset)
            lines += [f"#define FOLD_VIEW_META_{word} {value}u" for word, value in enumerate(words)]
            continue
        lines += [f"#define FOLD_VIEW_{name}_OFFSET {offset}u", f"#define FOLD_VIEW_{name}_COUNT {count}u"]
    lines += letter_indexes(data, sections, names)
    lines += word_indexes(data, sections)
    lines += prefix_indexes(data, sections, names)
    return "\n".join(lines) + "\n"


def c_array_body(data: bytes) -> str:
    """Emit bytes as hex elements for a C unsigned char array initializer."""
    lines = [
        "    " + ", ".join(f"0x{b:02X}" for b in data[i:i + 16]) + ","
        for i in range(0, len(data), 16)
    ]
    return "\n".join(lines) + "\n"


# Script rules: the letter lists and spellings the C handlers consult by name.


class Rules:
    """Named rule lists. Each becomes one (begin, count) range of (a, b) records.

    sets       members in any order                    (letter, 0)
    pairs      first letter -> letters after it        (first, second)
    letters    letter -> the letter read in its place  (letter, letter)
    sequences  strings, first match wins               (text, 0)
    spellings  letter -> text                          (letter, text)
    """

    KINDS = ("sets", "pairs", "letters", "sequences", "spellings")
    C_KINDS = {"sets": "set", "pairs": "pairs", "letters": "letters", "sequences": "sequence", "spellings": "spelling"}

    def __init__(self) -> None:
        self.lists: dict[str, list[tuple[str, list[tuple]]]] = {kind: [] for kind in self.KINDS}

    def load(self, script: str, table) -> None:
        for kind, named in self._object(f"{script} rules", table).items():
            if kind not in self.KINDS:
                sys.exit(f"{script} rules: unknown kind {kind!r}; expected one of {', '.join(self.KINDS)}")
            for list_name, value in self._object(f"{script} rules: {kind}", named).items():
                label = f"{script} rules: {kind}.{list_name}"
                if not re.fullmatch(r"[a-z][a-z0-9_]*", list_name):
                    sys.exit(f"{label}: a name is lower-case letters, digits and underscores")
                records = getattr(self, f"_{kind}")(label, value)
                if not records:
                    sys.exit(f"{label}: empty")
                self.lists[kind].append((f"{script}_{list_name}", records))

    @staticmethod
    def _object(label: str, value) -> dict:
        if not isinstance(value, dict):
            sys.exit(f"{label}: expected an object, not {value!r}")
        return without_doc(value)

    @staticmethod
    def _letter(label: str, value) -> int:
        if not isinstance(value, str) or len(value) != 1:
            sys.exit(f"{label}: {value!r} is not one letter")
        return ord(value)

    @staticmethod
    def _members(label: str, text) -> list[int]:
        if not isinstance(text, str) or not text:
            sys.exit(f"{label}: expected a string of letters, not {text!r}")
        repeated = sorted({ch for ch in text if text.count(ch) > 1})
        if repeated:
            sys.exit(f"{label}: repeated {' '.join(repeated)}")
        return sorted(map(ord, text))

    @classmethod
    def _sets(cls, label: str, value) -> list[tuple]:
        members = cls._members(label, value)
        if label == "brahmic rules: sets.scholarly_scripts":
            members = sorted({cp & ~127 for cp in members})
        return [(cp, 0) for cp in members]

    @classmethod
    def _pairs(cls, label: str, value) -> list[tuple]:
        return sorted((cls._letter(label, first), second) for first, after in cls._object(label, value).items()
                      for second in cls._members(label, after))

    @classmethod
    def _letters(cls, label: str, value) -> list[tuple]:
        rows = cls._object(label, value)
        if label == "sound rules: letters.long":
            for a, b in rows.items():
                if not all(isinstance(c, str) and re.fullmatch("[B-DF-HJ-NP-TV-Z]", c) for c in (a, b)):
                    sys.exit(f"{label}: expected consonant classes")
        return sorted((cls._letter(label, a), cls._letter(label, b)) for a, b in rows.items())

    @staticmethod
    def _sound_classes(label: str, value: list) -> list[tuple]:
        seen = set()
        singles = set()
        for row in value:
            if not isinstance(row, str) or not re.fullmatch(r"\^?[a-z]{1,3}=(?:[B-DF-HJ-NP-TV-Zaiu]{1,3}|-)", row):
                sys.exit(f"{label}: invalid sound rule {row!r}")
            key, classes = row.split("=")
            letters = key.removeprefix("^")
            if len(classes) > len(letters):
                sys.exit(f"{label}: too many classes in {row!r}")
            if any(key.startswith(k) or letters.startswith(k) for k in seen):
                sys.exit(f"{label}: unreachable spelling {key!r}")
            if len(key) == 1:
                singles.add(key)
            elif singles:
                sys.exit(f"{label}: put {key!r} before single letters")
            seen.add(key)
        if len(singles) != 26:
            sys.exit(f"{label}: expected all 26 single letters")
        groups = [" ".join(row for row in value if row.removeprefix("^").startswith(c))
                  for c in "abcdefghijklmnopqrstuvwxyz"]
        if any(len(group) > 255 for group in groups):
            sys.exit(f"{label}: more than 255 bytes for one initial")
        return [(group, 0) for group in groups]

    @staticmethod
    def _abjad_patterns(label: str, rows: list) -> list[tuple]:
        # Index by word length, preserving priority among shapes of equal length.
        groups = [[] for _ in range(20)]
        seen = set()
        for row in rows:
            if not isinstance(row, list) or len(row) not in (2, 3) or not all(isinstance(s, str) for s in row):
                sys.exit(f"{label}: expected [shape, spelling] or [shape, spelling, common]")
            shape, *spellings = row
            if shape in seen or not re.fullmatch(r"[Cא-תء-يپچگکژٹڈڑھںہیےܐ-ܯ]{2,9}", shape):
                sys.exit(f"{label}: invalid or repeated shape {shape!r}")
            seen.add(shape)
            for spelling in spellings:
                if not re.fullmatch("[a-z1-9]+", spelling) or any(
                        int(c) > len(shape) or shape[int(c)-1] != "C" for c in spelling if c.isdigit()):
                    sys.exit(f"{label}: invalid consonant position or spelling in {row!r}")
            groups[2 * len(shape) + int(shape.startswith("C"))].append(shape + "=" + "/".join(spellings))
        return [(" ".join(group), 0) for group in groups]

    @staticmethod
    def _sequences(label: str, value) -> list[tuple]:
        if label.startswith("abjad rules: sequences.") and label.endswith(("_prefixes", "_suffixes")):
            keys = set()
            for row in value:
                if not isinstance(row, str) or not re.fullmatch(r"[א-תء-يپچگکژٹڈڑھںہیےآ]{1,9}=!?[a-z]+(/[a-z]+~?)?", row):
                    sys.exit(f"{label}: expected affix=reading or affix=reading/common, got {row!r}")
                key = row.split("=")[0]
                if key in keys:
                    sys.exit(f"{label}: repeated affix {key!r}")
                keys.add(key)
            if label.endswith("_suffixes"):
                value = [row.split("=")[0][::-1] + "=" + row.split("=")[1] for row in value]
            # A reader need only check the bucket of the boundary letter.
            buckets = [[] for _ in range(64)]
            for row in sorted(value, key=lambda row: -row.index("=")):
                buckets[ord(row[0]) % len(buckets)].append(row)
            return [(" ".join(bucket), 0) for bucket in buckets]
        if label.startswith("abjad rules: sequences.") and label.endswith("_patterns"):
            return Rules._abjad_patterns(label, value)
        if label.startswith("hangul rules: sequences.") and label.rsplit(".", 1)[-1] in (
                "n_compounds", "neutral_compounds", "nasal_liquid", "mr_tense"):
            if not isinstance(value, list):
                sys.exit(f"{label}: expected a list of compounds")
            keys = set()
            for word in value:
                if not isinstance(word, str) or len(word) < 4 or not re.fullmatch("[가-힣]+/[가-힣]+", word):
                    sys.exit(f"{label}: mark the join between Hangul syllables with a slash in {word!r}")
                left, right = word.split("/")
                key = left[-1] + right[0] + word
                if key in keys or len(key.encode()) > 255:
                    sys.exit(f"{label}: duplicate or overlong compound {word!r}")
                keys.add(key)
            return [(key, 0) for key in sorted(keys)]
        if label == "thai rules: sequences.lao_vowels":
            rows = Rules._object(label, value)
            if set(rows) != set(THAI_VOWELS):
                sys.exit(f"{label}: expected the same vowel names as Thai")
            for name, readings in rows.items():
                if not isinstance(readings, list) or len(readings) != 4 or not all(
                        isinstance(v, str) and re.fullmatch("[a-z]+", v) for v in readings):
                    sys.exit(f"{label}: {name} needs sound, French, geographic and phrase spellings")
            return [(v, 0) for name in THAI_VOWELS for v in rows[name]]
        alphabets = {"indic_words": "ऀ-෿", "tamil_parts": "஀-௿", "khmer_words": "ក-៓", "khmer_map_words": "ក-៓",
                     "burmese_words": "က-႟"}
        name = label.removeprefix("brahmic rules: sequences.")
        if name in alphabets:
            letters = "[" + alphabets[name] + "]{2,}"
            if not isinstance(value, list):
                sys.exit(f"{label}: expected a list of word spellings")
            words = {}
            for row in value:
                if not isinstance(row, str) or not re.fullmatch(letters + "(?: " + letters + ")*=[a-z]+", row):
                    sys.exit(f"{label}: expected word=reading, got {row!r}")
                keys, reading = row.split("=")
                for key in keys.split():
                    key = ucd.normalize("NFC", key)
                    if key in words or len(key.encode()) + 1 + len(reading) > 255:
                        sys.exit(f"{label}: duplicate or overlong word {key!r}")
                    words[key] = reading
            return [(f"{key}={words[key]}", 0) for key in sorted(words, key=lambda k: (k[:2], -len(k), k))]
        if label.startswith("tibetan rules: sequences.spoken_"):
            rows = Rules._object(label, value)
            for key, reading in rows.items():
                if not re.fullmatch("[a-z]+", key) or not isinstance(reading, str) or not re.fullmatch("[a-z]+", reading):
                    sys.exit(f"{label}: invalid Wylie or pronunciation: {key!r} -> {reading!r}")
            return [(f"{key}={rows[key]}", 0) for key in sorted(rows)]
        if not isinstance(value, list):
            sys.exit(f"{label}: expected a list of strings, not {value!r}")
        if label == "sound rules: sequences.classes":
            return Rules._sound_classes(label, value)
        rhymes = label == "brahmic rules: sequences.burmese_rhymes"
        for index, text in enumerate(value):
            if not isinstance(text, str) or not text:
                sys.exit(f"{label}: {text!r} is not a string of letters")
            if rhymes and not re.fullmatch(r"[\u1000-\u109f]{2,}=[a-z]{1,16}", text):
                sys.exit(f"{label}: expected Burmese spelling=reading, got {text!r}")
            for earlier in value[:index]:
                if text.startswith(earlier.partition("=")[0] if rhymes else earlier):
                    sys.exit(f"{label}: {text!r} can never match, because {earlier!r} comes first")
        if rhymes:
            # The reader searches by the first two letters, keeping priority within each prefix.
            value = sorted(value, key=lambda text: text[:2])
        return [(text, 0) for text in value]

    @classmethod
    def _spellings(cls, label: str, value) -> list[tuple]:
        # Japanese spells in kana, which its reader then romanizes.
        alphabet, wanted = (r"[ぁ-ゖー]+", "hiragana") if label.startswith("ja ") else (r"[a-z']*", "a-z and apostrophe")
        rows = [(cls._letter(label, letter), text) for letter, text in cls._object(label, value).items()]
        for letter, text in rows:
            if not isinstance(text, str) or not re.fullmatch(alphabet, text):
                sys.exit(f"{label}: {chr(letter)!r} -> {text!r} is not spelled in {wanted}")
        return sorted(rows)

    def names(self) -> list[tuple[str, str]]:
        """(kind, name) of every list, in directory order."""
        return [(self.C_KINDS[kind], list_name) for kind in self.KINDS for list_name, _ in self.lists[kind]]

    def digest(self) -> int:
        """Identifies the kinds, names and numbering the C code was compiled with."""
        text = "\n".join(f"{kind} {list_name}" for kind, list_name in self.names())
        return int(hashlib.sha256(text.encode("ascii")).hexdigest()[:8], 16)

    def records(self, pack_str) -> tuple[list[tuple[int, int]], list[tuple[int, int]]]:
        directory: list[tuple[int, int]] = []
        records: list[tuple[int, int]] = []
        for kind in self.KINDS:
            for _, rows in self.lists[kind]:
                directory.append((len(records), len(rows)))
                records += [tuple(pack_str(x) if isinstance(x, str) else x for x in row) for row in rows]
        return directory, records

    def c_names(self) -> str:
        """One C enumeration per kind, so that a list read as another kind does not compile."""
        lines = ["/* Written by tools/foldgen.py from the rules in data/tables. */"]
        first = 0
        starts = {}
        for kind in self.KINDS:
            c_kind = self.C_KINDS[kind]
            starts[kind] = first
            lines.append(f"typedef enum fold_rule_{c_kind} {{")
            for list_name, _ in self.lists[kind]:
                lines.append(f"    FOLD_{c_kind.upper()}_{list_name.upper()} = {first},")
                first += 1
            lines += [f"}} fold_rule_{c_kind};", ""]
        return "\n".join([
            *lines,
            "enum {",
            f"    FOLD_RULE_FIRST_PAIR = {starts['pairs']},",
            f"    FOLD_RULE_FIRST_LETTER = {starts['letters']},",
            f"    FOLD_RULE_FIRST_SEQUENCE = {starts['sequences']},",
            f"    FOLD_RULE_FIRST_SPELLING = {starts['spellings']},",
            f"    FOLD_RULE_COUNT = {first},",
            "};",
            "",
            f"#define FOLD_RULE_NAMES_DIGEST UINT32_C(0x{self.digest():08X})",
            "",
        ])


# Unicode helpers.


def name(ch: str) -> str:
    return ucd.name(ch, "")


GENERIC_MARK_RANGES = [
    (0x0300, 0x036F), (0x0483, 0x0489), (0x1AB0, 0x1AFF), (0x1DC0, 0x1DFF),
    (0x20D0, 0x20FF), (0xFE20, 0xFE2F), (0x302A, 0x302F), (0x180B, 0x180D), (0x180F, 0x180F),
]

HAN_RANGES = sorted([*UNIFIED_HAN_RANGES, (0xF900, 0xFAFF), (0x2F800, 0x2FA1F)])
HAN_ITERATION = {0x3005, 0x303B}
HAN_MARKS = {0x3006, 0x3007, 0x303C}

KANA_RANGES = [
    (0x3031, 0x3035), (0x3041, 0x3096), (0x3099, 0x309F),
    (0x30A1, 0x30FA), (0x30FC, 0x30FF), (0x31F0, 0x31FF),
]
HANGUL_SYLLABLES = (0xAC00, 0xD7A3)

UNSPACED_SCRIPT_RANGES = [
    *UNIFIED_HAN_RANGES,
    (0x0E00, 0x0E7F),   # Thai
    (0x0E80, 0x0EFF),   # Lao
    (0x0F00, 0x0FFF),   # Tibetan
    (0x1000, 0x109F),   # Myanmar
    (0x1100, 0x11FF),   # Hangul Jamo
    (0x1780, 0x17FF),   # Khmer
    (0x1980, 0x19DF),   # New Tai Lue
    (0x19E0, 0x19FF),   # Khmer Symbols
    (0x1A20, 0x1AAF),   # Tai Tham
    (0x1B00, 0x1B7F),   # Balinese
    (0x1B80, 0x1BBF),   # Sundanese
    (0x1CC0, 0x1CCF),   # Sundanese Supplement
    (0x2E80, 0x2FDF),   # CJK Radicals Supplement & Kangxi Radicals
    (0x3005, 0x3007),   # Han iteration, closing mark, zero
    (0x3031, 0x3035),   # Vertical kana repeat marks
    (0x303B, 0x303C),   # Vertical ideographic iteration & masu mark
    (0x3040, 0x30FF),   # Hiragana & Katakana
    (0x31F0, 0x31FF),   # Katakana Phonetic Extensions
    (0xA840, 0xA87F),   # Phags-pa
    (0xA960, 0xA97F),   # Hangul Jamo Extended-A
    (0xA980, 0xA9DF),   # Javanese
    (0xA9E0, 0xA9FF),   # Myanmar Extended-B
    (0xAA00, 0xAA5F),   # Cham
    (0xAA60, 0xAA7F),   # Myanmar Extended-A
    (0xAA80, 0xAADF),   # Tai Viet
    (0xAC00, 0xD7A3),   # Hangul Syllables
    (0xD7B0, 0xD7FF),   # Hangul Jamo Extended-B
    (0xF900, 0xFAFF),   # CJK Compatibility Ideographs
    (0xFF65, 0xFF9F),   # Halfwidth Katakana
    (0x10080, 0x100FF), # Linear B Ideograms
    (0x10600, 0x1077F), # Linear A
    (0x116D0, 0x116FF), # Myanmar Extended-C
    (0x11F00, 0x11F5F), # Kawi
    (0x12000, 0x1254F), # Cuneiform & Cuneiform Numbers/Early Dynastic
    (0x12F90, 0x12FFF), # Cypro-Minoan
    (0x13000, 0x143FF), # Egyptian Hieroglyphs & Extended-A
    (0x14400, 0x1467F), # Anatolian Hieroglyphs
    (0x17000, 0x187FF), # Tangut
    (0x18800, 0x18AFF), # Tangut Components
    (0x18B00, 0x18CFF), # Khitan Small Script
    (0x18D00, 0x18D7F), # Tangut Supplement
    (0x1B000, 0x1B16F), # Kana Supplement, Kana Extended-A, Small Kana Ext
    (0x1B170, 0x1B2FF), # Nushu
    (0x2F800, 0x2FA1F), # CJK Compatibility Ideographs Supplement
]

EXPLICIT_CEXT_LINKERS = {
    0x1039, 0x17D2, 0x1A60, 0x1B44, 0x1BAA, 0xA9C0, 0x11F41, 0x11F42,
}

# Canadian Syllabics finals and special signs whose Unicode names are geometric.
CANADIAN_SYLLABICS_FINALS = {
    0x141E: "",    # GLOTTAL STOP
    0x141F: "t",   # FINAL ACUTE
    0x1420: "k",   # FINAL GRAVE
    0x1421: "sh",  # FINAL BOTTOM HALF RING
    0x1422: "s",   # FINAL TOP HALF RING
    0x1423: "n",   # FINAL RIGHT HALF RING
    0x1424: "w",   # FINAL RING
    0x1425: "sh",  # FINAL DOUBLE ACUTE
    0x1426: "h",   # FINAL DOUBLE SHORT VERTICAL STROKES
    0x1427: "w",   # FINAL MIDDLE DOT
    0x1428: "c",   # FINAL SHORT HORIZONTAL STROKE
    0x1429: "y",   # FINAL PLUS
    0x142A: "t",   # FINAL DOWN TACK
    0x150B: "sw",  # NASKAPI S-W
    0x166D: "x",   # CHI SIGN
    0x18DE: "w",   # FINAL SMALL RING
    0x18DF: "w",   # FINAL RAISED DOT
}

# Vietnamese-distinctive Latin vowels (lowercase NFC); excludes d-stroke and Croatian letters.
LATIN_VI_CHARS = set("ăâêôơưàáãèéẽìíĩòóõùúũỳýỹ")


def is_generic_mark(ch: str) -> bool:
    return in_ranges(ord(ch), GENERIC_MARK_RANGES)


def is_dropped_control(ch: str) -> bool:
    cp = ord(ch)
    if 0xFE00 <= cp <= 0xFE0F or 0xE0100 <= cp <= 0xE01EF:
        return True
    cat = ucd.category(ch)
    return (cat == "Cc" and ch not in "\t\n\x0b\x0c\r\x85") or cat == "Cf"


def is_han(cp: int) -> bool:
    return in_ranges(cp, HAN_RANGES) and ucd.category(chr(cp)) == "Lo"


def resolve_simplification_chains(mappings: dict[str, str]) -> dict[str, str]:
    """Replace every simplified mapping target with its terminal form."""
    resolved: dict[str, str] = {}
    for source in mappings:
        if source in resolved:
            continue
        path: list[str] = []
        positions: dict[str, int] = {}
        current = source
        while current in mappings and current not in resolved:
            if current in positions:
                cycle = path[positions[current]:] + [current]
                raise ValueError("Han simplification cycle: " + " -> ".join(cycle))
            positions[current] = len(path)
            path.append(current)
            current = mappings[current]
        terminal = resolved.get(current, current)
        for ch in reversed(path):
            resolved[ch] = terminal
    return resolved


# Table generator.


def han_spellings(path: pathlib.Path, simplified: dict[str, str] | None = None) -> list[str]:
    """Search the generated key=value records in byte order, one syllable per source character."""
    rows = {}
    for line, (key, text) in tsv_rows(path, 2):
        if simplified is not None:
            key = "".join(simplified.get(ch, ch) for ch in key)
        if key in rows:
            sys.exit(f"{path}:{line}: duplicate spelling for {key!r}")
        if simplified is None:
            valid = re.fullmatch("[a-z]+", key) and re.fullmatch("[a-z]+", text)
        else:
            valid = len(key) >= 2 and all(is_han(ord(ch)) for ch in key) and len(key) == len(text.split(" "))
            valid = valid and re.fullmatch("[a-z]+( [a-z]+)*", text)
        if not valid or len(key) > MAX_WORD_LENGTH:
            sys.exit(f"{path}:{line}: invalid spelling {key!r} -> {text!r}")
        rows[key] = text
    return sorted(f"{key}={text}" for key, text in rows.items())


def han_romanization(directory: pathlib.Path, rules: dict, simplified: dict[str, str]) -> None:
    sequences = rules["sequences"]
    sequences["wade_giles"] = han_spellings(directory / sequences["wade_giles"])
    for name in ("jyutping_words", "hong_kong_words", "hokkien_places", "local_names"):
        starts = name + "_starts"
        if rules["pairs"][starts] != name:
            sys.exit(f"han rules: {starts} must refer to {name}")
        files = sequences[name] if isinstance(sequences[name], list) else [sequences[name]]
        sequences[name] = sorted(row for file in files for row in han_spellings(directory / file, simplified))
        keys = [row.partition("=")[0] for row in sequences[name]]
        if len(keys) != len(set(keys)):
            sys.exit(f"han rules: duplicate compound across {name} tables")
        pairs = {}
        for row in sequences[name]:
            pairs.setdefault(row[0], set()).add(row[1])
        rules["pairs"][starts] = {ch: "".join(sorted(chars)) for ch, chars in pairs.items()}

    spellings = rules["spellings"]
    if spellings["jyutping"] != spellings["hong_kong"]:
        sys.exit("han rules: both Cantonese spellings share one character table")
    path = directory / spellings["jyutping"]
    chars = {}
    for line, (ch, jyutping, customary) in tsv_rows(path, 3):
        if len(ch) != 1 or not is_han(ord(ch)) or ch in chars:
            sys.exit(f"{path}:{line}: invalid or duplicate Han character {ch!r}")
        if not all(re.fullmatch("[a-z]+", value) for value in (jyutping, customary)):
            sys.exit(f"{path}:{line}: expected two lowercase Latin syllables")
        chars[ch] = (jyutping, customary)
    for ch, values in list(chars.items()):
        chars.setdefault(simplified.get(ch, ch), values)
    for column, name in enumerate(("jyutping", "hong_kong")):
        spellings[name] = {ch: values[column] for ch, values in chars.items()}


class Generator:
    def __init__(self, tables: pathlib.Path, profile: str = "full") -> None:
        if profile not in ("full", "unlicense-core"):
            sys.exit(f"unknown profile {profile!r}")
        self.tables = tables
        self.profile = profile
        self.profile_flags = PROFILE_FULL if profile == "full" else PROFILE_UNLICENSE_CORE
        self.pool = Pool()

        unread = {path.stem for path in tables.glob("*.json")}

        self.rules = Rules()

        def load(stem: str) -> dict:
            unread.discard(stem)
            table = load_json(tables / f"{stem}.json")
            if stem == "thai":
                # Derive the prefix filter from the same words as the dictionary.
                pairs = table["rules"]["pairs"]
                for name, lang in (("word_starts", table), ("lao_word_starts", table["lao"])):
                    starts: dict[str, set[str]] = {}
                    if pairs.get(name) != "words":
                        sys.exit(f"thai.json: {name} must refer to words")
                    for word in lang[pairs[name]].keys() | lang.get("names", {}).keys() | lang.get("phrases", {}).keys():
                        if len(word) < 2:
                            sys.exit(f"thai.json: expected at least two letters in {word!r}")
                        starts.setdefault(word[0], set()).add(word[1])
                    pairs[name] = {k: "".join(sorted(v)) for k, v in starts.items()}
            if "rules" in table:
                self.rules.load(stem, table["rules"])
            return table

        self.latin = load("latin")
        self.punct = without_doc(load("punctuation")["map"])
        self.greek = load("greek")
        self.cyrillic = load("cyrillic")
        self.armenian = load("armenian")
        self.georgian = load("georgian")
        self.kana = load("kana")
        self.hangul = load("hangul")
        self.other = load("other")
        self.classical = load("classical")
        self.thai = load("thai")
        self.brahmic = load("brahmic")
        self.abjad = load("abjad")
        self.abjad_words = load_abjad_words(tables / "abjad")
        self.tibetan = load("tibetan")
        han_rules = load_json(tables / "han" / "rules.json")
        load("sound")
        for letters, rows in self.rules.lists["letters"]:
            if letters.startswith("hangul_modern_vowels") and any(not 0x1161 <= vowel <= 0x1175 for _, vowel in rows):
                sys.exit(f"hangul rules: letters.{letters.removeprefix('hangul_')}: a value is not a modern vowel letter")
        self.conventions = load_conventions(load("conventions"))
        self.cyrillic_languages = cyrillic_languages(self.conventions)
        rules = self.cyrillic["rules"]
        for list_name, endings in rules["sequences"].items():
            if list_name.endswith(("_endings", "_local")):
                gate = list_name if list_name.endswith("_local") else "ending_candidates"
                for end in endings:
                    if len(end) < 2 or end[-1] not in rules["pairs"][gate].get(end[-2], ""):
                        sys.exit(f"cyrillic.json: add the last two letters of {end} to {gate}")
        codes = set(self.cyrillic["language_words"]) | set(self.cyrillic["rules"]["spellings"]["clues"].values())
        if missing := codes - self.cyrillic_languages.keys():
            sys.exit(f"cyrillic.json: no national convention for {sorted(missing)}")
        if unread:
            sys.exit(f"{tables}: no loader reads {', '.join(sorted(unread))}.json")

        pre_raw = self.brahmic.get("pre_signs", {})
        if isinstance(pre_raw, dict):
            self.brahmic_pre_sign_map: dict[str, str] = pre_raw
            self.brahmic_pre_sign_set: set[str] = set(pre_raw)
        else:
            self.brahmic_pre_sign_map = {}
            self.brahmic_pre_sign_set = set(pre_raw)

        explicit_sids = {int(b["script_id"]) for b in self.brahmic["blocks"].values() if "script_id" in b}
        next_auto_sid = 1
        self.brahmic_blocks: list[tuple[str, int, int, str, int, str]] = []
        for block_name, b in self.brahmic["blocks"].items():
            if "script_id" in b:
                sid = int(b["script_id"])
                if sid <= 0 or sid >= (1 << 24):
                    sys.exit(f"brahmic.json: block {block_name!r} script_id {sid} out of range")
            else:
                while next_auto_sid in explicit_sids:
                    next_auto_sid += 1
                sid = next_auto_sid
                explicit_sids.add(sid)
                next_auto_sid += 1
            first_cp = int(b["first"], 16)
            last_cp = int(b["last"], 16)
            prefix = b.get("prefix", block_name)
            self.brahmic_blocks.append((block_name, first_cp, last_cp, b["reading"], sid, prefix))
        self.brahmic_blocks.sort(key=lambda item: item[1])
        for i in range(1, len(self.brahmic_blocks)):
            if self.brahmic_blocks[i][1] <= self.brahmic_blocks[i - 1][2]:
                sys.exit(
                    f"brahmic.json: overlapping blocks {self.brahmic_blocks[i - 1][0]!r} "
                    f"and {self.brahmic_blocks[i][0]!r}"
                )

        self.latin_alternates = self.load_latin_alternates()
        self.latin_alternate_letters = {letter for rows in self.latin_alternates.values() for letter, _ in rows}
        for kind in ("spellings", "letters"):
            for rows in self.latin["rules"][kind].values():
                self.latin_alternate_letters.update(rows)
        self.cyrillic_letters = self.cyrillic["letters"]
        self.language_of: dict[str, str] = {}
        for lang, letters in self.cyrillic["language_letters"].items():
            for letter in letters:
                self.language_of[letter] = lang
        self.cyrillic_by_name = {
            name(ch).replace("CYRILLIC SMALL LETTER ", ""): ch
            for ch in self.cyrillic_letters
        }
        self.georgian_by_name = {
            name(ch).replace("GEORGIAN LETTER ", ""): ch
            for ch in self.georgian["letters"]
        }

        # Plain letter tables consulted by transliterate(), after NFKC,
        # lowercasing, and NFD have run.
        surfaces = [self.abjad[s].get("surface", {}) for s in ("arabic", "hebrew", "syriac")]
        drops = [{ch: "" for ch in self.abjad[s].get("drop", "")} for s in ("arabic", "hebrew", "syriac")]
        extra_tables: list[dict[str, str]] = []
        for extra_json in (self.other, self.classical):
            for key, val in extra_json.items():
                if key == "_drop":
                    extra_tables.append({ch: "" for ch in val})
                elif not key.startswith("_") and isinstance(val, dict):
                    extra_tables.append(val)
        self.letters: dict[str, str] = {}
        for table in (
            without_doc(self.latin["letters"]), self.punct, self.greek["letters"],
            self.cyrillic_letters, self.georgian["letters"], self.armenian["punctuation"],
            *extra_tables, *surfaces, *drops,
        ):
            for key, value in table.items():
                if key in self.letters and self.letters[key] != value:
                    sys.exit(f"conflicting readings for {key!r}")
                self.letters[key] = value

        allowed_han = None if profile == "full" else CORE_HAN_FILES
        self.han_authored, self.han_authored_locations = load_authored_han(tables / "han", allowed_han)
        self.han_pinyin: dict[str, str] = {}
        self.han_readings: dict[str, list[str]] = {}
        self.simplified: dict[str, str] = {}

        if profile == "full":
            pinyin_path = tables.parent / "unihan" / "han_pinyin.tsv"
            for line_number, (reading_field, characters) in tsv_rows(pinyin_path, 2):
                reading = toneless_pinyin(reading_field)
                if reading is None or reading != reading_field:
                    sys.exit(f"{pinyin_path}:{line_number}: invalid toneless pinyin {reading_field!r}")
                for ch in characters:
                    if not is_unified_han(ch):
                        sys.exit(f"{pinyin_path}:{line_number}: expected unified Han ideographs")
                    reject_authored_overlap(pinyin_path, line_number, ch, self.han_authored_locations)
                    if ch in self.han_pinyin:
                        sys.exit(f"{pinyin_path}:{line_number}: duplicate Unihan pinyin ideograph {ch!r}")
                    self.han_pinyin[ch] = reading

            multi_path = tables.parent / "unihan" / "han_multi.tsv"
            for line_number, (ideograph, readings_field) in tsv_rows(multi_path, 2):
                if not is_unified_han(ideograph):
                    sys.exit(f"{multi_path}:{line_number}: expected one unified Han ideograph")
                if ideograph in self.han_authored_locations:
                    continue
                tokens = readings_field.split()
                if not tokens:
                    sys.exit(f"{multi_path}:{line_number}: readings must be non-empty")
                readings: list[str] = []
                for token in tokens:
                    r = toneless_pinyin(token)
                    if r is None:
                        sys.exit(f"{multi_path}:{line_number}: invalid pinyin reading {token!r}")
                    readings.append(r)
                deduped = list(dict.fromkeys(readings))
                if ideograph in self.han_pinyin and self.han_pinyin[ideograph] not in deduped:
                    deduped.insert(0, self.han_pinyin[ideograph])
                elif ideograph not in self.han_pinyin:
                    self.han_pinyin[ideograph] = deduped[0]
                if len(deduped) > 1:
                    self.han_readings[ideograph] = deduped

            simplified_path = tables.parent / "unihan" / "han_simplified.tsv"
            for line_number, (simple, traditional) in tsv_rows(simplified_path, 2):
                if not is_unified_han(simple):
                    sys.exit(f"{simplified_path}:{line_number}: expected one simplified Han ideograph")
                for ch in traditional:
                    reject_authored_overlap(simplified_path, line_number, ch, self.han_authored_locations)
                    if not is_unified_han(ch):
                        sys.exit(f"{simplified_path}:{line_number}: expected traditional Han ideographs")
                    self.simplified[ch] = simple

        for ch, (readings, simplified) in self.han_authored.items():
            if readings:
                self.han_pinyin[ch] = readings[0]
            if len(readings) > 1:
                self.han_readings[ch] = readings
            if simplified:
                self.simplified[ch] = simplified
        try:
            self.simplified = resolve_simplification_chains(self.simplified)
        except ValueError as exc:
            sys.exit(str(exc))
        check_han_reading_counts(self.han_readings, self.han_pinyin,
                                 han_rules["letters"]["reading_variants"] | self.simplified)

        self.chinese_words = load_han_words(tables / "han" / "words.tsv", self.simplified)
        han_romanization(tables / "han", han_rules, self.simplified)
        self.rules.load("zh", han_rules)
        self.rules.load("ja", load_json(tables / "ja" / "rules.json"))
        ja_dir = tables / "ja"
        self.ja_words = load_ja_words(ja_dir / "words.tsv")
        self.ja_names = load_ja_words(ja_dir / "names.tsv")
        add_ja_name_parts(self.ja_names, ja_dir / "family-parts.tsv", "F")
        add_ja_name_parts(self.ja_names, ja_dir / "given-parts.tsv", "G")
        write_out_repeats(self.ja_names)
        self.ja_okurigana = load_ja_okurigana(ja_dir / "okurigana.tsv")
        self.ja_kanji = load_ja_kanji(ja_dir / "kanji.tsv")
        self.ja_variants = load_ja_variants(ja_dir / "variants.tsv")
        self.ja_counters = load_ja_words(ja_dir / "counters.tsv")
        self.kana_ids: dict[str, int] = {}

    # Transliteration of one normalized, lowercase, mark-free character.

    def transliterate(self, ch: str) -> Optional[str]:
        if ch in self.letters:
            return self.letters[ch]
        digit = ucd.decimal(ch, None)
        if digit is not None:
            return str(digit)
        n = name(ch)
        for rule in (
            self.latin_by_name, self.cyrillic_by_base, self.georgian_by_base,
            self.syllable_by_name,
        ):
            value = rule(ch, n)
            if value is not None:
                return value
        return None

    SHAPE_WORDS = {
        "SMALL", "CAPITAL", "TURNED", "REVERSED", "INVERTED", "SCRIPT", "CLOSED", "OPEN", "BAR",
        "BARRED", "DOTLESS", "LONG", "SIDEWAYS", "INSULAR", "MIDDLE-WELSH", "BLACKLETTER",
        "STRETCHED", "BROKEN", "BOTTOM", "TOP", "HALF", "LEFT", "RIGHT", "ROUND", "VOLAPUK",
        "OLD", "POLISH", "LIGATURE", "SUBSCRIPT", "RETROFLEX", "MODIFIER", "LETTER", "DIGRAPH",
        "VISIGOTHIC",
    }

    def latin_by_name(self, ch: str, n: str) -> Optional[str]:
        if not n.startswith("LATIN "):
            return None
        stem = n.split(" WITH ")[0].split()[1:]
        named = " ".join(w for w in stem if w not in {"SMALL", "CAPITAL", "LETTER", "LIGATURE"})
        if named in self.latin["named"]:
            return self.latin["named"][named]
        words = [w for w in stem if w not in self.SHAPE_WORDS]
        if len(words) == 1 and words[0].isalpha() and words[0].isascii() and len(words[0]) <= 3:
            return words[0].lower()
        joined = " ".join(words)
        return self.latin["named"].get(joined)

    CYRILLIC_QUALIFIERS = {
        "ABKHASIAN", "KOMI", "BASHKIR", "ALEUT", "BYELORUSSIAN-UKRAINIAN",
        "SEMISOFT", "OLD", "SLAVONIC", "CLOSED", "REVERSED", "BARRED", "ROUNDED",
        "IOTIFIED", "DOUBLE", "BROAD", "MONOGRAPH", "MONOCULAR", "BINOCULAR",
        "DOUBLE MONOCULAR", "MULTIOCULAR", "CROSSED", "TALL", "NARROW", "SOFT",
    }

    def cyrillic_by_base(self, ch: str, n: str) -> Optional[str]:
        if not n.startswith("CYRILLIC SMALL LETTER "):
            return None
        stem = n[len("CYRILLIC SMALL LETTER "):].split(" WITH ")[0]
        words = stem.split()
        for start in range(len(words)):
            key = " ".join(words[start:])
            if key in self.cyrillic_by_name:
                return self.cyrillic_letters[self.cyrillic_by_name[key]]
        words = [w for w in words if w not in self.CYRILLIC_QUALIFIERS]
        key = " ".join(words)
        base = self.cyrillic_by_name.get(key)
        return self.cyrillic_letters[base] if base else None

    def georgian_by_base(self, ch: str, n: str) -> Optional[str]:
        if not n.startswith("GEORGIAN SMALL LETTER "):
            return None
        base = self.georgian_by_name.get(n[len("GEORGIAN SMALL LETTER "):])
        return self.georgian["letters"][base] if base else None

    @staticmethod
    def syllable_by_name(ch: str, n: str) -> Optional[str]:
        """Scripts whose character names spell the sound: syllabaries and a few alphabets."""
        cp = ord(ch)
        words = n.split()
        if n.startswith((
            "NEGATIVE CIRCLED LATIN CAPITAL LETTER ",
            "NEGATIVE SQUARED LATIN CAPITAL LETTER ",
            "REGIONAL INDICATOR SYMBOL LETTER ",
        )):
            return words[-1].lower()
        if n.startswith("ETHIOPIC SYLLABLE "):
            tokens = [w for w in words[2:] if w not in {"SEBATBEIT", "GURAGE", "BENCH", "OROMO"}]
            vowel_only = tokens[0] in {"GLOTTAL", "PHARYNGEAL"}
            syl = tokens[-1]
            if syl.endswith("EE"):
                syl = syl[:-2] + "E"
            elif syl.endswith("AA"):
                syl = syl[:-2] + "A"
            elif syl.endswith("E") and len(syl) > 1 and syl[-2] not in "AEIOU" and not vowel_only:
                syl = syl[:-1]
            return syl.lower()
        if n.startswith(("CHEROKEE LETTER ", "CHEROKEE SMALL LETTER ", "YI SYLLABLE ", "VAI SYLLABLE ")):
            return words[-1].lower() if words[-1].isalpha() else None
        if n.startswith("CANADIAN SYLLABICS "):
            if cp in CANADIAN_SYLLABICS_FINALS:
                return CANADIAN_SYLLABICS_FINALS[cp]
            last = words[-1]
            stop = {
                "DOT", "RING", "ACUTE", "GRAVE", "BOTTOM", "TOP", "HALF", "SMALL", "RAISED",
                "DOUBLE", "HYPHEN", "FULL", "STOP", "SYLLABICS", "MIDDLE", "HOOK", "CROSS",
                "TRIANGLE", "BAR", "DIAMOND", "SEPARATOR", "PLUS", "TACK", "SIGN", "STROKE",
                "STROKES",
            }
            return last.lower() if last.isalpha() and len(last) <= 5 and last not in stop else None
        if n.startswith(("BOPOMOFO LETTER ", "BOPOMOFO FINAL LETTER ")):
            sound = words[-1]
            special = {"IU": "u", "EH": "e", "AU": "ao", "IH": "i"}
            return special.get(sound, sound.lower())
        if n.startswith("MONGOLIAN LETTER "):
            tokens = [w for w in words[2:] if w not in {"TODO", "SIBE", "MANCHU", "ALI", "GALI"}]
            if not tokens:
                return None
            sound = tokens[-1]
            vowels = {"A": "a", "E": "e", "I": "i", "O": "o", "U": "u", "OE": "o", "UE": "u", "EE": "e"}
            if sound in vowels:
                return vowels[sound]
            special = {"ANG": "ng", "HAA": "h", "ZHI": "zh", "CHI": "ch"}
            if sound in special:
                return special[sound]
            return sound[:-1].lower() if sound.endswith("A") and len(sound) > 1 else sound.lower()
        if n.startswith(("NKO LETTER ", "LISU LETTER ")):
            tokens = [w for w in words[2:] if w not in {"WOLOSO", "JONA", "TONE"}]
            if not tokens or not tokens[-1].isalpha():
                return None
            sound = tokens[0] if n.startswith("NKO") else tokens[-1]
            vowels = {"A": "a", "EE": "e", "I": "i", "E": "e", "U": "u", "OO": "o", "O": "o",
                      "AE": "a", "EU": "e", "UE": "u", "UH": "u", "OE": "o"}
            if sound == "DAGBASINNA":
                return "e"
            if sound in vowels:
                return vowels[sound]
            return sound[:-1].lower() if sound.endswith("A") and len(sound) > 1 else sound.lower()
        if n.startswith("TIFINAGH LETTER "):
            sound = words[-1]
            base = {"YA": "a", "YI": "i", "YU": "u", "YEY": "e", "YAA": "", "YE": "e", "YO": "o"}
            if sound in base:
                return base[sound]
            if sound.startswith("YA") and len(sound) > 2:
                cons = sound[2:]
                if len(cons) == 2 and cons[0] == cons[1]:
                    cons = cons[0]
                return cons.lower()
            return None
        if n.startswith("HENTAIGANA LETTER "):
            return words[-1].split("-")[0].lower()
        if cp > 0xFFFF and n.startswith(("HIRAGANA LETTER ", "KATAKANA LETTER ")):
            if "MINNAN " in n:
                return ""
            sound = words[-1]
            return sound.lower() if sound.isalpha() else None
        if n.startswith("RUNIC LETTER "):
            last = words[-1]
            return last.lower() if last.isalpha() and len(last) <= 2 else None
        return None

    # Primary fold of a code point.

    def handler_script(self, ch: str) -> Optional[int]:
        """The script whose handler reads this code point in every pass, or None."""
        cp = ord(ch)
        if cp in (0x309B, 0x309C):
            return S["Kana"]
        if in_ranges(cp, KANA_RANGES) or ch in self.kana["katakana"]:
            return S["Kana"] if len(ucd.normalize("NFKC", ch)) == 1 else None
        if HANGUL_SYLLABLES[0] <= cp <= HANGUL_SYLLABLES[1] or 0x1100 <= cp <= 0x11FF:
            return S["Hangul"]
        if (0xA960 <= cp <= 0xA97F or 0xD7B0 <= cp <= 0xD7FF) and ucd.category(ch) != "Cn":
            return S["Hangul"]
        if cp in HAN_ITERATION:
            return S["Han"]
        low = ucd.lower(ch)
        if len(low) == 1 and low in self.armenian["letters"]:
            return S["Armenian"]
        return None

    def primary_text(self, ch: str, depth: int = 0) -> Optional[str]:
        """Primary fold of one character, or None when a handler has to read it."""
        assert depth < 8, ch
        if self.handler_script(ch) is not None:
            return None
        if is_dropped_control(ch):
            return ""
        if ch in self.punct:
            return self.punct[ch]
        nfkc = ucd.normalize("NFKC", ch)
        if nfkc != ch:
            return self.join(self.primary_text(c, depth + 1) for c in nfkc)
        if is_han(ord(ch)):
            return self.simplified.get(ch, ch)
        low = ucd.lower(ch)
        if low != ch:
            if ch in self.letters and low not in self.letters:
                return self.letters[ch]
            return self.join(self.primary_text(c, depth + 1) for c in low)
        if ch in self.letters:
            return self.letters[ch]
        nfd = ucd.normalize("NFD", ch)
        if nfd != ch:
            return self.join(self.primary_text(c, depth + 1) for c in nfd if not is_generic_mark(c))
        if is_generic_mark(ch):
            return ""
        value = self.transliterate(ch)
        return ch if value is None else value

    @staticmethod
    def join(parts) -> Optional[str]:
        parts = list(parts)
        return None if any(p is None for p in parts) else "".join(parts)

    ARABIC_FA_LETTERS = {
        0x067E, 0x0686, 0x0698, 0x06AF, 0x06A9, 0x06CC, 0x06C1, 0x06BE,
        0x06C0, 0x06C3, 0x0679, 0x0688, 0x0691, 0x06BA, 0x06D2, 0x06D3,
    }

    def script_of(self, ch: str) -> int:
        """Script id recorded in an entry: which alternate reading applies to it."""
        cp = ord(ch)
        if in_ranges(cp, GENERIC_MARK_RANGES) or cp in (0x200C, 0x200D):
            return S["Inherited"]
        nfkc = ucd.normalize("NFKC", ch)
        first = nfkc[0] if nfkc else ch
        if is_han(ord(first)) or ord(first) in HAN_ITERATION or ord(first) in HAN_MARKS:
            return S["Han"]
        if ucd.category(first)[0] in "LM":
            for script, (lo, hi) in (("Thai", (0x0E00, 0x0E7F)), ("Lao", (0x0E80, 0x0EFF))):
                if lo <= ord(first) <= hi:
                    return S[script]
            if self.brahmic_block(ord(ch)) is not None:
                return S["Brahmic"]
            abjad = self.abjad_script(ord(first))
            if abjad is not None:
                if abjad == "Arabic" and ord(first) in self.ARABIC_FA_LETTERS:
                    return S["ArabicFa"]
                return S[abjad]
            if 0x0F00 <= ord(first) <= 0x0FFF:
                return S["Tibetan"]
        if ord(first) in (0x0F0B, 0x0F0C):
            return S["Tibetan"]
        if ord(first) == 0x05F3:
            return S["Hebrew"]
        low = ucd.lower(first)
        composed = ucd.normalize("NFC", low)
        vietnamese = len(composed) == 1 and (composed in LATIN_VI_CHARS or 0x1EA0 <= ord(composed) <= 0x1EF9)
        if composed in self.latin_alternate_letters:
            return S["LatinViAlt" if vietnamese else "LatinAlt"]
        if vietnamese:
            return S["LatinVi"]
        n = name(first)
        if n.startswith("LATIN "):
            return S["Latin"]
        if composed in self.georgian["letters"]:
            return S["Georgian"]
        if n.startswith("GREEK ") and "LETTER" in n:
            return S["Greek"]
        if n.startswith("CYRILLIC ") and ("LETTER" in n or composed in self.cyrillic_letters):
            lang = self.language_of.get(composed)
            return S[{"uk": "CyrillicUk", "be": "CyrillicBe", "sr": "CyrillicSr"}[lang]] if lang else S["Cyrillic"]
        return S["None"]

    def handler_form(self, ch: str, script: int) -> str:
        """The code points a script handler reads for `ch`."""
        if script == S["Greek"]:
            return ucd.normalize("NFD", ucd.lower(ucd.normalize("NFKC", ch)))
        if script in (
            S["Cyrillic"], S["CyrillicUk"], S["CyrillicBe"], S["CyrillicSr"],
            S["Armenian"], S["Georgian"], S["LatinAlt"], S["LatinViAlt"],
        ):
            return ucd.normalize("NFC", ucd.lower(ucd.normalize("NFKC", ch)))
        if script == S["Han"]:
            return ucd.normalize("NFKC", ch)
        if script == S["Lao"] and ord(ch) in (0x0EDC, 0x0EDD):
            return ucd.normalize("NFKC", ch)
        if script in (S["Arabic"], S["ArabicFa"], S["Hebrew"]) and ord(ch) >= 0xFB1D:
            return ucd.normalize("NFKC", ch)
        if script == S["Tibetan"]:
            return ucd.normalize("NFD", ch)
        return ch

    def entry_for(self, cp: int) -> tuple[int, Optional[str]]:
        """(entry, handler form or None) for one code point."""
        ch = chr(cp)
        if 0xD800 <= cp <= 0xDFFF:
            return pack(KEEP, S["None"]), None
        if cp < 0x80:
            if is_dropped_control(ch):
                return pack(DROP, S["None"]), None
            if "A" <= ch <= "Z":
                return pack(CHAR, S["Latin"], ord(ch.lower())), None
            return pack(KEEP, S["Latin"] if ch.isalpha() else S["None"]), None

        handler = self.handler_script(ch)
        if handler is not None:
            return self.handler_entry(ch, handler)
        nfkc = ucd.normalize("NFKC", ch)
        if 0x3200 <= cp <= 0x327f and re.fullmatch(r"\(?[가-힣]+\)?", nfkc):
            # Handler decompositions retain the source position and keep the syllables in their Hangul run.
            return pack(SCRIPT, S["Hangul"], decomp=True), nfkc
        if len(nfkc) == 1 and nfkc != ch and self.handler_script(nfkc) is not None:
            return self.handler_entry(nfkc, self.handler_script(nfkc))

        text = self.primary_text(ch)
        script = self.script_of(ch)
        if text is None:
            off, length = self.pool.add(nfkc)
            return pack(EXPAND, S["None"], off, length), None
        form = None
        if script in (
            S["Greek"], S["Georgian"], S["Cyrillic"], S["CyrillicUk"], S["CyrillicBe"], S["CyrillicSr"],
            S["LatinAlt"], S["LatinViAlt"], S["Han"], S["Lao"], S["Arabic"], S["ArabicFa"], S["Hebrew"], S["Tibetan"],
        ):
            candidate = self.handler_form(ch, script)
            if candidate != ch:
                form = candidate
        if text == ch:
            entry = pack(KEEP, script, decomp=form is not None)
        elif text == "":
            entry = pack(DROP, script, decomp=form is not None)
        elif len(text) == 1 and ord(text) < 0x10000:
            entry = pack(CHAR, script, ord(text), decomp=form is not None)
        else:
            off, length = self.pool.add(text)
            entry = pack(POOL, script, off, length, decomp=form is not None)
        return entry, form

    def handler_entry(self, ch: str, script: int) -> tuple[int, Optional[str]]:
        cp = ord(ch)
        if script == S["Kana"]:
            return pack(SCRIPT, script, self.kana_id(ch)), None
        if script == S["Hangul"]:
            return pack(SCRIPT, script, self.hangul_payload(cp)), None
        if script == S["Han"]:
            return pack(SCRIPT, script), None
        if script == S["Armenian"]:
            low = ucd.normalize("NFC", ucd.lower(ch))
            return pack(SCRIPT, script, decomp=low != ch), (low if low != ch else None)
        raise AssertionError(ch)

    # Abjads.

    ABJAD_BLOCKS = [
        ("Arabic", 0x0600, 0x06FF), ("Arabic", 0x0750, 0x077F), ("Arabic", 0x08A0, 0x08FF),
        ("Arabic", 0xFB50, 0xFDFF), ("Arabic", 0xFE70, 0xFEFF), ("Hebrew", 0x0590, 0x05FF),
        ("Hebrew", 0xFB1D, 0xFB4F), ("Syriac", 0x0700, 0x074F), ("Syriac", 0x0860, 0x086F),
        ("Thaana", 0x0780, 0x07BF),
    ]
    ABJAD_READER_BLOCKS = [
        ("Arabic", 0x0600, 0x06FF), ("Arabic", 0x0750, 0x077F), ("Arabic", 0x08A0, 0x08FF),
        ("Hebrew", 0x0590, 0x05FF), ("Syriac", 0x0700, 0x074F), ("Syriac", 0x0860, 0x086F),
        ("Thaana", 0x0780, 0x07BF),
    ]

    def abjad_script(self, cp: int) -> Optional[str]:
        for script, lo, hi in self.ABJAD_BLOCKS:
            if lo <= cp <= hi:
                return script
        return None

    ABJAD_ROLES = {
        "alef": "Alef", "ain": "Ain", "waw": "Waw", "yeh": "Yeh", "maksura": "Maksura",
        "marbuta": "Marbuta", "hamza": "Hamza", "vowel": "VowelLetter", "vav": "Waw",
        "yod": "Yeh", "he": "He", "shin": "Shin",
    }
    ABJAD_MARKS = {
        "shadda": "Shadda", "sukun": "Sukun", "dagesh": "Dagesh", "shin": "ShinDot",
        "sin": "SinDot", "rafe": "Rafe", "geresh": "Geresh", "sheva": "Sheva",
    }

    def abjad_info(self, script: str, cp: int) -> tuple[str, list[str], str, str]:
        """(role, [style 1-3 spellings], soft spelling, geresh spelling) of an abjad code point."""
        table = self.abjad[script.lower()]
        ch = chr(cp)

        def styles(value) -> list[str]:
            values = [value] if isinstance(value, str) else list(value)
            while len(values) < 3:
                values.append(values[-1])
            return values

        soft = self.abjad["hebrew"]["soft"].get(ch, "") if script == "Hebrew" else ""
        geresh = self.abjad["hebrew"]["geresh"].get(ch, "") if script == "Hebrew" else ""
        roles = table.get("roles", {})
        if ch in roles:
            role = roles[ch]
            kind, value = (role, "") if isinstance(role, str) else (role[0], role[1])
            spelled = styles(value)
            if kind == "alef" and isinstance(role, str):
                spelled = styles("a")
            if script == "Hebrew" and kind == "shin":
                spelled = styles("sh")
            return self.ABJAD_ROLES[kind], spelled, soft, geresh
        if ch in table.get("letters", {}):
            return "Consonant", styles(table["letters"][ch]), soft, geresh
        marks = table.get("marks", {})
        if ch in marks:
            mark = marks[ch]
            if isinstance(mark, str) and mark in self.ABJAD_MARKS:
                return self.ABJAD_MARKS[mark], styles(""), "", ""
            return "Vowel", styles(mark), "", ""
        n = name(ch)
        if script == "Arabic" and n.startswith("ARABIC LETTER "):
            stem = n[len("ARABIC LETTER "):].split(" WITH ")[0]
            for words in (stem, stem.split()[-1]):
                if words in table["names"]:
                    return "Consonant", styles(table["names"][words]), "", ""
        return "None", styles(""), "", ""

    def load_latin_alternates(self) -> dict[int, dict[tuple[str, int], str]]:
        """Reading -> {(letter, convention id): spelling}."""
        by_name = {row["name"]: row for row in self.conventions
                   if row["script"] == "LatinAlt" and row["reading"] <= 2}
        table = without_doc(self.latin["alternates"])
        if set(table) != set(by_name):
            sys.exit(f"latin.json: alternates and the Latin conventions differ: {sorted(set(table) ^ set(by_name))}")
        alternates: dict[int, dict[tuple[str, int], str]] = {1: {}, 2: {}}
        if sum(row["reading"] == 1 for row in by_name.values()) > 6:
            sys.exit("latin.json: at most six conventions can combine in a token style")
        for convention, letters in table.items():
            row = by_name[convention]
            for letter, spelling in letters.items():
                if (letter.isascii() or len(letter) != 1 or letter != ucd.normalize("NFKC", ucd.lower(letter))
                        or not name(letter).startswith("LATIN SMALL LETTER ")):
                    sys.exit(f"latin.json: {convention}: {letter!r} is not one lower-case Latin letter beyond a to z")
                if not isinstance(spelling, str) or not re.fullmatch(r"[a-z']+", spelling):
                    sys.exit(f"latin.json: {convention}: {letter} is spelled {spelling!r}, not in a-z and apostrophe")
                shared = {text for (other, _), text in alternates[row["reading"]].items() if other == letter}
                if shared - {spelling}:
                    sys.exit(f"latin.json: {convention} spells {letter} as {spelling}, but a convention with the "
                             f"same reading spells it {shared.pop()}")
                alternates[row["reading"]][letter, row["id"]] = spelling
        return alternates

    # Tibetan.

    def tibetan_info(self, cp: int) -> tuple[str, str]:
        """(role, spelling) of a Tibetan code point."""
        n = name(chr(cp))
        if cp in (0x0F0B, 0x0F0C):
            return "Tsheg", ""
        for prefix, role in (("TIBETAN LETTER ", "Base"), ("TIBETAN SUBJOINED LETTER ", "Subjoined")):
            if n.startswith(prefix):
                stem = n[len(prefix):]
                stem = stem[:-1] if stem.endswith("A") else stem
                sound = self.tibetan["sounds"].get(stem.strip())
                return (role, sound) if sound is not None else ("None", "")
        if n.startswith("TIBETAN VOWEL SIGN "):
            vowel = self.tibetan["vowels"].get(n[len("TIBETAN VOWEL SIGN "):])
            return ("Vowel", vowel) if vowel is not None else ("None", "")
        if cp in (0x0F7E, 0x0F82, 0x0F83):
            return "Coda", "m"
        if cp == 0x0F7F:
            return "Coda", "h"
        return "None", ""

    # Brahmic.

    def brahmic_block(self, cp: int):
        for block in self.brahmic_blocks:
            if block[1] <= cp <= block[2]:
                return block
        return None

    def strip_qualifiers(self, words: list[str]) -> list[str]:
        qualifiers = set(self.brahmic["qualifiers"])
        return [w for w in words if w not in qualifiers]

    def brahmic_vowel(self, stem: str) -> Optional[str]:
        stem = " ".join(self.strip_qualifiers(stem.split()))
        return self.brahmic["vowels"].get(stem)

    def brahmic_info(self, cp: int) -> tuple[str, str, str, str]:
        """(role, inherent vowel, spelling, alternate spelling) of a Brahmic code point."""
        ch = chr(cp)
        block = self.brahmic_block(cp)
        script, _, _, reading, _, prefix = block
        if ucd.category(ch)[0] not in "LM":
            return "None", "", "", ""
        if ch in self.brahmic_pre_sign_map:
            return "PreSign", "", self.brahmic_pre_sign_map[ch], ""
        table_key = script.lower().replace(" ", "_")
        table = self.brahmic.get(table_key)
        if isinstance(table, dict):
            if ch in table.get("consonants", {}):
                val = table["consonants"][ch]
                if isinstance(val, list):
                    sound = val[0]
                    inherent = val[1] if len(val) > 1 else "a"
                else:
                    sound, inherent = val, "a"
                alt = "w" if sound == "v" and reading in ("north", "bengali") else sound
                return "Consonant", inherent, sound, alt
            if ch in table.get("vowels", {}):
                return "Vowel", "", table["vowels"][ch], ""
            if ch in table.get("pre_signs", {}):
                return "PreSign", "", table["pre_signs"][ch], ""
            if ch in table.get("signs", {}):
                sign_role = "PreSign" if ch in self.brahmic_pre_sign_set else "Sign"
                return sign_role, "", table["signs"][ch], ""
            if ch in table.get("finals", {}):
                val = table["finals"][ch]
                return "Final", "", val, val
            if ch in table.get("medials", {}):
                val = table["medials"][ch]
                return ("Medial", "", val[0], val[1]) if isinstance(val, list) else ("Medial", "", val, val)
            if ch in table.get("roles", {}):
                return table["roles"][ch], "", "", ""
        n = name(ch)
        if n.startswith(prefix + " "):
            rest = n[len(prefix) + 1:]
        else:
            short_prefix = prefix.split(" EXTENDED")[0].split(" SUPPLEMENT")[0]
            if n.startswith(short_prefix + " "):
                rest = n[len(short_prefix) + 1:]
            else:
                rest = n
        if rest.startswith("LETTER "):
            stem = rest[len("LETTER "):]
            if stem.startswith("CHILLU "):
                key = stem[len("CHILLU "):]
                if key not in self.brahmic["consonants"]:
                    raise ValueError(f"unknown Brahmic chillu {key!r} in block {script} at U+{cp:04X} ({n})")
                sound = self.brahmic["consonants"][key]
                return "Final", "", sound, sound
            if stem.startswith("FINAL "):
                key = stem[len("FINAL "):].strip()
                if key not in self.brahmic["consonants"]:
                    raise ValueError(f"unknown Brahmic final {key!r} in block {script} at U+{cp:04X} ({n})")
                sound = self.brahmic["consonants"][key]
                return "Final", "", sound, sound
            if stem in ("KHANDA TA", "DOT REPH"):
                sound = "t" if stem == "KHANDA TA" else "r"
                return "Final", "", sound, sound
            if script == "MYANMAR" and stem == "A":
                return "Consonant", "a", "", ""
            if script == "KHMER" and stem == "QA":
                return "Consonant", "a", self.brahmic["consonants"]["Q_KHMER"], ""
            if " ".join(self.strip_qualifiers(stem.split())) in self.brahmic["vowel_letters"]:
                return "Vowel", "", self.brahmic_vowel(stem) or "", ""
            words = self.strip_qualifiers(stem.split())
            stem = " ".join(words)
            inherent = "a"
            if script == "KHMER" and stem.endswith("O"):
                base, inherent = stem[:-1], "o"
            elif stem.endswith("A"):
                base = stem[:-1]
            else:
                base = stem
            if script == "KHMER" and base == "NY":
                base = "NY_KHMER"
            key = base.strip()
            if key not in self.brahmic["consonants"]:
                raise ValueError(f"unknown Brahmic consonant {key!r} in block {script} at U+{cp:04X} ({n})")
            sound = self.brahmic["consonants"][key]
            alt = "w" if sound == "v" and reading in ("north", "bengali") else sound
            return "Consonant", inherent, sound, alt
        if rest.startswith("VOWEL SIGN "):
            vowel = self.brahmic_vowel(rest[len("VOWEL SIGN "):])
            if vowel is None:
                return "None", "", "", ""
            return ("PreSign" if ch in self.brahmic_pre_sign_set else "Sign"), "", vowel, ""
        if rest.startswith("VOWEL "):
            vowel = self.brahmic_vowel(rest[len("VOWEL "):])
            if vowel is None:
                return "None", "", "", ""
            return ("PreSign" if ch in self.brahmic_pre_sign_set else "Sign"), "", vowel, ""
        if rest.startswith("INDEPENDENT VOWEL "):
            vowel = self.brahmic_vowel(rest[len("INDEPENDENT VOWEL "):])
            return ("Vowel", "", vowel, "") if vowel is not None else ("None", "", "", "")
        if rest.startswith("CONSONANT SIGN MEDIAL "):
            spelled = self.brahmic["medials"].get(rest.split()[-1])
            return ("Medial", "", spelled[0], spelled[1]) if spelled else ("None", "", "", "")
        if rest in ("SIGN YUUKALEAPINTU", "SIGN SAMYOK SANNYA"):
            return "Sign", "", "a", ""
        roles = {
            "SIGN VIRAMA": "Virama", "SIGN ASAT": "Virama", "SIGN COENG": "Virama",
            "SIGN AL-LAKUNA": "Virama", "SIGN VIRIAM": "Virama", "SIGN BANTOC": "Virama",
            "PANGKON": "Virama", "ADEG ADEG": "Virama", "SIGN PAMAAEH": "Virama",
            "SIGN SAKOT": "Virama", "SIGN KILLER": "Virama", "CONJOINER": "Virama",
            "VIRAMA": "Virama", "SIGN HASANTA": "Virama", "SIGN ALTERNATE HASANTA": "Virama",
            "SIGN PAMUDPOD": "Virama", "APUN IYEK": "Virama", "PANGOLAT": "Virama",
            "PANONGONAN": "Virama", "MAAYYAA": "Virama",
            "SIGN ANUSVARA": "Anusvara", "SIGN NIKAHIT": "Anusvara", "SIGN BINDI": "Anusvara",
            "TIPPI": "Anusvara", "SIGN ANUSVARAYA": "Anusvara", "SIGN CANDRABINDU": "Candrabindu",
            "SIGN VISARGA": "Visarga", "SIGN REAHMUK": "Visarga",
            "SIGN VISARGAYA": "Visarga", "SIGN NUKTA": "Nukta", "ADDAK": "Geminate",
            "SIGN TOANDAKHIAT": "Silencer", "SIGN MUUSIKATOAN": "Shifter", "SIGN TRIISAP": "Shifter",
        }
        role = roles.get(rest, "None")
        if role == "None" and ucd.combining(ch) == 9:
            role = "Virama"
        if script == "MYANMAR" and role == "Visarga":
            role = "None"
        if rest == "OM":
            return "Vowel", "", "om", ""
        return role, "", "", ""

    # Kana.

    def build_kana(self) -> None:
        """Assign kana ids and build the kana table."""
        rows: list[dict] = [dict(
            kind="None", reading=("", ""), consonant="", combine="", vowel="",
            voiced=0, semivoiced=0, hira=0,
        )]
        by_char: dict[str, int] = {}

        def reading(value) -> tuple[str, str]:
            return (value, value) if isinstance(value, str) else (value[0], value[1])

        kana = self.kana["kana"]
        small = self.kana["small"]
        combine = self.kana["combine"]
        for ch in sorted(set(kana) | set(small)):
            if ch in kana:
                wapuro, hepburn = reading(kana[ch])
                vowel = wapuro[-1] if wapuro and wapuro[-1] in "aiueo" else ""
                consonant = wapuro[:-1] if vowel else wapuro
                row = dict(
                    kind="Syllable", reading=(wapuro, hepburn), consonant=consonant,
                    combine=combine.get(ch, consonant), vowel=vowel, voiced=0,
                    semivoiced=0, hira=ord(ch),
                )
                if ch == "ん":
                    row["kind"] = "Moraic"
            else:
                value = small[ch]
                row = dict(
                    kind="Small" if value not in ("ka", "ke") else "Syllable",
                    reading=(value, value), consonant="", combine="", vowel=value[-1],
                    voiced=0, semivoiced=0, hira=ord(ch),
                )
            by_char[ch] = len(rows)
            rows.append(row)
        for ch, value in self.kana["katakana"].items():
            by_char[ch] = len(rows)
            vowel = value[-1] if value[-1] in "aiueo" else ""
            rows.append(dict(
                kind="Syllable", reading=(value, value),
                consonant=value[:-1] if vowel else value,
                combine=value[:-1] if vowel else value,
                vowel=vowel, voiced=0, semivoiced=0, hira=0,
            ))
        for kind, chars in (
            ("Sokuon", "っ"), ("Long", "ー"), ("Iteration", "ゝ"),
            ("VoicedIteration", "ゞ"), ("Dakuten", "゙"), ("Handakuten", "゚"),
        ):
            by_char[chars] = len(rows)
            rows.append(dict(
                kind=kind, reading=("", ""), consonant="", combine="", vowel="",
                voiced=0, semivoiced=0, hira=ord(chars),
            ))
        for ch, row_id in list(by_char.items()):
            row = rows[row_id]
            if row["kind"] not in ("Syllable", "Moraic"):
                continue
            for mark, field in (("゙", "voiced"), ("゚", "semivoiced")):
                composed = ucd.normalize("NFC", ch + mark)
                if len(composed) == 1 and composed in by_char:
                    row[field] = by_char[composed]
        aliases = {
            "ゕ": "ゕ", "ゖ": "ゖ", "゛": "゙", "゜": "゚",
            "ヽ": "ゝ", "ヾ": "ゞ", "〱": "ゝ", "〲": "ゞ",
            "〳": "ゝ", "〴": "ゞ", "〵": None, "ゟ": None, "ヿ": None, "ゐ": "ゐ",
        }
        for cp in range(0x30A1, 0x30F7):
            kata = chr(cp)
            hira = chr(cp - 0x60)
            if hira in by_char:
                by_char[kata] = by_char[hira]
        for kata, hira in aliases.items():
            if hira is not None and hira in by_char:
                by_char[kata] = by_char[hira]
        self.kana_rows = rows
        self.kana_ids = by_char

    def kana_id(self, ch: str) -> int:
        if ch in self.kana_ids:
            return self.kana_ids[ch]
        nfkc = ucd.normalize("NFKC", ch)
        if nfkc in self.kana_ids:
            return self.kana_ids[nfkc]
        if len(nfkc) == 2 and nfkc[0] == " " and nfkc[1] in self.kana_ids:
            return self.kana_ids[nfkc[1]]
        return 0

    # Hangul.

    @staticmethod
    def hangul_payload(cp: int) -> int:
        """0 for a syllable; 1 + kind * 32 + index for a modern jamo; 127 for others."""
        if HANGUL_SYLLABLES[0] <= cp <= HANGUL_SYLLABLES[1]:
            return 0
        jamo = ucd.normalize("NFKC", chr(cp))
        j = ord(jamo[0]) if len(jamo) == 1 else 0
        if 0x1100 <= j <= 0x1112:
            return 1 + 0 * 32 + (j - 0x1100)
        if 0x1161 <= j <= 0x1175:
            return 1 + 1 * 32 + (j - 0x1161)
        if 0x11A8 <= j <= 0x11C2:
            return 1 + 2 * 32 + (j - 0x11A7)
        return 127

    # Whole tables.

    def build(self) -> bytes:
        """Build the complete MZFT binary blob."""
        self.build_kana()
        bmp: list[int] = []
        forms: dict[int, str] = {}
        # Populate BMP and ASTR first so all Pool/Expand entry offsets stay < 131072.
        for cp in range(0x10000):
            entry, form = self.entry_for(cp)
            bmp.append(entry)
            if form is not None:
                forms[cp] = form
        for cp in list(range(0x3131, 0x318F)) + list(range(0xFFA0, 0xFFDD)):
            if self.hangul_payload(cp) != 127:
                bmp[cp] = pack(SCRIPT, S["Hangul"], self.hangul_payload(cp))
        astral: list[tuple[int, int]] = []
        for cp in range(0x10000, 0x110000):
            ch = chr(cp)
            if ucd.category(ch) == "Cn":
                continue
            if is_han(cp) and not 0x2F800 <= cp <= 0x2FA1F and ch not in self.simplified:
                continue
            entry, form = self.entry_for(cp)
            kind, script, _, _, _ = unpack(entry)
            if kind == KEEP and script == S["None"] and form is None:
                continue
            astral.append((cp, entry))
            if form is not None:
                forms[cp] = form
        if len(self.pool.data) >= (1 << PAYLOAD_BITS):
            sys.exit(f"primary entry pool prefix has {len(self.pool.data)} bytes; limit is {1 << PAYLOAD_BITS}")
        return self.emit(bmp, astral, forms)

    def emit(self, bmp: list[int], astral: list[tuple[int, int]], forms: dict[int, str]) -> bytes:
        pool = self.pool
        ps = pool.pack_str

        han_astral = [(lo, hi) for lo, hi in HAN_RANGES if lo >= 0x10000 and lo != 0x2F800]
        decomp_records = [(cp, ps(form)) for cp, form in sorted(forms.items())]

        # Kana.
        kana_records = [
            (
                KANA_KINDS.index(row["kind"]),
                ps(row["reading"][0]),
                ps(row["reading"][1]),
                ps(row["consonant"]),
                ps(row["combine"]),
                ord(row["vowel"]) if row["vowel"] else 0,
                row["voiced"],
                row["semivoiced"],
                row["hira"],
            )
            for row in self.kana_rows
        ]

        # Hangul.
        coda_order = ["k", "n", "t", "l", "m", "p", "ng"]
        rr, mr = self.hangul["rr"], self.hangul["mr"]
        names = self.hangul["names"]
        hangul_records = [
            (
                [ps(s) for s in style["initials"]]
                + [ps(s) for s in style[voiced]]
                + [ps(s) for s in style["vowels"]]
                + [ps(style["codas"][c]) for c in coda_order]
                + [ps(style["lateral"])]
            )
            for style, voiced in ((rr, "initials"), (mr, "voiced_initials"))
        ]
        surname_records = []
        for key in sorted(names["surnames"], key=lambda k: k.encode("utf-8")):
            syllables = names["surnames"][key]
            if len(key) not in (1, 2) or len(syllables) != len(key):
                sys.exit(f"hangul.json: surname {key!r} must have one spelling per one or two syllables")
            surname_records.append((
                ps(key),
                ps(syllables[0]),
                ps(syllables[1]) if len(syllables) == 2 else 0,
            ))
        if both := sorted(set(names["given"]) & set(self.hangul["rules"]["spellings"]["name_variants"])):
            sys.exit(f"hangul.json: given-name syllables with both a spelling and a variant: {both}")
        given_name_records = []
        for key in sorted(names["given"], key=lambda k: k.encode("utf-8")):
            if len(key) != 1 or not (0xAC00 <= ord(key) <= 0xD7A3):
                sys.exit(f"hangul.json: given-name key {key!r} must be one precomposed Hangul syllable")
            given_name_records.append((ps(key), ps(names["given"][key]), 0))

        # Han pinyin and readings.
        pinyin_syllables: list[str] = []
        syllable_id: dict[str, int] = {}

        def pinyin_id(reading: str) -> int:
            if reading not in syllable_id:
                syllable_id[reading] = len(pinyin_syllables) + 1
                pinyin_syllables.append(reading)
            return syllable_id[reading]

        bmp_pinyin = [0] * (0xA000 - 0x3400)
        astral_pinyin: list[tuple[int, int]] = []
        for ch, reading in sorted(self.han_pinyin.items()):
            cp = ord(ch)
            if 0x3400 <= cp < 0xA000:
                bmp_pinyin[cp - 0x3400] = pinyin_id(reading)
            elif cp >= 0x10000:
                astral_pinyin.append((cp, pinyin_id(reading)))
        reading_lists = [
            (ord(ch), [pinyin_id(reading) for reading in readings])
            for ch, readings in sorted(self.han_readings.items())
        ]
        reading_offsets: list[tuple[int, int, int]] = []
        reading_ids: list[int] = []
        for cp, ids in reading_lists:
            reading_offsets.append((cp, len(reading_ids), len(ids)))
            reading_ids.extend(ids)
        pinyin_records = [0] + [ps(s) for s in pinyin_syllables]

        # Word tables (sorted by UTF-8 key, longest measured in Unicode scalar count).
        def build_word_records(table: dict[str, tuple[str, str]], check_chinese: bool = False):
            records = []
            longest = 0
            for key in sorted(table, key=lambda k: k.encode("utf-8")):
                value, alternate = table[key]
                longest = max(longest, len(key))
                if len(key) > MAX_WORD_LENGTH:
                    sys.exit(f"{key}: a dictionary word has at most {MAX_WORD_LENGTH} letters")
                if check_chinese:
                    syllables = value.split()
                    if len(syllables) != len(key):
                        sys.exit(f"Chinese word table: {key} has {len(key)} characters but {len(syllables)} syllables")
                records.append((ps(key), ps(value), ps(alternate)))
            return records, longest

        ja_word_records, ja_word_longest = build_word_records(self.ja_words)
        ja_name_records, ja_name_longest = build_word_records(self.ja_names)
        ja_oku_records = []
        ja_oku_stem_longest = 0
        for (stem, okurigana) in sorted(
            self.ja_okurigana,
            key=lambda pair: (pair[0].encode("utf-8"), pair[1].encode("utf-8")),
        ):
            reading, alternate, verb_class = self.ja_okurigana[(stem, okurigana)]
            ja_oku_stem_longest = max(ja_oku_stem_longest, len(stem))
            ja_oku_records.append((ps(stem), ps(okurigana), ps(reading), ps(alternate), verb_class))
        ja_kanji_records = [
            (
                cp | (JA_KANJI_STANDALONE_BIT if standalone else 0),
                ps(reading),
                ps(alternate),
                ps(on_reading),
            )
            for cp, (reading, alternate, standalone, on_reading) in sorted(
                self.ja_kanji.items(), key=lambda item: item[0] & 0x7FFFFFFF
            )
        ]
        ja_variant_records = sorted(self.ja_variants.items())
        ja_counter_records, ja_counter_longest = build_word_records(self.ja_counters)
        chinese_records, chinese_longest = build_word_records(self.chinese_words, check_chinese=True)

        # Greek.
        greek_style_records = []
        greek_pair_records = []
        for style in self.greek["styles"]:
            letters = [
                style["letters"].get(chr(cp), self.greek["letters"].get(chr(cp), ""))
                for cp in range(0x03B1, 0x03CA)
            ]
            pairs = []
            for key, value in style["pairs"].items():
                initial, medial = (value, value) if isinstance(value, str) else value
                kind = "Plain" if isinstance(value, str) else "Initial"
                pairs.append((key, initial, medial, kind))
            for key, (edge, medial) in style.get("edge_pairs", {}).items():
                pairs.append((key, edge, medial, "Edge"))
            for key, initial in style.get("customary_initial", {}).items():
                pairs.append((key, initial, "", "Customary"))
            for key, (voiced, voiceless) in style["u_diphthongs"].items():
                pairs.append((key, voiced, voiceless, "Voicing"))
            pair_first = len(greek_pair_records)
            greek_style_records.append((
                *[ps(x) for x in letters],
                pair_first,
                len(pairs),
                ps(style.get("front_gamma", "")),
            ))
            greek_pair_records.extend(
                (ord(k[0]), ord(k[1]), ps(a), ps(b), GREEK_PAIR_KINDS.index(kind))
                for k, a, b, kind in pairs
            )

        # Alphabet rules: Cyrillic styles and languages, Armenian, German.
        alpha_records: list[tuple[int, int, int, int]] = []

        def alpha_range(table: dict) -> tuple[int, int]:
            begin = len(alpha_records)
            items = []
            for key, value in table.items():
                if key == "_doc":
                    continue
                initial, medial = (value, value) if isinstance(value, str) else value
                first = key[0]
                second = key[1] if len(key) > 1 else "\0"
                items.append((ord(first), ord(second), initial, medial))
            for first, second, initial, medial in sorted(items):
                alpha_records.append((first, second, ps(initial), ps(medial)))
            return begin, len(alpha_records) - begin

        cyr_style_records = []
        for style in self.cyrillic["styles"]:
            langs = style.get("languages", {})
            r_map = alpha_range(style["map"])
            r_uk = alpha_range(langs.get("uk", {}))
            r_be = alpha_range(langs.get("be", {}))
            r_sr = alpha_range(langs.get("sr", {}))
            cyr_style_records.append((*r_map, *r_uk, *r_be, *r_sr))
        clues = {ucd.lower(ucd.normalize("NFC", w)): "uk" for w in self.cyrillic.get("uk_words", []) if w}
        common_clues = set(clues)
        for language, words in self.cyrillic["language_words"].items():
            for word in words:
                key = ucd.lower(ucd.normalize("NFC", word))
                if key in clues:
                    sys.exit(f"cyrillic.json: repeated language clue {key!r}")
                clues[key] = language
        # A lexical hint for the national column need not change the ordinary spelling of a shared name.
        cyr_word_records = [(ps(w), ps(clues[w]), 0) if w in common_clues or clues[w] != "uk"
                            else (ps(w), 0, ps(clues[w])) for w in sorted(clues)]
        armenian_eastern = alpha_range({**self.armenian["letters"], **self.armenian["pairs"]})
        armenian_western = alpha_range(self.armenian["western"])
        latin_ranges = []
        for reading in (1, 2):
            rows = sorted((ord(letter), convention, spelling)
                          for (letter, convention), spelling in self.latin_alternates[reading].items())
            latin_ranges += [len(alpha_records), len(rows)]
            alpha_records += [(letter, convention, ps(spelling), ps(spelling)) for letter, convention, spelling in rows]
        convention_records = [
            (row["id"], S[row["script"]], row["reading"],
             (CONVENTION_KINDS.index(row["kind"]) + 1) | (0 if row["default"] else CONVENTION_OPT_IN),
             ps(row["name"]), ps(" ".join(row["languages"])), ps(row["summary"]))
            for row in self.conventions
        ]

        # Thai and Lao.
        vowel_names = THAI_VOWELS
        thai_vowels = self.thai["vowels"]
        vowel_records = [(ps(thai_vowels[v][0]), ps(thai_vowels[v][1])) for v in vowel_names]
        role_names = {
            "pre": "Pre", "above": "Above", "post": "Post", "tone": "Tone",
            "silencer": "Silencer", "repeat": "Repeat", "letter": "Letter",
        }

        def thai_block(table: dict, base: int, lao: bool) -> list[tuple[int, ...]]:
            records = []
            for cp in range(base, base + 128):
                ch = chr(cp)
                role, vowel, thai_eq, values = "None", "A", cp, ["", "", "", ""]
                if ch in table["consonants"]:
                    row = table["consonants"][ch]
                    if lao:
                        thai_eq, values = ord(row[0]), row[1:]
                    else:
                        values = row
                    role = "Cluster" if ch == "ຼ" else "Consonant"
                elif ch in table["marks"]:
                    mark = table["marks"][ch]
                    kind, detail = (mark, None) if isinstance(mark, str) else (mark[0], mark[1])
                    role = role_names[kind]
                    if detail in thai_vowels:
                        vowel = detail
                    elif detail is not None:
                        thai_eq = ord(detail)
                records.append((
                    THAI_ROLES.index(role),
                    vowel_names.index(vowel),
                    thai_eq,
                    ps(values[0]),
                    ps(values[2]),
                    ps(values[1]),
                    ps(values[3]),
                ))
            return records

        thai_records = thai_block(self.thai["thai"], 0x0E00, False)
        lao_records = thai_block(self.thai["lao"], 0x0E80, True)
        thai_word_table: dict[str, tuple[str, str]] = {}
        for key, value in (self.thai["words"] | self.thai["lao"]["words"]).items():
            readings = [value] if isinstance(value, str) else list(value)
            if not 1 <= len(readings) <= 3 or not all(
                    isinstance(v, str) and re.fullmatch("[a-z]+", v) for v in readings):
                sys.exit(f"thai.json: {key!r} needs one to three Latin readings")
            thai_word_table[key] = (" ".join(readings[:2]), readings[2] if len(readings) == 3 else "")
        for lang in (self.thai, self.thai["lao"]):
            for column, group in enumerate(("names", "phrases"), 2):
                for key, spelling in lang.get(group, {}).items():
                    if not isinstance(spelling, str) or not re.fullmatch("[a-z]+", spelling):
                        sys.exit(f"thai.json: {key!r} needs a Latin spelling in {group}")
                    value, alternate = thai_word_table.get(key, ("", ""))
                    fields = value.split(" ")
                    fields.extend([""] * (column - len(fields)))
                    thai_word_table[key] = (" ".join([*fields, spelling]), alternate)
        thai_word_records, thai_longest = build_word_records(thai_word_table)

        # Brahmic.
        brahmic_records: list[tuple[int, ...]] = []
        brahmic_block_records: list[tuple[int, ...]] = []
        brahmic_virama_cps: set[int] = set()
        merges: dict[tuple[int, int], str] = {}
        nukta_of: dict[int, str] = {}
        for _, first, last, _, _, _ in self.brahmic_blocks:
            for cp in range(first, last + 1):
                decomposed = ucd.normalize("NFD", chr(cp))
                if len(decomposed) == 2 and name(decomposed[1]).endswith("SIGN NUKTA"):
                    role, _, sound, _ = self.brahmic_info(cp)
                    if role == "Consonant":
                        nukta_of[ord(decomposed[0])] = sound
        for _, first, last, reading, sid, _ in self.brahmic_blocks:
            packed_meta = BRAHMIC_READINGS.index(reading) | (sid << 8)
            brahmic_block_records.append((first, last, len(brahmic_records), packed_meta))
            for cp in range(first, last + 1):
                role, inherent, sound, alt = self.brahmic_info(cp)
                if role == "Virama":
                    brahmic_virama_cps.add(cp)
                brahmic_records.append((
                    BRAHMIC_ROLES.index(role),
                    ord(inherent) if inherent else 0,
                    ps(sound),
                    ps(alt),
                    ps(nukta_of.get(cp, sound)),
                ))
                decomposed = ucd.normalize("NFD", chr(cp))
                if role in ("Sign", "PreSign") and len(decomposed) == 2:
                    merges[(ord(decomposed[0]), ord(decomposed[1]))] = sound
        for pair, sound in self.brahmic.get("merges", {}).items():
            if len(pair) != 2:
                sys.exit(f"brahmic.json: merge key {pair!r} must have two characters")
            merges[(ord(pair[0]), ord(pair[1]))] = sound
        merge_records = [(a, b, ps(s)) for (a, b), s in sorted(merges.items())]
        cluster_items = [
            (ord(key[0]), ord(key[2]), sound)
            for key, sound in self.brahmic["clusters"].items()
        ]
        cluster_records = [(a, b, ps(s)) for a, b, s in sorted(cluster_items)]

        # Abjads.
        abjad_records: list[tuple[int, ...]] = []
        abjad_block_records: list[tuple[int, ...]] = []
        for script, first, last in sorted(self.ABJAD_READER_BLOCKS, key=lambda item: item[1]):
            abjad_block_records.append((first, last, len(abjad_records)))
            for cp in range(first, last + 1):
                role, spelled, soft, geresh = self.abjad_info(script, cp)
                abjad_records.append((
                    ABJAD_ROLE_NAMES.index(role),
                    ps(spelled[0]),
                    ps(spelled[1]),
                    ps(spelled[2]),
                    ps(soft),
                    ps(geresh),
                ))
        arabic = self.abjad["arabic"]
        abjad_constant_record = (
            [ps(s) for s in arabic["article"]]
            + [ps(s) for s in arabic["long"]["waw"]]
            + [ps(s) for s in arabic["long"]["yeh"]]
            + [ps(s) for s in arabic["long"]["marbuta"]]
            + [ps(s) for s in self.abjad["hebrew"]["final_he"]]
        )
        abjad_word_table: dict[str, tuple[str, str]] = {}
        kept_endings: dict[str, tuple[str, str]] = {}
        word_letters = self.abjad["rules"]["sets"]["word_letters"]
        abjad_sources = set()
        exact_words = {ucd.normalize("NFC", row[0]) for _, row, flag in self.abjad_words if flag == "exact"}
        for label, row, flag in self.abjad_words:
            raw_word, formal, common = row
            if not all(re.fullmatch("[a-z]+", text) for text in (formal, common)):
                sys.exit(f"{label}: expected lowercase Latin spellings")
            nfc_word = ucd.normalize("NFC", raw_word)
            source = nfc_word + (ABJAD_REGIONAL_MARK if flag == "regional" else "")
            if source in abjad_sources:
                sys.exit(f"{label}: repeated original spelling {nfc_word!r}")
            abjad_sources.add(source)
            parts = [self.primary_text(ch) for ch in nfc_word]
            if any(p is None for p in parts):
                sys.exit(f"{label} {raw_word!r} contains handler-only character")
            key = "".join(parts)
            if not key:
                sys.exit(f"{label} {raw_word!r} primary-folds to empty string")
            if flag == "regional":
                key = (nfc_word if nfc_word in exact_words else key) + ABJAD_REGIONAL_MARK
            elif flag == "exact":
                if key == nfc_word:
                    sys.exit(f"{label} {raw_word!r} has no letters that fold")
                key = nfc_word
            old_formal, old_common = abjad_word_table.get(key, ("", ""))
            if (formal and old_formal and formal != old_formal) or (common and old_common and common != old_common):
                sys.exit(f"{label} {raw_word!r} conflicts with existing entry for {key!r}")
            abjad_word_table[key] = (old_formal or formal, old_common or common)
            if nfc_word[-1] in word_letters:
                kept_endings.setdefault("".join(parts[:-1]) + nfc_word[-1], abjad_word_table[key])
        # Retain the source ending for guarded lookups, including words with a folded initial.
        abjad_word_table = kept_endings | abjad_word_table
        abjad_word_records, abjad_word_longest = build_word_records(abjad_word_table)

        # Tibetan.
        tibetan_records = []
        for cp in range(0x0F00, 0x1000):
            role, sound = self.tibetan_info(cp)
            tibetan_records.append((TIBETAN_ROLES.index(role), ps(sound)))

        rule_directory, rule_records = self.rules.records(ps)

        # Assemble binary sections in data/FORMAT.md order.
        binary = Binary()
        binary.raw("POOL", bytes(pool.data))
        binary.u32("META", [(
            chinese_longest,
            ja_word_longest,
            ja_name_longest,
            ja_oku_stem_longest,
            thai_longest,
            *armenian_eastern,
            *armenian_western,
            *latin_ranges,
            self.profile_flags,
            ja_counter_longest,
            abjad_word_longest,
            self.rules.digest(),
        )], 17)
        binary.u32("BMP ", bmp, 1)
        binary.u32("ASTR", astral, 2)
        binary.u32("AHAN", han_astral, 2)
        binary.u32("DCMP", decomp_records, 2)
        binary.u32("KANA", kana_records, 9)
        binary.u32("HANG", hangul_records, 67)
        binary.u32("HSUR", surname_records, 3)
        binary.u32("HGIV", given_name_records, 3)
        binary.u16("HPYB", bmp_pinyin)
        binary.u32("HPYA", astral_pinyin, 2)
        binary.u32("HRDL", reading_offsets, 3)
        binary.u16("HRDI", reading_ids)
        binary.u32("PINY", pinyin_records, 1)
        binary.u32("JWRD", ja_word_records, 3)
        binary.u32("JNAM", ja_name_records, 3)
        binary.u32("JOKU", ja_oku_records, 5)
        binary.u32("JKAN", ja_kanji_records, 4)
        binary.u32("JVAR", ja_variant_records, 2)
        binary.u32("JCNT", ja_counter_records, 3)
        binary.u32("CWRD", chinese_records, 3)
        binary.u32("GRKS", greek_style_records, 28)
        binary.u32("GRKP", greek_pair_records, 5)
        binary.u32("TIBT", tibetan_records, 2)
        binary.u32("ABJB", abjad_block_records, 3)
        binary.u32("ABJC", abjad_records, 6)
        binary.u32("ABJK", [abjad_constant_record], 14)
        binary.u32("ABJW", abjad_word_records, 3)
        binary.u32("BRHB", brahmic_block_records, 4)
        binary.u32("BRHC", brahmic_records, 5)
        binary.u32("BRHM", merge_records, 3)
        binary.u32("BRHK", cluster_records, 3)
        binary.u32("THAI", thai_records, 7)
        binary.u32("LAOC", lao_records, 7)
        binary.u32("THWD", thai_word_records, 3)
        binary.u32("THVW", vowel_records, 2)
        binary.u32("ALPH", alpha_records, 4)
        binary.u32("CYRS", cyr_style_records, 8)
        binary.u32("CYRW", cyr_word_records, 3)
        add_normalization(binary, brahmic_virama_cps)
        binary.u32("CONV", convention_records, 7)
        binary.u32("RDIR", rule_directory, 2)
        binary.u32("RULE", rule_records, 2)
        return binary.render()


def add_normalization(binary: Binary, viramas: set[int]) -> None:
    """Emit UAX #15 NFC tables with shared pages of 128 quick checks."""
    # Code points NFC can change, or that can join what precedes them.
    joining = {chr(cp) for cp in range(0x11A8, 0x11C3)} | {
        ucd.decomposition_pair(chr(cp))[1]
        for cp in range(0x110000)
        if ucd.decomposition_pair(chr(cp)) and ucd.normalize("NFC", chr(cp)) == chr(cp)
    }
    checks = [0] * 0x110000
    for first, last in merge_ranges(UNSPACED_SCRIPT_RANGES):
        for cp in range(first, last + 1):
            checks[cp] = 1 << 9
    linkers = EXPLICIT_CEXT_LINKERS | viramas
    extensions = {0x0E33, 0x0EB3, 0x200C, 0x200D}
    extensions.update(range(0x1160, 0x1200))
    extensions.update(range(0xD7B0, 0xD800))
    extensions.update(range(0xFE00, 0xFE10))
    extensions.update(range(0xE0100, 0xE01F0))
    decompositions: list[tuple[int, int, int]] = []
    decomposed: list[int] = []
    compositions: list[tuple[int, int, int]] = []
    for cp in range(0x110000):
        if 0xD800 <= cp <= 0xDFFF:
            continue
        ch = chr(cp)
        nfd = ucd.normalize("NFD", ch)
        needs_check = ucd.normalize("NFC", ch) != ch or nfd[0] in joining
        cls = ucd.combining(ch)
        checks[cp] |= cls | (int(needs_check) << 8)
        if cls == 9 or cp in linkers:
            checks[cp] |= CEXT_LINKER << 10
        elif cp in extensions or ucd.category(ch) in ("Mn", "Mc"):
            checks[cp] |= CEXT_EXTEND << 10
        if HANGUL_SYLLABLES[0] <= cp <= HANGUL_SYLLABLES[1]:
            continue
        if nfd != ch:
            decompositions.append((cp, len(decomposed), len(nfd)))
            decomposed.extend(ord(c) for c in nfd)
        mapping = ucd.decomposition(ch)
        if mapping and not mapping.startswith("<"):
            parts = [int(x, 16) for x in mapping.split()]
            if len(parts) == 2 and ucd.normalize("NFC", ch) == ch:
                compositions.append((parts[0], parts[1], cp))
    compositions.sort()
    pages: dict[tuple[int, ...], int] = {}
    directory = []
    for start in range(0, len(checks), 128):
        page = tuple(checks[start:start + 128])
        directory.append(pages.setdefault(page, len(pages)))
    if len(pages) > 256:
        sys.exit("NFCI page number exceeds one byte")
    binary.raw("NFCI", bytes(directory))
    binary.u16("NFCQ", [value for page in pages for value in page])
    binary.u32("CDEC", decompositions, 3)
    binary.u32("CDCP", decomposed, 1)
    binary.u32("CCMP", compositions, 3)


def write_if_changed(path: pathlib.Path, data: bytes) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    if not path.exists() or path.read_bytes() != data:
        path.write_bytes(data)


def cyrillic_masks(rules: dict) -> str:
    """Character masks and a last-pair filter for the built-in suffix lists."""
    lines = ["static const uint64_t cyrillic_masks[] = {"]
    for kind, prefix in (("sets", "SET"), ("spellings", "SPELLING"), ("sequences", "SEQUENCE")):
        for name, keys in rules[kind].items():
            if kind == "sequences":
                if not name.endswith(("_endings", "_local")):
                    continue
                bits = {(ord(w[-2]) * 7 + ord(w[-1])) % 64 for w in keys}
            else:
                bits = {ord(c) - 0x430 for c in keys if 0x430 <= ord(c) < 0x470}
            mask = sum(1 << bit for bit in bits)
            lines.append(f"    [FOLD_{prefix}_CYRILLIC_{name.upper()}] = UINT64_C(0x{mask:016x}),")
    return "\n".join(lines + ["};", ""])


def default_selection(conventions: list[dict]) -> str:
    """The built-in tables have one immutable selection for calls without options."""
    words = [(1 << 64) - 1] * (MAX_CONVENTIONS // 64)
    styles = {}
    han_extra = {}
    for row in conventions:
        word, bit = divmod(row["id"], 64)
        if row["default"] and row["script"] == "Han" and row["reading"] >= 4:
            han_extra[row["reading"] - 4] = row["id"] + 1
        elif row["default"]:
            key = S[row["script"]], row["reading"], word
            styles[key] = styles.get(key, 0) | (1 << bit)
        else:
            words[word] &= ~(1 << bit)
    lines = ["#define FOLD_DEFAULT_SELECTION", "    {", "        .conventions.bits =", "            {"]
    lines.extend(f"                UINT64_C(0x{bits:016x})," for bits in words)
    lines.append("            },")
    for index, value in sorted(han_extra.items()):
        lines.append(f"        .han_extra[{index}] = {value},")
    for (script, reading, word), bits in sorted(styles.items()):
        lines.append(f"        .styles[{script}][{reading}].bits[{word}] = UINT64_C(0x{bits:016x}),")
    return "".join(line.ljust(119) + chr(92) + "\n" for line in lines) + "    }\n"


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("tables", type=pathlib.Path, help="tables directory (data/tables)")
    parser.add_argument(
        "--profile",
        choices=("full", "unlicense-core"),
        default="full",
        help="table profile to compile (default: full)",
    )
    parser.add_argument("--binary", type=pathlib.Path, help="output MZFT binary file")
    parser.add_argument("--c-array", type=pathlib.Path, help="output C array initializer body; its section "
                        "positions go to the same name ending in _view.inc")
    parser.add_argument("--rule-names", type=pathlib.Path, help="output C enumeration of the rule lists")
    args = parser.parse_args()
    if not (args.binary or args.c_array or args.rule_names):
        parser.error("name at least one output (--binary, --c-array or --rule-names)")
    generator = Generator(args.tables, profile=args.profile)
    if args.rule_names:
        names = generator.rules.c_names() + "\nenum {\n"
        columns = max(row["reading"] for row in generator.conventions
                      if row["script"] != "Han" or row["reading"] <= 3) + 1
        names += f"    FOLD_PRESENT_STYLES = {columns},\n"
        for row in generator.conventions:
            key = row["name"].upper().replace("-", "_")
            names += f"    FOLD_ID_{key} = {row['id']},\n"
        names += "};\n\n#ifdef FOLD_DEFINE_CYRILLIC_LANGUAGES\n"
        names += "static const struct {\n    char code[4];\n    uint32_t id;\n} languages[] = {\n"
        for code, number in generator.cyrillic_languages.items():
            names += f'    {{\n        .code = "{code}",\n        .id = {number},\n    }},\n'
        names += "};\n" + cyrillic_masks(generator.cyrillic["rules"]) + "#endif\n"
        georgian = generator.georgian["rules"]
        starts = set(georgian["spellings"]["russian"]) | set(georgian["pairs"]["russian"])
        mask = sum(1 << (ord(c) - 0x10D0) for c in starts if 0x10D0 <= ord(c) < 0x1110)
        names += f"\n#define FOLD_GEORGIAN_STARTS UINT64_C(0x{mask:016x})\n"
        names += "\n" + default_selection(generator.conventions)
        write_if_changed(args.rule_names, names.encode("ascii"))
    if not (args.binary or args.c_array):
        return
    data = generator.build()
    if args.binary:
        write_if_changed(args.binary, data)
    if args.c_array:
        write_if_changed(args.c_array, c_array_body(data).encode("ascii"))
        view = args.c_array.with_name(f"{args.c_array.stem}_view.inc")
        write_if_changed(view, c_view(data, generator.rules.names()).encode("ascii"))


if __name__ == "__main__":
    main()

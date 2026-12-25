#!/usr/bin/env python3
"""Show how a text is read and which table rows are behind it.

usage: tools/explain.py TEXT [--cli build/fold-cli]

First come the readings, each with its conventions and the letters every
character became. Then come the table rows whose key occurs in the text,
longest first, and the characters no row names, with the Unicode name
that decides their reading.
"""

import argparse
import json
import pathlib
import re
import subprocess
import sys
import unicodedata

ROOT = pathlib.Path(__file__).resolve().parent.parent
TABLES = ROOT / "data" / "tables"
UNIHAN = ROOT / "data" / "unihan" / "han_pinyin.tsv"
LONGEST_KEY = 16
HIRAGANA = "".join(map(chr, range(0x3041, 0x3097)))
JSON_STRING = r'"(?:[^"\\]|\\.)*"'
# A key of an object, or the first text of a word row such as ["قطر", "qatar", "ghatar"].
JSON_KEY = re.compile(rf"({JSON_STRING})\s*:|\[\s*({JSON_STRING})\s*,")


def pieces(*texts: str) -> set[str]:
    """Every part of the texts that a table could use as a key."""
    found = set()
    for text in texts:
        for form in {unicodedata.normalize(shape, cased) for shape in ("NFC", "NFD") for cased in (text, text.lower())}:
            found |= {form[i:j] for i in range(len(form)) for j in range(i + 1, min(len(form), i + LONGEST_KEY) + 1)}
    return {piece for piece in found if not piece.isascii()}


def applies(key: str, path: pathlib.Path, wanted: set[str]) -> bool:
    """A verb or adjective row holds the stem, and applies where kana follow it."""
    return key in wanted and (path.name != "okurigana.tsv" or any(key + kana in wanted for kana in HIRAGANA))


def line_keys(path: pathlib.Path, line: str) -> list[str]:
    if path.parent.name == "unihan":
        return [] if line.startswith("#") else list(line.split("\t")[-1])
    if path.suffix == ".tsv":
        return [] if line.startswith("#") else [line.split("\t", 1)[0]]
    return [json.loads(key or first) for key, first in JSON_KEY.findall(line)]


def table_rows(wanted: set[str]) -> list[tuple[str, pathlib.Path, int, str]]:
    """(key, file, line number, line) of each row whose key is wanted, longest key first."""
    rows = []
    for path in [*sorted([*TABLES.rglob("*.tsv"), *TABLES.rglob("*.json")]), UNIHAN]:
        for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
            rows += [(key, path, number, line.strip()) for key in line_keys(path, line)
                     if applies(key, path, wanted)]
    return sorted(rows, key=lambda row: (-len(row[0]), row[0]))


def main() -> None:
    parser = argparse.ArgumentParser(description="Show how a text is read and which table rows are behind it.")
    parser.add_argument("text")
    parser.add_argument("--cli", type=pathlib.Path, default=ROOT / "build" / "fold-cli")
    args = parser.parse_args()
    if not args.cli.exists():
        sys.exit(f"{args.cli} does not exist; run make first")

    def run(mode: str) -> str:
        return subprocess.run([args.cli, mode], input=args.text + "\n", capture_output=True, text=True,
                              check=True).stdout

    print(run("--explain"), end="")
    # Han words are looked up in simplified characters, which the primary fold holds.
    rows = table_rows(pieces(args.text, run("--primary").strip()))
    for key, path, number, line in rows:
        shown = line if len(line) <= 100 else f"{key} ..."
        print(f"{path.relative_to(ROOT)}:{number}: {shown}")
    named = "".join(key for key, *_ in rows)
    for ch in dict.fromkeys(unicodedata.normalize("NFC", args.text)):
        if ord(ch) > 0x7F and ch not in named and ch.lower() not in named:
            print(f"U+{ord(ch):04X} {ch} {unicodedata.name(ch, 'has no name')}")


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""Search names and titles across writing systems with SQLite FTS5 and libfold.

usage: search.py QUERY...          search the names in names.tsv
       search.py --file FILE ...   search a file of your own: a title on each line, then its supplied spellings after tabs

Copy Fold and Index into your own program. Needs build/libfold.so (run make) and an SQLite with FTS5.
"""

from __future__ import annotations

import argparse
import ctypes
import itertools
import os
import pathlib
import re
import sqlite3
import unicodedata
from typing import Iterable, NamedTuple

HERE = pathlib.Path(__file__).resolve().parent
LIBRARY = pathlib.Path(os.environ.get("FOLD_LIBRARY", HERE.parent.parent / "build" / "libfold.so"))

# One usual keyboard spelling for each language. The index holds every default reading, so this short list only decides
# how typed text in another script is spelled, and which spellings name a whole title.
USUAL = """latin-german latin-nordic latin-hungarian latin-serbo-croatian greek-customary cyrillic-common cyrillic-russian
cyrillic-ukrainian cyrillic-belarusian cyrillic-bulgarian cyrillic-macedonian cyrillic-serbian cyrillic-kazakh
cyrillic-uzbek cyrillic-tajik cyrillic-mongolian armenian-eastern armenian-western hebrew-common arabic-common
syriac-letters thaana-short indic-common thai-common lao-names tibetan-spoken japanese-hepburn chinese-pinyin
korean-names""".split()

FOLD, READING, CHARACTER, JOINED, SILENT, BREAK = 1 << 2, 1 << 3, 1 << 1, 1 << 4, 1 << 5, 1 << 7
INDEX_KINDS = CHARACTER | FOLD | READING | JOINED
LAST = "\U0010ffff"
LAYOUT = 1  # Raise it when this file changes what the index holds.


class ConventionSet(ctypes.Structure):
    _fields_ = [("bits", ctypes.c_uint64 * 4)]


class Token(ctypes.Structure):
    _fields_ = [(name, ctypes.c_uint32) for name in (
        "text", "text_len", "begin", "end", "byte_begin", "byte_end", "from_", "to", "kind", "conventions", "styles")]


class TokenList(ctypes.Structure):
    _fields_ = [("text", ctypes.c_void_p), ("text_len", ctypes.c_size_t), ("text_cap", ctypes.c_size_t),
                ("items", ctypes.POINTER(Token)), ("count", ctypes.c_size_t), ("capacity", ctypes.c_size_t),
                ("conventions", ctypes.POINTER(ConventionSet)), ("convention_count", ctypes.c_size_t),
                ("convention_cap", ctypes.c_size_t), ("styles", ctypes.c_void_p), ("style_count", ctypes.c_size_t),
                ("style_cap", ctypes.c_size_t), ("last", ctypes.c_uint32), ("complete", ctypes.c_bool),
                ("ends_in_break", ctypes.c_bool)]


class Word(NamedTuple):
    text: str
    starts: bool  # A written space or punctuation stands before it.
    character: bool  # One character of a script without spaces, which is never joined to its neighbour.


class Spelled(NamedTuple):
    tokens: list[tuple[str, bool]]  # Each index word, and whether it is in the primary fold.
    whole: list[str]  # Spellings of the whole text in one word.
    paths: list[list[Word]]  # The text word by word: the primary fold, then one usual spelling for each language.
    complete: bool


class Fold:
    """The calls of libfold that search needs."""

    def __init__(self, library: pathlib.Path = LIBRARY) -> None:
        self.lib = ctypes.CDLL(str(library))
        self.lib.fold_cache_signature.restype = ctypes.c_uint64
        self.lib.fold_cache_signature.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
        self.lib.fold_tokens.restype = ctypes.c_uint32
        self.lib.fold_tokens.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t,
                                         ctypes.c_uint32, ctypes.c_void_p, ctypes.POINTER(TokenList)]
        self.lib.fold_tokens_free.restype = None
        self.lib.fold_tokens_free.argtypes = [ctypes.c_void_p, ctypes.POINTER(TokenList)]
        self.lib.fold_conventions_find.restype = ctypes.c_uint32
        self.lib.fold_conventions_find.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t,
                                                   ctypes.POINTER(ConventionSet)]
        self.usual = [self.convention(name) for name in USUAL]

    def convention(self, name: str) -> int:
        found = ConventionSet()
        if self.lib.fold_conventions_find(None, name.encode(), len(name), ctypes.byref(found)) != 0:
            raise ValueError(f"libfold has no convention called {name}")
        return bits(found)

    def signature(self) -> str:
        return f"{self.lib.fold_cache_signature(None, None):016x}.{LAYOUT}"

    def spell(self, text: str) -> Spelled:
        data = text.encode("utf-8", "replace")
        found = TokenList()
        status = self.lib.fold_tokens(None, None, data, len(data), INDEX_KINDS | SILENT, None, ctypes.byref(found))
        if status != 0:
            raise RuntimeError(f"fold_tokens failed ({status})")
        try:
            return self.read(found)
        finally:
            self.lib.fold_tokens_free(None, ctypes.byref(found))

    def read(self, found: TokenList) -> Spelled:
        letters = ctypes.string_at(found.text, found.text_len) if found.text_len else b""
        sets = [0] + [bits(found.conventions[i]) for i in range(found.convention_count)]
        tokens, whole, starting = [], [], {}
        for token in found.items[:found.count]:
            word = clean(letters[token.text:token.text + token.text_len].decode("utf-8"))
            kind = token.kind
            if word:
                tokens.append((word, kind & (FOLD | JOINED) == FOLD))
                if token.from_ == 0 and token.to == found.last and kind & (FOLD | READING):
                    whole.append(word)
            if not kind & JOINED:
                starting.setdefault(token.from_, []).append((token.to, kind, sets[token.conventions], word))
        paths: list[list[Word]] = []
        for usual in [0] + self.usual:
            if usual == 0 or any(usual & used for used in sets):
                path = walk(starting, found.last, usual)
                if path and path not in paths:
                    paths.append(path)
        return Spelled(tokens, whole, paths, found.complete)


def bits(found: ConventionSet) -> int:
    return sum(part << 64 * i for i, part in enumerate(found.bits))


def clean(word: str) -> str:
    """Drop ASCII punctuation, as the ascii tokenizer would: Wylie writes an apostrophe inside a word."""
    return re.sub(r"[\x00-/:-@\[-`{-\x7f]", "", word)


def walk(starting: dict, last: int, usual: int) -> list[Word]:
    """The words of a text in one spelling: the usual one where there is one, and the primary fold elsewhere."""
    place, starts, path = 0, False, []
    while place < last:
        choices = starting[place]
        choice = next((c for c in choices if c[1] & READING and c[2] & usual), None)
        choice = choice or next((c for c in choices if c[1] & FOLD), choices[0])
        place, kind, _, word = choice
        starts = starts or bool(kind & BREAK)
        if word:
            path.append(Word(word, starts and bool(path), bool(kind & CHARACTER)))
            starts = False
    return path


def written(text: str) -> str:
    """A title as written, without the difference between capitals and small letters."""
    return re.sub(r"[\s\ufeff]+", " ", unicodedata.normalize("NFC", text).lower()).strip(" ")


def joined(path: list[Word]) -> str:
    return "".join(word.text for word in path)


def neighbours(path: list[Word]) -> list[str]:
    """Each two words with a written break between them, without the break: darkside for The Dark Side."""
    parts: list[str] = []
    for word in path:
        if word.starts or not parts:
            parts.append("")
        parts[-1] += word.text
    return [a + b for a, b in itertools.pairwise(parts)]


def groupings(path: list[Word]) -> list[list[str]]:
    """The typed words with and without the breaks between them. Past five words, one break or all of them go."""
    gaps = [i for i in range(1, len(path)) if not (path[i - 1].character or path[i].character)]
    if len(gaps) < 5:
        closed = [set(some) for n in range(len(gaps) + 1) for some in itertools.combinations(gaps, n)]
    else:
        closed = [set()] + [{gap} for gap in gaps] + [set(gaps)]
    found = []
    for close in closed:
        words: list[str] = []
        for i, word in enumerate(path):
            if i in close:
                words[-1] += word.text
            else:
                words.append(word.text)
        found.append(words)
    return found


def expression(paths: list[list[Word]], unfinished: bool) -> str:
    """An FTS5 query that takes the typed words in any order. The last can be unfinished."""
    either = []
    for path in paths:
        for words in groupings(path):
            both = " AND ".join(f'"{word}"' for word in words)
            either.append(f"({both}{' *' if unfinished else ''})")
    return " OR ".join(dict.fromkeys(either))


class Hit(NamedTuple):
    id: int
    title: str
    how: str  # title or spelling for a whole title, words or unfinished for a part of one.


class Found(NamedTuple):
    hits: list[Hit]
    unchecked: int  # Records outside hits with more spellings than the index holds. One of them could match too.


# keys.level, best first. The first compares titles as written, and the others compare spellings without spaces.
WRITTEN, PRIMARY, SPELLED, SUPPLIED = range(4)

SCHEMA = """
CREATE TABLE about (signature TEXT);
CREATE TABLE names (id INTEGER PRIMARY KEY, title TEXT, supplied TEXT, size INTEGER, complete INTEGER);
CREATE TABLE keys (key TEXT, level INTEGER, id INTEGER, PRIMARY KEY (key, level, id)) WITHOUT ROWID;
CREATE INDEX keys_id ON keys (id);
CREATE INDEX names_incomplete ON names (id) WHERE NOT complete;
CREATE VIRTUAL TABLE words USING fts5(title, readings, joins, supplied, tokenize='ascii', detail='column', prefix='1 2 3');
"""

# Whole titles first, then whole words in the primary fold, then whole words in any spelling, then unfinished words.
WHOLE = """SELECT id, title, min(level) AS best FROM keys JOIN names USING (id)
WHERE (key = ? AND level = 0) OR (key IN ({keys}) AND level > 0) GROUP BY id ORDER BY best, size, id LIMIT ?"""
BEGINS = """SELECT DISTINCT id, title FROM keys JOIN names USING (id)
WHERE level > 0 AND ({ranges}) ORDER BY size, id LIMIT ?"""
WORDS = """SELECT names.id, names.title FROM words JOIN names ON names.id = words.rowid
WHERE words MATCH ? ORDER BY names.size, names.id LIMIT ?"""


class Index:
    def __init__(self, database: str = ":memory:", fold: Fold | None = None) -> None:
        self.fold = fold or Fold()
        self.db = sqlite3.connect(database)
        if not self.db.execute("SELECT 1 FROM sqlite_master WHERE name = 'about'").fetchone():
            self.db.executescript(SCHEMA)
            with self.db:
                self.db.execute("INSERT INTO about VALUES (?)", (self.fold.signature(),))
        elif self.db.execute("SELECT signature FROM about").fetchone()[0] != self.fold.signature():
            self.db.close()
            raise ValueError("another libfold made this index: build it again from the titles")

    def add(self, records: Iterable[tuple[int, str, list[str]]]) -> None:
        """Add or replace records: an id, a title and the other spellings you have for it."""
        with self.db:
            for id_, title, supplied in records:
                self.delete(id_)
                self.insert(id_, title, supplied)

    def remove(self, id_: int) -> None:
        with self.db:
            self.delete(id_)

    def delete(self, id_: int) -> None:
        self.db.execute("DELETE FROM names WHERE id = ?", (id_,))
        self.db.execute("DELETE FROM keys WHERE id = ?", (id_,))
        self.db.execute("DELETE FROM words WHERE rowid = ?", (id_,))

    def insert(self, id_: int, title: str, supplied: list[str]) -> None:
        own = self.fold.spell(title)
        others = [self.fold.spell(text) for text in supplied]
        keys = {(written(title), WRITTEN)}
        keys |= {(joined(path), SPELLED if i else PRIMARY) for i, path in enumerate(own.paths)}
        keys |= {(word, SPELLED) for word in own.whole}
        keys |= {(key, SUPPLIED) for other in others for key in [*map(joined, other.paths), *other.whole]}
        columns = [
            [word for word, primary in own.tokens if primary],
            [word for word, primary in own.tokens if not primary],
            [pair for path in own.paths for pair in neighbours(path)],
            [word for other in others
             for word in [token for token, _ in other.tokens] + [pair for path in other.paths for pair in neighbours(path)]],
        ]
        size = len(joined(own.paths[0])) if own.paths else len(title)
        complete = own.complete and all(other.complete for other in others)
        self.db.execute("INSERT INTO names VALUES (?, ?, ?, ?, ?)", (id_, title, "\t".join(supplied), size, complete))
        self.db.executemany("INSERT INTO keys VALUES (?, ?, ?)", [(key, level, id_) for key, level in keys if key])
        self.db.execute("INSERT INTO words (rowid, title, readings, joins, supplied) VALUES (?, ?, ?, ?, ?)",
                        (id_, *(" ".join(dict.fromkeys(column)) for column in columns)))

    def search(self, text: str, limit: int = 20) -> Found:
        typed = self.fold.spell(text)
        keys = [joined(path) for path in typed.paths]
        hits: dict[int, Hit] = {}

        def take(how: str, sql: str, *values: object) -> None:
            if len(hits) < limit:
                for id_, title, *level in self.db.execute(sql, (*values, limit + len(hits))):
                    if len(hits) < limit:
                        hits.setdefault(id_, Hit(id_, title, "title" if level == [WRITTEN] else how))

        take("spelling", WHOLE.format(keys=",".join("?" * len(keys))), written(text), *keys)
        # The primary fold is closest to what was typed, so its matches come before those of the other spellings.
        for count in range(1, len(keys) + 1)[::max(1, len(keys) - 1)]:
            paths = typed.paths[:count]
            if count == 1:
                take("words", WORDS, "{title joins} : (" + expression(paths, False) + ")")
            take("words", WORDS, expression(paths, False))
            ranges = " OR ".join(["key BETWEEN ? AND ?"] * count)
            take("unfinished", BEGINS.format(ranges=ranges), *(end for key in keys[:count] for end in (key, key + LAST)))
            take("unfinished", WORDS, expression(paths, True))
        incomplete = [id_ for id_, in self.db.execute("SELECT id FROM names WHERE NOT complete")]
        return Found(list(hits.values()), sum(id_ not in hits for id_ in incomplete))


def read_records(path: pathlib.Path) -> list[tuple[int, str, list[str]]]:
    rows = [line.split("\t") for line in path.read_text("utf-8").split("\n") if line and not line.startswith("#")]
    return [(i, row[0], [text for text in row[1:] if text]) for i, row in enumerate(rows, start=1)]


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("query", nargs="+")
    parser.add_argument("--file", type=pathlib.Path, default=HERE / "names.tsv")
    args = parser.parse_args()
    index = Index()
    index.add(read_records(args.file))
    for query in args.query:
        found = index.search(query)
        print(f"{query}: {len(found.hits)} found" + (f", {found.unchecked} unchecked" if found.unchecked else ""))
        for hit in found.hits:
            print(f"  {hit.how:10} {hit.title}")


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""The search recipe in examples/search: what SQLite finds, and that the browser finds the same."""

from __future__ import annotations

import json
import os
import pathlib
import random
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "examples" / "search"))

import search  # noqa: E402
from test_fold_fts5_sqlite import has_sqlite_fts5  # noqa: E402

NODE = os.environ.get("NODE") or shutil.which("node")
WASM = ROOT / "build" / "fold_search.wasm"


def setUpModule() -> None:
    if not (search.LIBRARY.exists() and WASM.exists()):
        subprocess.run(["make", "--no-print-directory", "search-example"], cwd=ROOT, check=True)


def in_browser(records: list, queries: list[str], removed: list[int] = [], limit: int = 20, **more: object) -> dict:
    sent = {"wasm": str(WASM), "records": records, "queries": queries, "removed": removed, "limit": limit, **more}
    ran = subprocess.run([NODE, str(ROOT / "tests" / "search_example.mjs")], input=json.dumps(sent), text=True,
                         capture_output=True, check=True)
    return json.loads(ran.stdout)


@unittest.skipUnless(has_sqlite_fts5(), "sqlite3 built without FTS5")
class SearchExampleTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.index = search.Index()
        cls.index.add(search.read_records(search.HERE / "names.tsv"))

    @classmethod
    def tearDownClass(cls) -> None:
        cls.index.db.close()

    def open(self, path: str = ":memory:") -> search.Index:
        index = search.Index(path)
        self.addCleanup(index.db.close)
        return index

    def found(self, query: str) -> list[tuple[str, str]]:
        return [(hit.title, hit.how) for hit in self.index.search(query).hits]

    def titles(self, query: str) -> list[str]:
        return [title for title, _ in self.found(query)]

    def test_whole_titles_come_first(self) -> None:
        self.assertEqual(self.found("Müller"), [("Müller", "title"), ("Mueller", "spelling")])
        self.assertEqual(self.found("miller"), [("Miller", "title"), ("Müller", "spelling")])
        self.assertEqual(self.found("björk"), [("Björk", "title"), ("Björk Guðmundsdóttir", "words")])
        self.assertEqual(self.found("tokyo"), [
            ("Tokyo", "title"), ("東京", "spelling"), ("Tokyo Story", "words"), ("東京物語", "words")])
        self.assertEqual(self.found("!!!"), [("!!!", "title")])

    def test_typed_words_are_also_joined(self) -> None:
        self.assertEqual(self.found("dark side"), [("Darkside", "spelling"), ("The Dark Side of the Moon", "words")])
        self.assertEqual(self.found("saka moto"), [("坂本龍一", "words")])
        self.assertEqual(self.found("chiang mai"), [("เชียงใหม่", "spelling")])

    def test_title_words_are_also_joined(self) -> None:
        self.assertEqual(self.found("darkside"), [("Darkside", "title"), ("The Dark Side of the Moon", "words")])
        self.assertEqual(self.found("acdc"), [("AC/DC", "spelling")])
        self.assertEqual(self.found("gunsnroses"), [("Guns N’ Roses", "spelling")])

    def test_one_usual_spelling_crosses_scripts(self) -> None:
        self.assertEqual(self.found("東京")[:2], [("東京", "title"), ("Tokyo", "spelling")])
        self.assertIn("Dmitri Shostakovich", self.titles("Шостакович"))
        self.assertEqual(self.titles("ryuichi sakamoto"), ["坂本龍一"])

    def test_supplied_spellings_are_a_field(self) -> None:
        self.assertEqual(self.found("Cologne"), [("Köln", "spelling")])
        self.assertEqual(self.found("jay"), [("周杰倫", "words")])
        self.assertEqual(self.found("umm kul"), [("أم كلثوم", "unfinished")])
        rows = self.index.db.execute("SELECT rowid FROM words WHERE words MATCH 'supplied : cologne'").fetchall()
        self.assertEqual(len(rows), 1)

    def test_a_part_is_never_called_a_whole(self) -> None:
        self.assertEqual(self.found("shostakov"), [
            ("Dmitri Shostakovich", "unfinished"), ("Дмитрий Шостакович", "unfinished")])
        self.assertEqual(self.found("moon side dar"), [("The Dark Side of the Moon", "unfinished")])

    def test_known_misses(self) -> None:
        """What the recipe can't do. A change here changes the list in examples/search/README.md."""
        self.assertEqual(self.titles("Chostakovitch"), [])
        self.assertEqual(self.titles("ショスタコーヴィチ"), [])
        self.assertEqual(self.titles("sakamto"), [])
        self.assertEqual(self.titles("sideofthemoon"), [])
        self.assertEqual(self.titles("Copenhagen"), [])
        self.assertEqual(self.titles("New York City"), [])

    def test_typed_text_is_never_a_query_language(self) -> None:
        for text in ("", " ", '"', "a OR b", "NEAR(a b)", "title:x", "dark*", "' OR 1=1 --", "\0", "ʔ", "-", "a" * 5000,
                     "one two three four five six seven eight nine ten " * 4, "東京都" * 60):
            self.index.search(text)

    def test_replace_remove_and_reopen(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            path = os.path.join(directory, "index.db")
            index = self.open(path)
            index.add([(1, "Köln", ["Cologne"]), (2, "Łódź", [])])
            index.add([(1, "København", [])])
            self.assertEqual(index.search("koln").hits + index.search("cologne").hits, [])
            index.db.close()
            index = self.open(path)
            self.assertEqual([hit.id for hit in index.search("kobenhavn").hits], [1])
            index.remove(1)
            index.db.close()
            index = self.open(path)
            self.assertEqual(index.search("kobenhavn").hits, [])
            with index.db:
                index.db.execute("UPDATE about SET signature = 'other'")
            index.db.close()
            with self.assertRaises(ValueError):
                search.Index(path)

    def test_shorter_whole_titles_come_first(self) -> None:
        records = [(1, "Long Title", ["Zeta"]), (2, "Li", ["Zeta"])]
        index = self.open()
        index.add(records)
        self.assertEqual([hit.id for hit in index.search("zeta").hits], [2, 1])

    @unittest.skipUnless(NODE, "node not found")
    def test_browser_keeps_its_index_whole(self) -> None:
        """A replacement that fails changes nothing, and nothing stays behind for records that are gone."""
        browser = in_browser([(1, "Boston", ["Hub"])], ["boston", "hub"], failing=[1, "Chicago", []])
        self.assertEqual([[hit[0] for hit in hits] for hits, _ in browser["found"]], [[1], [1]])
        self.assertEqual(in_browser([(1, "Boston", ["Hub"])], [], [1])["entries"], 0)

    @unittest.skipUnless(NODE, "node not found")
    def test_lines_end_alike(self) -> None:
        text = "# Title\r\nAlpha\r\n\r\nBeta\tB\rGamma\u2028Delta\n"
        with tempfile.TemporaryDirectory() as directory:
            path = pathlib.Path(directory, "names.tsv")
            path.write_bytes(text.encode())
            records = search.read_records(path)
        self.assertEqual(records, [(1, "Alpha", []), (2, "Beta", ["B"]), (3, "Gamma\u2028Delta", [])])
        self.assertEqual([tuple(record) for record in in_browser([], [], text=text)["read"]], records)

    def test_reopen_an_empty_index(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            path = os.path.join(directory, "index.db")
            self.open(path).db.close()
            index = self.open(path)
            self.assertEqual(index.search("koln").hits, [])
            index.db.close()

    def test_unlisted_spellings_are_reported(self) -> None:
        index = self.open()
        long = "쉬" * 8
        self.assertFalse(index.fold.spell(long).complete)
        index.add([(1, long, []), (2, "Tokyo", [])])
        self.assertEqual(index.search("tokyo").unchecked, 1)

    @unittest.skipUnless(NODE, "node not found")
    def test_browser_finds_the_same(self) -> None:
        cases = (ROOT / "tests" / "fold_cases.tsv").read_text("utf-8").splitlines()
        texts = list(dict.fromkeys(line.split("\t")[0] for line in cases if line and not line.startswith("#")))
        pick = random.Random(1)
        texts = pick.sample(texts, 1500)
        records = search.read_records(search.HERE / "names.tsv")
        records += [(900, "ab", []), (901, "a b", [])]
        records += [(1000 + i, text, [pick.choice(texts)] if i % 5 == 0 else []) for i, text in enumerate(texts)]
        queries = [title for _, title, _ in records]
        for title in texts:
            cut = pick.randrange(len(title) + 1)
            queries += [title[:cut], title[:cut] + " " + title[cut:], title.replace(" ", "", 1)]
        queries += ["", "!!!", "dark side of the moon and then some more", "\0", "O'Conn"]
        queries += [f"{space}a{space}b{space}" for space in "\t\x1c\x1f\x85\xa0\u2028\u3000\ufeff"]
        removed = [1005, 1010]
        index = self.open()
        index.add(records)
        for id_ in removed:
            index.remove(id_)
        browser = in_browser(records, queries, removed, 10)
        self.assertEqual(browser["usual"], search.USUAL)
        for query, (hits, unchecked) in zip(queries, browser["found"], strict=True):
            here = index.search(query, 10)
            self.assertEqual([tuple(hit) for hit in hits], here.hits, query)
            self.assertEqual(unchecked, here.unchecked, query)


if __name__ == "__main__":
    unittest.main()

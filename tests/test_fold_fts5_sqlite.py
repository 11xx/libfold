#!/usr/bin/env python3
"""End-to-end SQLite 3 FTS5 integration tests for libfold pretokenization."""

from __future__ import annotations

import pathlib
import sqlite3
import subprocess
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent
CLI = ROOT / "build" / "fold-cli"


def has_sqlite_fts5() -> bool:
    conn = sqlite3.connect(":memory:")
    try:
        conn.execute("CREATE VIRTUAL TABLE t USING fts5(x, tokenize='ascii')")
        return True
    except sqlite3.OperationalError:
        return False
    finally:
        conn.close()


def ensure_cli() -> pathlib.Path:
    if not CLI.exists():
        subprocess.run(["make", "--no-print-directory", "build/fold-cli"], cwd=ROOT, check=True)
    return CLI


def search_tokens(text: str, flag: str = "--tokens") -> str:
    cli = ensure_cli()
    out = subprocess.check_output([str(cli), flag], input=text + "\n", text=True)
    return out.rstrip("\n")


@unittest.skipUnless(has_sqlite_fts5(), "sqlite3 built without FTS5")
class SqliteFts5IntegrationTests(unittest.TestCase):
    def test_sound_key_prefix_survives_tokenization(self) -> None:
        self.conn.execute("""CREATE VIRTUAL TABLE names USING fts5(words, tokenize = "ascii tokenchars '~'")""")
        words = subprocess.check_output([str(ensure_cli()), "--tokens", "--sound"], input="Schmidt\n", text=True)
        self.conn.executemany("INSERT INTO names VALUES (?)", [(words,), ("smt",)])
        rows = self.conn.execute("SELECT rowid FROM names WHERE names MATCH ?", ('"~SMT"',)).fetchall()
        self.assertEqual(rows, [(1,)])

    def setUp(self) -> None:
        self.conn = sqlite3.connect(":memory:")
        self.conn.execute(
            "CREATE VIRTUAL TABLE docs USING fts5(doc_id UNINDEXED, tokens, tokenize='ascii')"
        )
        self.docs = {
            "tokyo_station": "東京駅前",
            "erhua": "一下儿",
            "daughter": "女儿",
            "thai_phone": "โทรศัพท์",
            "thai_trump": "ทรัมป์",
            "javanese": "ꦗꦮ",
            "balinese": "ᬩᬮᬶ",
            "tai_viet": "ꪹꪫꪸꪒ",
            "khmer_latin": "ក្រa",
            "ivs_han": "漢\U000e0100字",
            "long_cluster": "க" + "\u0bcd\u0b95" * 12,
            "portuguese": "São Paulo",
            "djokovic": "Novak Đoković",
            "danang": "Đà Nẵng",
            "arabic_name": "محمد رضا",
            "ukrainian": "Океан Ельзи",
            "cree": "ᓀᐦᐃᔭᐍᐏᐣ",
            "jeju": "ᄒᆞᆫ",
        }
        for doc_id, text in self.docs.items():
            self.conn.execute(
                "INSERT INTO docs(doc_id, tokens) VALUES (?, ?)",
                (doc_id, search_tokens(text)),
            )

    def tearDown(self) -> None:
        self.conn.close()

    def query(self, expr: str) -> set[str]:
        rows = self.conn.execute(
            "SELECT doc_id FROM docs WHERE docs MATCH ?", (expr,)
        ).fetchall()
        return {row[0] for row in rows}

    def test_cjk_and_erhua_retrieval(self) -> None:
        self.assertIn("tokyo_station", self.query("toukyouekimae"))
        self.assertIn("tokyo_station", self.query("ekimae"))
        self.assertIn("tokyo_station", self.query("駅"))
        self.assertIn("erhua", self.query("xiar"))
        self.assertIn("erhua", self.query("yixiar"))
        self.assertIn("erhua", self.query("yixiaer"))
        self.assertNotIn("erhua", self.query("r"))
        self.assertIn("daughter", self.query("nuer"))
        self.assertNotIn("daughter", self.query("nur"))

    def test_thai_and_se_asian_unspaced_retrieval(self) -> None:
        self.assertIn("thai_phone", self.query("thorasap"))
        self.assertIn("thai_phone", self.query("โ"))
        self.assertIn("thai_trump", self.query("thram"))
        self.assertIn("thai_trump", self.query("tram"))
        self.assertIn("javanese", self.query("jawa"))
        self.assertIn("javanese", self.query("ꦗ"))
        self.assertIn("balinese", self.query("bali"))
        self.assertIn("tai_viet", self.query("viad"))

    def test_fts_cluster_safety_fixes(self) -> None:
        khmer_toks = search_tokens(self.docs["khmer_latin"]).split()
        self.assertIn("ក្រ", khmer_toks)
        self.assertIn("a", khmer_toks)
        self.assertNotIn("ក្រa", khmer_toks)

        ivs_toks = search_tokens(self.docs["ivs_han"]).split()
        self.assertIn("漢\U000e0100", ivs_toks)
        self.assertIn("han", ivs_toks)
        self.assertIn("zi", ivs_toks)
        self.assertNotIn("\U000e0100", ivs_toks)

        long_toks = search_tokens(self.docs["long_cluster"]).split()
        self.assertIn(self.docs["long_cluster"], long_toks)

    def test_portuguese_latin_arabic_ukrainian_cree_jeju(self) -> None:
        surf = search_tokens(self.docs["portuguese"], "--tokens-surface").split()
        self.assertIn("São", surf)
        self.assertIn("portuguese", self.query("sao paulo"))

        self.assertIn("djokovic", self.query("djokovic"))
        self.assertIn("djokovic", self.query("dokovic"))
        self.assertIn("danang", self.query("da nang"))
        self.assertNotIn("danang", self.query("dja"))

        self.assertIn("arabic_name", self.query("muhammad rida"))
        self.assertIn("arabic_name", self.query("mohammad reza"))
        self.assertIn("ukrainian", self.query("okean elzy"))
        self.assertIn("cree", self.query("nehiyawewin"))
        self.assertIn("jeju", self.query("hon"))
        self.assertIn("jeju", self.query("han"))


if __name__ == "__main__":
    unittest.main()

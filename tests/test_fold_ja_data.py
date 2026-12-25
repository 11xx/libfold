#!/usr/bin/env python3
"""Unit tests for tools/fold-ja-data.py and shipped data/tables/ja/*.tsv."""

from __future__ import annotations

import gzip
import importlib.util
import pathlib
import sys
import tempfile
import unicodedata
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent
TOOL_PATH = ROOT / "tools" / "fold-ja-data.py"

_spec = importlib.util.spec_from_file_location("fold_ja_data", TOOL_PATH)
fold_ja_data = importlib.util.module_from_spec(_spec)
sys.modules["fold_ja_data"] = fold_ja_data
_spec.loader.exec_module(fold_ja_data)


def write_ja_dir(
    root: pathlib.Path,
    *,
    kanji: str = "",
    okurigana: str = "",
    words: str = "",
    names: str = "",
) -> pathlib.Path:
    root.mkdir(parents=True, exist_ok=True)
    (root / "kanji.tsv").write_text(kanji, encoding="utf-8")
    (root / "okurigana.tsv").write_text(okurigana, encoding="utf-8")
    (root / "words.tsv").write_text(words, encoding="utf-8")
    (root / "names.tsv").write_text(names, encoding="utf-8")
    return root


def write_gz_xml(path: pathlib.Path, body: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with gzip.open(path, "wt", encoding="utf-8") as f:
        f.write(body)


class FoldJaDataTests(unittest.TestCase):
    def test_valid_tables_offline(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            ja_dir = write_ja_dir(
                pathlib.Path(tmp),
                kanji="花\tはな\t\t1\n空\tそら\tくう\t1\n買\tばい\t\t\n",
                okurigana="買\tっ\tかっ\n空\tかない\tあかない\n",
                words="東京\tとうきょう\n日本\tにほん\tにっぽん\n",
                names="宇多田ヒカル\tうただひかる\n坂本龍一\tさかもとりゅういち\n",
            )
            findings, stats, _ = fold_ja_data.check_tables(ja_dir, offline=True)
            self.assertEqual(findings, [])
            self.assertEqual(stats["kanji"], 3)
            self.assertEqual(stats["standalone"], 2)
            self.assertEqual(stats["okurigana"], 2)
            self.assertEqual(stats["words"], 2)
            self.assertEqual(stats["names"], 2)
            rc = fold_ja_data.main(["check", "--ja-dir", str(ja_dir), "--offline"])
            self.assertEqual(rc, 0)

    def test_rejects_katakana_choonpu_leading_small_and_same_alt(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            ja_dir = write_ja_dir(
                pathlib.Path(tmp),
                kanji=(
                    "花\tハナ\t\t1\n"
                    "空\tそらー\t\t1\n"
                    "夜\tょる\t\t1\n"
                    "星\tっほし\t\t1\n"
                    "風\tかぜ\tかぜ\t1\n"
                ),
                words="東京\tとうきょー\n京都\tきょうと\tきょうと\n",
                names="宇多田ヒカル\tウタダヒカル\n",
            )
            findings, _, _ = fold_ja_data.check_tables(ja_dir, offline=True)
            kinds = {(f[2], f[3]) for f in findings}
            self.assertIn(("花", "reading"), kinds)
            self.assertIn(("空", "reading"), kinds)
            self.assertIn(("夜", "reading"), kinds)
            self.assertIn(("星", "reading"), kinds)
            self.assertIn(("風", "alternate-same"), kinds)
            self.assertIn(("東京", "reading"), kinds)
            self.assertIn(("京都", "alternate-same"), kinds)
            self.assertIn(("宇多田ヒカル", "reading"), kinds)

    def test_rejects_kanji_format_and_mainland_simplified(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            ja_dir = write_ja_dir(
                pathlib.Path(tmp),
                kanji=(
                    "花\tはな\n"
                    "长\tちょう\t\t\n"
                    "東京\tとうきょう\t\t\n"
                    "夜\tよる\t\t2\n"
                ),
            )
            findings, _, _ = fold_ja_data.check_tables(ja_dir, offline=True)
            kinds = {(f[2], f[3]) for f in findings}
            self.assertIn(("花", "format"), kinds)
            self.assertIn(("长", "non-jis"), kinds)
            self.assertIn(("東京", "kanji-key"), kinds)
            self.assertIn(("夜", "standalone"), kinds)

    def test_rejects_broken_okurigana_suffix(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            ja_dir = write_ja_dir(
                pathlib.Path(tmp),
                kanji="買\tばい\t\t\n辛\tしん\t\t\n",
                okurigana=(
                    "買\tっ\tかう\n"
                    "買\tい\tい\n"
                    "辛\tい\tつらい\tから\n"
                    "あい\tう\tあいう\n"
                    "買\tッ\tかっ\n"
                ),
            )
            findings, _, _ = fold_ja_data.check_tables(ja_dir, offline=True)
            kinds = {(f[2], f[3]) for f in findings}
            self.assertIn(("買+っ", "okurigana-suffix"), kinds)
            self.assertIn(("買+い", "okurigana-suffix"), kinds)
            self.assertIn(("辛+い", "okurigana-suffix"), kinds)
            self.assertIn(("あい+う", "stem"), kinds)
            self.assertIn(("買+ッ", "okurigana"), kinds)

    def test_particle_collision_detector(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            ja_dir = write_ja_dir(
                pathlib.Path(tmp),
                kanji="空\tそら\tくう\t1\n奏\tそう\t\t1\n咲\tさく\t\t1\n買\tばい\t\t\n",
                okurigana=(
                    "空\tか\tあか\n"
                    "奏\tで\tかなで\n"
                    "咲\tく\tさく\n"
                    "空\tかない\tあかない\n"
                    "買\tか\tかか\n"
                ),
            )
            findings, _, _ = fold_ja_data.check_tables(ja_dir, offline=True)
            collisions = {f[2] for f in findings if f[3] == "particle-collision"}
            self.assertEqual(collisions, {"空+か", "奏+で", "咲+く"})

    def test_rejects_duplicate_keys_and_single_char_words(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            ja_dir = write_ja_dir(
                pathlib.Path(tmp),
                kanji="花\tはな\t\t1\n花\tか\t\t1\n",
                okurigana="買\tっ\tかっ\n買\tっ\tかっ\n",
                words="東京\tとうきょう\n東京\tとうきょう\n林\tはやし\n",
                names="宇多田\tうただ\n宇多田\tうただ\n森\tもり\n",
            )
            findings, _, _ = fold_ja_data.check_tables(ja_dir, offline=True)
            kinds = {(f[0], f[2], f[3]) for f in findings}
            self.assertIn(("kanji.tsv", "花", "duplicate"), kinds)
            self.assertIn(("okurigana.tsv", "買+っ", "duplicate"), kinds)
            self.assertIn(("words.tsv", "東京", "duplicate"), kinds)
            self.assertIn(("names.tsv", "宇多田", "duplicate"), kinds)
            self.assertIn(("words.tsv", "林", "key-length"), kinds)
            self.assertIn(("names.tsv", "森", "key-length"), kinds)

    def test_rejects_non_nfc_and_overlong_fields(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            nfd_reading = unicodedata.normalize("NFD", "がっこう")
            long_reading = "あ" * 90  # 270 UTF-8 bytes > 255
            ja_dir = write_ja_dir(
                pathlib.Path(tmp),
                words=f"学校\t{nfd_reading}\n東京\t{long_reading}\n",
            )
            findings, _, _ = fold_ja_data.check_tables(ja_dir, offline=True)
            kinds = {(f[2], f[3]) for f in findings}
            self.assertIn(("学校", "nfc"), kinds)
            self.assertIn(("東京", "length"), kinds)

    def test_synthetic_edrdg_attestation_and_reviewed_exceptions(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            base = pathlib.Path(tmp)
            ja_dir = write_ja_dir(
                base / "ja",
                kanji="花\tはな\t\t1\n買\tばい\t\t\n夜\tよる\t\t1\n空\tそら\t\t1\n",
                okurigana="買\tっ\tかっ\n美\tし\tうつくし\n買\tう\tばう\n",
                words="東京\tとうきょう\n独自語\tどくじご\n",
                names="坂本龍一\tさかもとりゅういち\n架空歌手\tかくうかしゅ\n",
            )
            cache_dir = base / "cache"
            write_gz_xml(
                cache_dir / "kanjidic2.xml.gz",
                """<?xml version="1.0" encoding="UTF-8"?>
                <kanjidic2>
                  <character><literal>花</literal><reading_meaning><rmgroup>
                    <reading r_type="ja_on">カ</reading><reading r_type="ja_kun">はな</reading>
                  </rmgroup></reading_meaning></character>
                  <character><literal>買</literal><reading_meaning><rmgroup>
                    <reading r_type="ja_on">バイ</reading><reading r_type="ja_kun">か.う</reading>
                  </rmgroup></reading_meaning></character>
                  <character><literal>夜</literal><reading_meaning><rmgroup>
                    <reading r_type="ja_kun">よる</reading>
                  </rmgroup></reading_meaning></character>
                  <character><literal>空</literal><reading_meaning><rmgroup>
                    <reading r_type="ja_kun">そら</reading>
                  </rmgroup></reading_meaning></character>
                  <character><literal>美</literal><reading_meaning><rmgroup>
                    <reading r_type="ja_kun">うつく.しい</reading>
                  </rmgroup></reading_meaning></character>
                </kanjidic2>""",
            )
            write_gz_xml(
                cache_dir / "JMdict_e.gz",
                """<?xml version="1.0" encoding="UTF-8"?>
                <JMdict>
                  <entry><k_ele><keb>東京</keb></k_ele><r_ele><reb>とうきょう</reb></r_ele></entry>
                </JMdict>""",
            )
            write_gz_xml(
                cache_dir / "JMnedict.xml.gz",
                """<?xml version="1.0" encoding="UTF-8"?>
                <JMnedict>
                  <entry><k_ele><keb>坂本龍一</keb></k_ele><r_ele><reb>さかもとりゅういち</reb></r_ele></entry>
                </JMnedict>""",
            )
            findings, _, _ = fold_ja_data.check_tables(ja_dir, cache_dir=cache_dir, offline=False)
            unattested = {(f[2], f[3], f[4]) for f in findings}
            self.assertEqual(
                unattested,
                {
                    ("買+う", "unattested-okurigana", "ばう"),
                    ("独自語", "unattested-word", "どくじご"),
                    ("架空歌手", "unattested-name", "かくうかしゅ"),
                },
            )
            reviewed = base / "reviewed.tsv"
            reviewed.write_text(
                "独自語\tunattested-word\tどくじご\tjmdict+jmnedict\tReviewed test word.\n"
                "架空歌手\tunattested-name\tかくうかしゅ\tjmnedict+jmdict\tReviewed test artist.\n",
                encoding="utf-8",
            )
            findings2, stats2, _ = fold_ja_data.check_tables(
                ja_dir, reviewed_path=reviewed, cache_dir=cache_dir, offline=False
            )
            self.assertEqual(stats2["suppressed"], 2)
            self.assertEqual([(f[2], f[3]) for f in findings2], [("買+う", "unattested-okurigana")])

    def test_no_generate_subcommand(self) -> None:
        with self.assertRaises(SystemExit) as ctx:
            fold_ja_data.main(["generate"])
        self.assertNotEqual(ctx.exception.code, 0)

    def test_shipped_tables_pass_offline_and_meet_invariants(self) -> None:
        findings, stats, _ = fold_ja_data.check_tables(
            fold_ja_data.DEFAULT_JA_DIR,
            reviewed_path=fold_ja_data.DEFAULT_REVIEWED_FILE,
            offline=True,
        )
        self.assertEqual(findings, [], f"unexpected structural findings: {findings[:10]}")
        self.assertGreaterEqual(stats["kanji"], 1200)
        self.assertGreaterEqual(stats["okurigana"], 250)
        self.assertGreaterEqual(stats["words"], 500)
        self.assertGreaterEqual(stats["names"], 200)

        # Verify critical golden invariants on shipped tables.
        kanji_map = {}
        for _, _, fields in fold_ja_data.iter_tsv_lines(fold_ja_data.DEFAULT_JA_DIR / "kanji.tsv"):
            kanji_map[fields[0]] = (fields[1], fields[2], fields[3])
        self.assertEqual(kanji_map["花"], ("はな", "", "1"))
        self.assertEqual(kanji_map["夜"], ("よる", "", "1"))
        self.assertNotIn("长", kanji_map)
        self.assertNotEqual(kanji_map.get("中", ("", "", ""))[2], "1")
        self.assertNotEqual(kanji_map.get("阿", ("", "", ""))[2], "1")

        word_map = {}
        for _, _, fields in fold_ja_data.iter_tsv_lines(fold_ja_data.DEFAULT_JA_DIR / "words.tsv"):
            word_map[fields[0]] = (fields[1], fields[2] if len(fields) == 3 else "")
        self.assertEqual(word_map["三線"], ("さんしん", ""))
        self.assertEqual(word_map["東京"], ("とうきょう", ""))


if __name__ == "__main__":
    unittest.main()

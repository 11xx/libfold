#!/usr/bin/env python3
"""Unit tests for tools/fold-ja-data.py and shipped data/tables/ja/*.tsv."""

from __future__ import annotations

import gzip
import importlib.util
import pathlib
import re
import subprocess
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
    variants: str = "",
    counters: str = "",
    words: str = "",
    names: str = "",
) -> pathlib.Path:
    root.mkdir(parents=True, exist_ok=True)
    (root / "kanji.tsv").write_text(kanji, encoding="utf-8")
    (root / "okurigana.tsv").write_text(okurigana, encoding="utf-8")
    (root / "variants.tsv").write_text(variants, encoding="utf-8")
    (root / "counters.tsv").write_text(counters, encoding="utf-8")
    (root / "words.tsv").write_text(words, encoding="utf-8")
    (root / "names.tsv").write_text(names, encoding="utf-8")
    return root


def write_gz_xml(path: pathlib.Path, body: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with gzip.open(path, "wt", encoding="utf-8") as f:
        f.write(body)


class FoldJaDataTests(unittest.TestCase):
    def test_kanji_compounds_keep_their_reading_without_a_particle(self) -> None:
        keys = set()
        for filename in ("words.tsv", "names.tsv", "kanji.tsv"):
            for _, _, row in fold_ja_data.iter_tsv_lines(fold_ja_data.DEFAULT_JA_DIR / filename):
                if re.fullmatch("[一-鿿]+", row[0]):
                    keys.add(row[0])
        texts = [key + tail for key in sorted(keys) for tail in ("", "図", "光")]
        inputs = [item for text in texts for item in (text, text + "を")]
        output = subprocess.check_output(
            [ROOT / "build/fold-cli", "--segments", "--conventions", "japanese-wapuro"],
            text=True, input="\n".join(inputs) + "\n",
        ).splitlines()
        for text, alone, marked in zip(texts, output[::2], output[1::2], strict=True):
            words = {s[:-2] for s in marked.split("\x1f")[1:] if re.fullmatch("[a-z]+wo", s)}
            if words:
                self.assertFalse(words.isdisjoint(alone.split("\x1f")[1:]), (text, alone, marked))

    def test_long_compounds_keep_sound_changes_across_buffer_growth(self) -> None:
        output = subprocess.check_output(
            [ROOT / "build/fold-cli", "--segments", "--conventions", "japanese-wapuro"],
            text=True, input="哲" * 400 + "\n" + "鏡" * 400 + "\n",
        ).splitlines()
        self.assertEqual(output[0].split("\x1f")[-1], "tet" * 399 + "tetsu")
        self.assertEqual(output[1].split("\x1f")[-1], "kyou" * 400)

    def test_valid_tables_offline(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            ja_dir = write_ja_dir(
                pathlib.Path(tmp),
                kanji=(
                    "花\tはな\t\t1\tか\n"
                    "空\tそら\tくう\t1\tくう\n"
                    "畑\tはたけ\t\t1\t\n"
                    "買\tばい\t\t\n"
                ),
                okurigana=(
                    "買\tう\tかう\t\tv5u\n"
                    "開\tく\tひらく\tあく\tv5k\n"
                    "行\tく\tいく\tゆく\tv5k-s\n"
                    "駆\tける\tかける\t\tv1\n"
                    "美\tしい\tうつくしい\t\tadj-i\n"
                    "少\tし\tすこし\t\traw\n"
                    "空\tかない\tあかない\n"
                ),
                variants="櫻\t桜\n﨑\t崎\n𠮷\t吉\n",
                counters="月\tがつ\nヶ月\tかげつ\n一日\tついたち\tいちにち\n",
                words="東京\tとうきょう\n日本\tにほん\tにっぽん\n日々\tひび\n〆切\tしめきり\n霞ヶ関\tかすみがせき\n",
                names="宇多田ヒカル\tうただひかる\n坂本龍一\tさかもとりゅういち\nあいみょん\tあいみょん\n",
            )
            findings, stats, _ = fold_ja_data.check_tables(ja_dir, offline=True)
            self.assertEqual(findings, [])
            self.assertEqual(stats["kanji"], 4)
            self.assertEqual(stats["standalone"], 3)
            self.assertEqual(stats["okurigana"], 7)
            self.assertEqual(stats["okurigana_stems"], 7)
            self.assertEqual(stats["variants"], 3)
            self.assertEqual(stats["counters"], 3)
            self.assertEqual(stats["words"], 5)
            self.assertEqual(stats["names"], 3)
            rc = fold_ja_data.main(["check", "--ja-dir", str(ja_dir), "--offline"])
            self.assertEqual(rc, 0)

    def test_name_parts_spell_both_columns(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            for parts in ("山崎:やまざき|まさよし:まさよし", "山:やまざき|まさよし:まさよし", "山崎:やまさき|まさよし:まさよし"):
                with self.subTest(parts=parts):
                    names = f"山崎まさよし\tやまざきまさよし\t\t{parts}\n"
                    ja_dir = write_ja_dir(pathlib.Path(tmp), names=names)
                    findings, _, _ = fold_ja_data.check_tables(ja_dir, offline=True)
                    if parts.startswith("山崎:やまざき"):
                        self.assertEqual(findings, [])
                    else:
                        self.assertIn("word-parts", {item[3] for item in findings})
                        with self.assertRaises(SystemExit):
                            fold_ja_data.foldgen.load_ja_words(ja_dir / "names.tsv")

    def test_name_roles_require_a_complete_pair(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            names = "林\tはやし\t\tfamily\n佐藤\tさとう\t\tfamily\n健\tけん\tたける\tgiven\n"
            ja_dir = write_ja_dir(pathlib.Path(tmp), names=names)
            table = fold_ja_data.foldgen.load_ja_words(ja_dir / "names.tsv")
            self.assertEqual(table["佐藤"], table["F佐藤"])
            self.assertEqual(table["G健"], ("けん", "たける"))
            self.assertNotIn("健", table)
            self.assertIn("F林", table)
            self.assertNotIn("林", table)
            self.assertEqual(fold_ja_data.check_tables(ja_dir, offline=True)[0], [])
            for row in ("あ\tあ\t\tfamily", "はな\tはな\t\tgiven", "佐藤\tさとう\t\tother"):
                ja_dir = write_ja_dir(pathlib.Path(tmp), names=row + "\n")
                with self.assertRaises(SystemExit):
                    fold_ja_data.foldgen.load_ja_words(ja_dir / "names.tsv")
                self.assertIn("word-parts", {item[3] for item in fold_ja_data.check_tables(ja_dir, offline=True)[0]})

    def test_missing_files_reported(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            empty_dir = pathlib.Path(tmp) / "empty"
            empty_dir.mkdir()
            findings, _, _ = fold_ja_data.check_tables(empty_dir, offline=True)
            missing = {f[0] for f in findings if f[3] == "missing-file"}
            self.assertEqual(
                missing,
                {"kanji.tsv", "okurigana.tsv", "variants.tsv", "counters.tsv", "words.tsv", "names.tsv"},
            )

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
                    "月\tつき\t\t1\tゲツ\n"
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
            self.assertIn(("月", "on-reading"), kinds)
            self.assertIn(("東京", "reading"), kinds)
            self.assertIn(("京都", "alternate-same"), kinds)
            self.assertIn(("宇多田ヒカル", "reading"), kinds)

    def test_rejects_kanji_format_and_mainland_simplified(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            ja_dir = write_ja_dir(
                pathlib.Path(tmp),
                kanji=(
                    "花\tはな\n"
                    "空\tそら\t\t1\tくう\textra\n"
                    "长\tちょう\t\t\n"
                    "東京\tとうきょう\t\t\n"
                    "夜\tよる\t\t2\n"
                ),
            )
            findings, _, _ = fold_ja_data.check_tables(ja_dir, offline=True)
            kinds = {(f[2], f[3]) for f in findings}
            self.assertIn(("花", "format"), kinds)
            self.assertIn(("空", "format"), kinds)
            self.assertIn(("长", "non-jis"), kinds)
            self.assertIn(("東京", "kanji-key"), kinds)
            self.assertIn(("夜", "standalone"), kinds)

    def test_rejects_broken_okurigana_suffix_and_verb_classes(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            ja_dir = write_ja_dir(
                pathlib.Path(tmp),
                kanji="買\tばい\t\t\n辛\tしん\t\t\n駆\tく\t\t\n美\tび\t\t\n開\tかい\t\t\n",
                okurigana=(
                    "買\tっ\tかう\n"
                    "買\tい\tい\n"
                    "辛\tい\tつらい\tから\n"
                    "あい\tう\tあいう\n"
                    "買\tッ\tかっ\n"
                    "買\tう\tかう\t\tv9\n"
                    "買\tっ\tかっ\t\tv5u\n"
                    "駆\tけ\tかけ\t\tv1\n"
                    "美\tし\tうつくし\t\tadj-i\n"
                    "開\tく\tひらく\tあけ\tv5k\n"
                ),
            )
            findings, _, _ = fold_ja_data.check_tables(ja_dir, offline=True)
            kinds = {(f[2], f[3]) for f in findings}
            self.assertIn(("買+っ", "okurigana-suffix"), kinds)
            self.assertIn(("買+い", "okurigana-suffix"), kinds)
            self.assertIn(("辛+い", "okurigana-suffix"), kinds)
            self.assertIn(("あい+う", "stem"), kinds)
            self.assertIn(("買+ッ", "okurigana"), kinds)
            self.assertIn(("買+う", "verb-class"), kinds)
            self.assertIn(("買+っ", "verb-class-ending"), kinds)
            self.assertIn(("駆+け", "verb-class-ending"), kinds)
            self.assertIn(("美+し", "verb-class-ending"), kinds)
            self.assertIn(("開+く", "okurigana-suffix"), kinds)

    def test_particle_collision_detector(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            ja_dir = write_ja_dir(
                pathlib.Path(tmp),
                kanji="空\tそら\tくう\t1\n奏\tそう\t\t1\n咲\tさく\t\t1\n買\tばい\t\t\n",
                okurigana=(
                    "空\tか\tあか\n"
                    "奏\tで\tかなで\n"
                    "奏\tでる\tかなでる\t\tv1\n"
                    "咲\tく\tさく\t\tv5k\n"
                    "空\tかない\tあかない\t\traw\n"
                    "空\tける\tあける\t\tv1\n"
                    "買\tか\tかか\n"
                ),
            )
            findings, _, _ = fold_ja_data.check_tables(ja_dir, offline=True)
            collisions = {f[2] for f in findings if f[3] == "particle-collision"}
            self.assertEqual(collisions, {"空+か", "奏+で", "奏+でる", "咲+く"})

    def test_rejects_invalid_variants_and_counters(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            ja_dir = write_ja_dir(
                pathlib.Path(tmp),
                variants=(
                    "桜\t桜\n"
                    "櫻\t桜\n"
                    "櫻\t木\n"
                    "國\t櫻\n"
                    "\ufa10\t塚\n"
                    "櫻花\t桜\n"
                    "廣\t长\n"
                    "澤\n"
                ),
                counters=(
                    "月\tがつ\n"
                    "月\tつき\n"
                    "年\tネン\n"
                    "一日\tついたち\tついたち\n"
                    "km\tきろ\n"
                    "回\tかい\t\textra\n"
                ),
            )
            findings, _, _ = fold_ja_data.check_tables(ja_dir, offline=True)
            kinds = {(f[0], f[2], f[3]) for f in findings}
            self.assertIn(("variants.tsv", "桜", "variant-same"), kinds)
            self.assertIn(("variants.tsv", "櫻", "duplicate"), kinds)
            self.assertIn(("variants.tsv", "國", "variant-chain"), kinds)
            self.assertIn(("variants.tsv", "\ufa10", "nfc"), kinds)
            self.assertIn(("variants.tsv", "櫻花", "variant-key"), kinds)
            self.assertIn(("variants.tsv", "廣", "non-jis"), kinds)
            self.assertIn(("variants.tsv", "澤", "format"), kinds)
            self.assertIn(("counters.tsv", "月", "duplicate"), kinds)
            self.assertIn(("counters.tsv", "年", "reading"), kinds)
            self.assertIn(("counters.tsv", "一日", "alternate-same"), kinds)
            self.assertIn(("counters.tsv", "km", "key"), kinds)
            self.assertIn(("counters.tsv", "回", "format"), kinds)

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
                kanji=(
                    "花\tはな\t\t1\tか\n"
                    "買\tばい\t\t\tばい\n"
                    "夜\tよる\t\t1\tよる\n"
                    "粁\tきろめえとる\t\t\t\n"
                    "歷\tれき\t\t\tれき\n"
                ),
                okurigana="買\tう\tかう\t\tv5u\n美\tしい\tうつくしい\t\tadj-i\n買\tっ\tばっ\t\traw\n",
                variants="歷\t歴\n",
                counters="月\tがつ\n十匹\tじゅっぴき\n",
                words="東京\tとうきょう\n独自語\tどくじご\n",
                names="坂本龍一\tさかもとりゅういち\n幾田りら\tいくたりら\n架空歌手\tかくうかしゅ\n",
            )
            cache_dir = base / "cache"
            write_gz_xml(
                cache_dir / "kanjidic2.xml.gz",
                """<?xml version="1.0" encoding="UTF-8"?>
                <kanjidic2>
                  <character><literal>花</literal><reading_meaning><rmgroup>
                    <reading r_type="ja_on">カ</reading><reading r_type="ja_kun">はな</reading>
                  </rmgroup></reading_meaning></character>
                  <character><literal>\ufa4d</literal><reading_meaning><rmgroup>
                    <reading r_type="ja_on">ボグス</reading>
                  </rmgroup></reading_meaning></character>
                  <character><literal>買</literal><reading_meaning><rmgroup>
                    <reading r_type="ja_on">バイ</reading><reading r_type="ja_kun">か.う</reading>
                  </rmgroup></reading_meaning></character>
                  <character><literal>夜</literal><reading_meaning><rmgroup>
                    <reading r_type="ja_on">ヤ</reading><reading r_type="ja_kun">よる</reading>
                  </rmgroup></reading_meaning></character>
                  <character><literal>粁</literal><reading_meaning><rmgroup>
                    <reading r_type="ja_kun">キロメートル</reading>
                  </rmgroup></reading_meaning></character>
                  <character><literal>歴</literal><reading_meaning><rmgroup>
                    <reading r_type="ja_on">レキ</reading>
                  </rmgroup></reading_meaning></character>
                  <character><literal>歷</literal><reading_meaning><rmgroup/></reading_meaning></character>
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
                  <entry><k_ele><keb>幾田</keb></k_ele><r_ele><reb>いくた</reb></r_ele></entry>
                </JMnedict>""",
            )
            findings, _, _ = fold_ja_data.check_tables(ja_dir, cache_dir=cache_dir, offline=False)
            unattested = {(f[2], f[3], f[4]) for f in findings}
            self.assertEqual(
                unattested,
                {
                    ("夜", "unattested-kanji-on", "よる"),
                    ("買+っ", "unattested-okurigana", "ばっ"),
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
            self.assertEqual(
                {(f[2], f[3]) for f in findings2},
                {("夜", "unattested-kanji-on"), ("買+っ", "unattested-okurigana")},
            )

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
        self.assertGreaterEqual(stats["kanji"], 3000)
        self.assertGreaterEqual(stats["okurigana"], 1500)
        self.assertGreaterEqual(stats["okurigana_stems"], 1000)
        self.assertGreaterEqual(stats["variants"], 250)
        self.assertGreaterEqual(stats["counters"], 160)
        self.assertGreaterEqual(stats["words"], 2500)
        self.assertGreaterEqual(stats["names"], 1000)

        # Verify critical golden invariants on shipped kanji.tsv.
        kanji_map = {}
        for _, _, fields in fold_ja_data.iter_tsv_lines(fold_ja_data.DEFAULT_JA_DIR / "kanji.tsv"):
            kanji_map[fields[0]] = (fields[1], fields[2], fields[3])
        self.assertEqual(kanji_map["花"], ("はな", "", "1"))
        self.assertEqual(kanji_map["夜"], ("よる", "", "1"))
        self.assertNotIn("长", kanji_map)
        self.assertNotEqual(kanji_map.get("中", ("", "", ""))[2], "1")
        self.assertNotEqual(kanji_map.get("阿", ("", "", ""))[2], "1")

        # Verify 5-column class-coded invariants on shipped okurigana.tsv.
        oku_map = {}
        for _, _, fields in fold_ja_data.iter_tsv_lines(fold_ja_data.DEFAULT_JA_DIR / "okurigana.tsv"):
            self.assertEqual(len(fields), 5)
            oku_map[(fields[0], fields[1])] = (fields[2], fields[3], fields[4])
        self.assertEqual(oku_map[("駆", "ける")], ("かける", "", "v1"))
        self.assertEqual(oku_map[("美", "しい")], ("うつくしい", "", "adj-i"))
        self.assertEqual(oku_map[("行", "く")], ("いく", "ゆく", "v5k-s"))
        self.assertEqual(oku_map[("開", "く")], ("ひらく", "あく", "v5k"))
        self.assertEqual(oku_map[("少", "し")], ("すこし", "", "raw"))
        self.assertEqual(oku_map[("来", "る")], ("くる", "", "raw"))

        # Verify golden variants.tsv mappings.
        var_map = {}
        for _, _, fields in fold_ja_data.iter_tsv_lines(fold_ja_data.DEFAULT_JA_DIR / "variants.tsv"):
            var_map[fields[0]] = fields[1]
        self.assertEqual(var_map["櫻"], "桜")
        self.assertEqual(var_map["國"], "国")
        self.assertEqual(var_map["邊"], "辺")
        self.assertEqual(var_map["邉"], "辺")
        self.assertEqual(var_map["齋"], "斉")
        self.assertEqual(var_map["﨑"], "崎")
        self.assertEqual(var_map["髙"], "高")
        self.assertEqual(var_map["𠮷"], "吉")
        self.assertEqual(var_map["𠮟"], "叱")
        self.assertEqual(var_map["歷"], "歴")

        # Verify golden counters.tsv mappings.
        cnt_map = {}
        for _, _, fields in fold_ja_data.iter_tsv_lines(fold_ja_data.DEFAULT_JA_DIR / "counters.tsv"):
            cnt_map[fields[0]] = (fields[1], fields[2] if len(fields) == 3 else "")
        self.assertEqual(cnt_map["月"], ("がつ", ""))
        self.assertEqual(cnt_map["ヶ月"], ("かげつ", ""))
        self.assertEqual(cnt_map["一人"], ("ひとり", ""))
        self.assertEqual(cnt_map["二十歳"], ("はたち", ""))
        self.assertEqual(cnt_map["一日"], ("ついたち", "いちにち"))

        # Verify golden words.tsv and names.tsv entries.
        word_map = {}
        iter_count = 0
        for _, _, fields in fold_ja_data.iter_tsv_lines(fold_ja_data.DEFAULT_JA_DIR / "words.tsv"):
            word_map[fields[0]] = (fields[1], fields[2] if len(fields) == 3 else "")
            if "々" in fields[0]:
                iter_count += 1
        self.assertGreaterEqual(iter_count, 60)
        self.assertEqual(word_map["三線"], ("さんしん", ""))
        self.assertEqual(word_map["東京"], ("とうきょう", ""))
        self.assertEqual(word_map["日々"], ("ひび", ""))
        self.assertEqual(word_map["霞ヶ関"], ("かすみがせき", ""))
        self.assertEqual(word_map["〆切"], ("しめきり", ""))
        self.assertEqual(word_map["駅前"], ("えきまえ", ""))
        self.assertEqual(word_map["東京駅"], ("とうきょうえき", ""))

        name_map = {}
        for _, _, fields in fold_ja_data.iter_tsv_lines(fold_ja_data.DEFAULT_JA_DIR / "names.tsv"):
            name_map[fields[0]] = (fields[1], fields[2] if len(fields) == 3 else "")
        self.assertEqual(name_map["坂本龍一"], ("さかもとりゅういち", ""))
        self.assertEqual(name_map["米津玄師"], ("よねづけんし", ""))
        self.assertEqual(name_map["あいみょん"], ("あいみょん", ""))
        self.assertEqual(name_map["幾田りら"], ("いくたりら", ""))
        self.assertEqual(name_map["東京都"], ("とうきょうと", ""))
        self.assertEqual(name_map["渡辺"], ("わたなべ", ""))


if __name__ == "__main__":
    unittest.main()

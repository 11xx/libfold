"""Check the commands that show where a reading comes from."""

import pathlib
import subprocess
import sys
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))

import explain  # noqa: E402


def cli(*args: str, text: str = "") -> str:
    return subprocess.run([ROOT / "build/fold-cli", *args], input=text + "\n", capture_output=True, text=True,
                          check=True).stdout


class Explain(unittest.TestCase):
    def test_rows_name_their_file_and_line(self) -> None:
        for text, key, file in (
            ("重庆", "重庆", "han/words.tsv"),
            ("三線", "三線", "ja/words.tsv"),
            ("Müller", "ü", "latin.json"),
            ("غزل", "غزل", "abjad/arabic.tsv"),
            ("MU\u0308LLER", "ü", "latin.json"),
            ("𠼞", "𠼞", "../unihan/han_pinyin.tsv"),
            ("重い", "重", "ja/okurigana.tsv"),
        ):
            with self.subTest(text=text):
                rows = [row for row in explain.table_rows(explain.pieces(text)) if row[0] == key]
                self.assertIn((explain.TABLES / file).resolve(), [path for _, path, _, _ in rows])
                for _, path, number, line in rows:
                    self.assertEqual(path.read_text(encoding="utf-8").splitlines()[number - 1].strip(), line)

    def test_wade_giles(self) -> None:
        for text, spelling in (("蕭", "hsiao"), ("張", "chang"), ("蔡", "tsai"),
                               ("新竹", "hsinchu"), ("高雄", "kaohsiung"), ("重庆", "chungching")):
            with self.subTest(text=text):
                result = cli("--conventions", "chinese-wade-giles", text=text).strip().split("\x1f")
                self.assertEqual(result[1:], [spelling])
                self.assertIn(spelling, cli("--graph", "--conventions", "chinese-wade-giles", text=text))
                self.assertNotIn(spelling, cli("--conventions", "chinese-pinyin", text=text))
        self.assertIn("hsiao", cli("--conventions", "default,chinese-wade-giles", text="蕭"))
        self.assertNotIn("hsiao", cli(text="蕭"))
        self.assertIn("kao", cli("--explain", "--conventions", "chinese-wade-giles", text="高雄"))

    def test_cantonese(self) -> None:
        for text, sound, customary in (("張國榮", "zoenggwokwing", "cheungkwokwing"), ("梁", "loeng", "leung"),
                                       ("九龍", "gaulung", "kowloon"), ("九龙", "gaulung", "kowloon"),
                                       ("香港", "hoenggong", "hongkong"), ("音樂", "jamngok", "yamngok"),
                                       ("快樂", "faailok", "failok")):
            with self.subTest(text=text):
                for name, spelling in (("cantonese-jyutping", sound), ("cantonese-hong-kong", customary)):
                    self.assertEqual(cli("--conventions", name, text=text).strip().split("\x1f")[1:], [spelling])
                    self.assertIn(spelling, cli("--graph", "--conventions", name, text=text))
                self.assertEqual(cli("--conventions", "yue", text=text).strip().split("\x1f")[1:], [sound, customary])
        self.assertNotIn("cheung", cli(text="張"))
        self.assertNotIn("zoeng", cli(text="張"))
        self.assertIn("hoifuttinhung", cli("--conventions", "cantonese-jyutping", text="海闊天空"))

    def test_hokkien(self) -> None:
        for text, sound in (("臺北", "taipak"), ("台中", "taitiong"), ("高雄市", "kohiongtshi"),
                            ("新竹縣", "sintikkuan"), ("新竹县", "sintikkuan"), ("臺南安平", "tailamanping")):
            with self.subTest(text=text):
                self.assertEqual(cli("--conventions", "hokkien-places", text=text).strip().split("\x1f")[1:], [sound])
                self.assertIn(sound, cli("--graph", "--conventions", "nan", text=text))
        self.assertNotIn("taipak", cli(text="台北"))
        self.assertNotIn("tshi", cli("--conventions", "nan", text="市場"))

    def test_chinese_local_names(self) -> None:
        for text, sound, local in (("臺北", "taibei", "taipei"), ("九龙", "jiulong", "kowloon"),
                                   ("淡水", "danshui", "tamsui"), ("王家衛", "wangjiawei", "wongkarwai"),
                                   ("張國榮", "zhangguorong", "cheungkwokwing")):
            with self.subTest(text=text):
                self.assertEqual(cli(text=text).strip().split("\x1f")[1:3], [sound, local])
                self.assertEqual(cli(text=text), cli("--conventions", "default", text=text))
                self.assertEqual(cli("--conventions", "chinese-local-names", text=text).strip().split("\x1f")[1:], [local])
                self.assertNotIn(local, cli("--conventions", "chinese-pinyin", text=text))
                self.assertIn(local, cli("--graph", "--conventions", "chinese-local-names", text=text))
        for text in ("黎明之前", "梁", "梁朝", "太和正音譜"):
            self.assertEqual(cli("--conventions", "chinese-local-names", text=text), cli("--primary", text=text))
            # A listed name elsewhere in the text does not change that.
            for around in ("香港 {}", "{} 香港"):
                readings = cli("--conventions", "chinese-local-names", text=around.format(text)).strip().split("\x1f")
                self.assertEqual(readings[1:], [around.format(cli("--primary", text=text).strip()).replace("香港", "hongkong")])
        graph = cli("--graph", "--conventions", "chinese-local-names", text="香港 黎明之前")
        self.assertNotIn("liming", graph)
        self.assertEqual(graph.count("joined"), 1)
        # With pinyin selected too, the other words are pinyin and credit it.
        liang = [line for line in cli("--graph", "--conventions", "zh", text="香港 梁").splitlines() if "\tliang\t" in line]
        self.assertTrue(liang)
        self.assertTrue(all(line.split("\t")[4] == "chinese-pinyin" for line in liang))

    def test_verb_rows_need_a_kana_ending(self) -> None:
        self.assertNotIn("okurigana.tsv", [path.name for _, path, _, _ in explain.table_rows(explain.pieces("重慶"))])

    def test_cli_names_the_convention_of_each_reading(self) -> None:
        lines = cli("--explain", text="Müller").splitlines()
        self.assertEqual([line.split("  ")[0] for line in lines], ["Müller", "", "", ""])
        self.assertIn("muller", lines[1])
        self.assertIn("latin-german", lines[2])
        self.assertIn("M>m ü>ue", lines[2])
        self.assertNotIn("l>l", lines[2])
        self.assertIn("latin-u-as-i", lines[3])

    def test_cli_sound_keys(self) -> None:
        self.assertEqual(cli("--tokens", text="Müller"), "muller mueller miller\n")
        self.assertEqual(cli("--sound", "--tokens", text="Müller"), "muller mueller miller ~MLR\n")
        graph = cli("--graph", "--sound", "--conventions", "latin-german", text="Müller")
        self.assertEqual(graph.count("~MLR"), 1)
        self.assertIn("0-1\t0-6\tsound\t~MLR\tlatin-german\tstyle=3\n", graph)
        self.assertNotIn("miller", graph)
        with self.assertRaises(subprocess.CalledProcessError):
            cli("--primary", "--sound")

    def test_lao_phrases_are_opt_in(self) -> None:
        text = "ສີແດງ"
        self.assertEqual(cli("--conventions", "lao-phrases", text=text), "ສີແດງ\x1fsiidaeng\n")
        self.assertEqual(cli("--conventions", "lao-phrases", text="ວັງ"), "ວັງ\x1fwang\n")
        self.assertEqual(cli("--conventions", "lao-phrases", text="ກິນ"), "ກິນ\x1fkin\n")
        self.assertNotIn("lao-phrases", cli("--graph", text=text))
        for selection in ("default,lao-phrases", "all"):
            graph = cli("--graph", "--conventions", selection, text=text)
            self.assertIn("\tsiidaeng\tlao-phrases\t", graph)
            self.assertIn("\tsidaeng\tlao-standard\t", graph)

    def test_opt_in_thai_written_letters(self) -> None:
        """Foreign names keep the consonants that Thai writes and does not say."""
        for text, written in (
            ("นอร์ฟอล์ก", "norfolk"),
            ("สตอกโฮล์ม", "stokholm"),
            ("ลอว์เรนซ์", "lowrens"),
            ("ออสโล", "oslo"),
            ("อเมริกา", "amerika"),
            ("กรุงเทพ", "krungtheph"),
            ("เพื่อน ๆ", "pheueon pheueon"),
            ("ขนมๆ", "khnmkhnm"),
            ("ตลาด ๆ", "tlad tlad"),
            ("อ้น", "on"),
            ("อ้น ๆ", "on on"),
            ("อ้อน", "on"),
            ("อ่าน", "an"),
            ("ใหม่", "hmai"),
            ("แหวน", "hwaen"),
            ("แหม่ม", "hmaem"),
            ("เหม", "hem"),
            ("เหล่", "hle"),
            ("โหว่", "hwo"),
            ("ไกล", "klai"),
        ):
            with self.subTest(text=text):
                self.assertEqual(cli("--conventions", "thai-written", text=text).rstrip("\n").split("\x1f")[1], written)
        self.assertNotIn("thai-written", cli("--graph", text="นอร์ฟอล์ก"))
        self.assertIn("\tnorfolk\tthai-written\t", cli("--conventions", "default,thai-written", "--graph", text="นอร์ฟอล์ก"))

    def test_syriac_word_points_take_priority(self) -> None:
        selected = ("--conventions", "syriac-common")
        self.assertEqual(cli(*selected, text="ܫܠܡܐ"), "ܫܠܡܐ\x1fshlama\n")
        self.assertEqual(cli(*selected, text="ܫܠܳܡܳܐ"), "ܫܠܡܐ\x1fshlomo\n")
        self.assertIn("malka", cli(*selected, "--graph", text="ܡܠܟܐ"))

    def test_hebrew_variant_shares_only_identical_readings(self) -> None:
        graph = cli("--graph", text="שלום שר")
        self.assertIn("shalom\thebrew-common, hebrew-variant\tstyle=3", graph)
        self.assertIn("sar\thebrew-common\tstyle=4", graph)
        self.assertIn("shar\thebrew-variant\tstyle=5", graph)
        self.assertNotIn("hebrew-common", cli("--conventions", "hebrew-variant", "--graph", text="שלום"))
        self.assertNotIn("hebrew-variant", cli("--conventions", "hebrew-common", "--graph", text="שלום"))
        self.assertIn("sharim shalom", cli("--segments", text="שרים שלום"))
        self.assertIn("shalom bob", cli("--segments", text="שלום בוב"))

    def test_hebrew_common_variants(self) -> None:
        for source, first, second in (("שר", "sar", "shar"), ("בסוף", "besof", "basof"), ("לה", "la", "lah"),
                                      ("בוב", "buv", "bob"), ("שלום", "shalom", "shalom"), ("שָׁר", "shar", "shar")):
            with self.subTest(source=source):
                for name, expected in (("hebrew-common", first), ("hebrew-variant", second)):
                    actual = cli("--conventions", name, text=source).strip().split("\x1f")
                    self.assertEqual(actual[1:], [expected])
                    self.assertIn(expected, cli("--conventions", name, "--graph", text=source))
                self.assertIn(second, cli(text=source).strip().split("\x1f"))

    def test_catalogue_readings(self) -> None:
        for convention, text, spelling in (("arabic-catalogue", "كتاب العين", "kitab al ayn"),
                                            ("arabic-catalogue", "شاهنامه", "sahnama"),
                                            ("arabic-catalogue", "شَمْس", "sams"),
                                            ("hebrew-catalogue", "שלום", "salom"),
                                            ("hebrew-catalogue", "שָׁלוֹם", "salom")):
            with self.subTest(text=text):
                selected = ("--conventions", convention)
                self.assertEqual(cli(*selected, text=text).strip().split("\x1f")[1:], [spelling])
                self.assertIn(spelling.split()[-1], cli(*selected, "--graph", text=text))
        self.assertNotIn("sahnama", cli(text="شاهنامه"))
        self.assertNotIn("salom", cli(text="שלום"))

    def test_thaana_names(self) -> None:
        for text, male, short in (("މާލެ", "maale", "male"), ("ޓޯކިޔޯ", "toakiyoa", "tokiyo"),
                                  ("އިބްރާހީމް", "ibraaheem", "ibrahim"), ("ބައްތި", "bahthi", "batti"),
                                  ("ދިވެހި", "dhivehi", "divehi"), ("އައްޕަ", "appa", "appa")):
            with self.subTest(text=text):
                self.assertEqual(cli(text=text).splitlines()[0].split("\x1f")[1:], list(dict.fromkeys([male, short])))
                self.assertEqual(cli("--conventions", "thaana-male", text=text).split("\x1f")[1].strip(), male)
                selected = cli("--conventions", "thaana-short", text=text)
                self.assertEqual(selected.splitlines()[0].split("\x1f")[1:], [short])
                self.assertIn(short, cli("--conventions", "default,thaana-short", "--graph", text=text))

    def test_cli_chooses_conventions(self) -> None:
        self.assertEqual(cli("--conventions", "pt", text="Müller"), "muller\x1fmiller\n")
        self.assertEqual(cli("--conventions", "latin-german,ja", "--segments", text="Müller"), "muller\x1fmueller\n")
        self.assertNotEqual(cli("--conventions", "pt", "--signature"), cli("--signature"))
        self.assertEqual(cli("--conventions", "default", "--signature"), cli("--signature"))
        self.assertEqual(cli("--conventions", "default,pt", text="Müller"), cli(text="Müller"))
        self.assertEqual(cli("--conventions", "pt,default", text="Müller"), cli(text="Müller"))
        self.assertIn("mueller", cli("--conventions", "all", text="Müller"))
        listed = [line.split()[0] for line in cli("--list-conventions").splitlines()]
        self.assertIn("latin-u-as-i", listed)
        refused = subprocess.run([ROOT / "build/fold-cli", "--conventions", "pt,klingon"], input="", text=True,
                                 capture_output=True, check=False)
        self.assertEqual(refused.returncode, 2)
        self.assertIn("klingon", refused.stderr)
        with self.assertRaises(subprocess.CalledProcessError):
            cli("--census", "--conventions", "de")


if __name__ == "__main__":
    unittest.main()

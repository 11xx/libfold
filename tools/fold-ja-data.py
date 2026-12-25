#!/usr/bin/env python3
"""Check-only validator for authored Japanese folding tables.

`check` validates the pure-Unlicense/CC0 Japanese tables under `data/tables/ja/`:
  - `kanji.tsv`: `kanji<TAB>reading<TAB>alternate<TAB>standalone` (4 columns)
  - `okurigana.tsv`: `stem<TAB>okurigana<TAB>reading[<TAB>alternate]` (3 or 4 columns)
  - `words.tsv`: `key<TAB>reading[<TAB>alternate]` (2 or 3 columns)
  - `names.tsv`: `key<TAB>reading[<TAB>alternate]` (2 or 3 columns)

Structural checks always run, including under `--offline`. When reference
archives (`kanjidic2.xml.gz`, `JMdict_e.gz`, `JMnedict.xml.gz`) are cached
under `$XDG_CACHE_HOME/fold-tools/` (`~/.cache/fold-tools/` by default),
readings are attested against those references without copying any data into
the repository. Reviewed exceptions live in `tools/fold-ja-reviewed.tsv`.

Usage: tools/fold-ja-data.py check [--ja-dir DIR] [--reviewed FILE]
                                   [--cache-dir DIR] [--offline] [--fetch]
"""

from __future__ import annotations

import argparse
import gzip
import importlib.util
import os
import pathlib
import sys
import tempfile
import unicodedata
import urllib.error
import urllib.request
import xml.etree.ElementTree as ET
from collections import defaultdict

ROOT = pathlib.Path(__file__).resolve().parent.parent
DEFAULT_JA_DIR = ROOT / "data" / "tables" / "ja"
DEFAULT_REVIEWED_FILE = ROOT / "tools" / "fold-ja-reviewed.tsv"
TOOLS_CACHE = pathlib.Path(os.environ.get("XDG_CACHE_HOME") or pathlib.Path.home() / ".cache") / "fold-tools"

EDRDG_BASE_URL = "http://ftp.edrdg.org/pub/Nihongo/"
EDRDG_FILES = {
    "kanjidic2": "kanjidic2.xml.gz",
    "jmdict": "JMdict_e.gz",
    "jmnedict": "JMnedict.xml.gz",
}

if "foldgen" not in sys.modules:
    _foldgen_spec = importlib.util.spec_from_file_location("foldgen", ROOT / "tools" / "foldgen.py")
    _foldgen = importlib.util.module_from_spec(_foldgen_spec)
    sys.modules["foldgen"] = _foldgen
    _foldgen_spec.loader.exec_module(_foldgen)
foldgen = sys.modules["foldgen"]
IDEOGRAPH_BLOCKS = foldgen.UNIFIED_HAN_RANGES

LEADING_FORBIDDEN_KANA = frozenset("ぁぃぅぇぉゃゅょゎっゕゖ")
PARTICLES = (
    "の", "に", "を", "は", "が", "と", "で", "も", "へ", "や",
    "から", "まで", "より", "だけ", "ほど", "くらい",
)

# Godan verb dictionary ending -> valid inflected stem endings (mizenkei,
# ren'youkei, shushikei, kateikei, meireikei, volitional, onbin).
GODAN_ENDINGS: dict[str, tuple[str, ...]] = {
    "う": ("わ", "い", "う", "え", "お", "っ"),
    "く": ("か", "き", "く", "け", "こ", "い", "っ"),
    "ぐ": ("が", "ぎ", "ぐ", "げ", "ご", "い"),
    "す": ("さ", "し", "す", "せ", "そ"),
    "つ": ("た", "ち", "つ", "て", "と", "っ"),
    "ぬ": ("な", "に", "ぬ", "ね", "の", "ん"),
    "ぶ": ("ば", "び", "ぶ", "べ", "ぼ", "ん"),
    "む": ("ま", "み", "む", "め", "も", "ん"),
    "る": ("ら", "り", "る", "れ", "ろ", "っ"),
}

# Suffixes that can follow a Godan/Ichidan verb stem or i-adjective stem.
VERB_CONTINUATIONS = (
    "", "な", "ない", "なく", "なか", "なかっ", "ず", "ぬ", "ん",
    "ま", "ます", "まし", "ませ", "て", "た", "で", "だ", "たっ", "だっ",
    "れ", "れる", "られ", "られる", "せ", "せる", "させ", "させる",
    "う", "よう", "ば", "ろ", "よ", "たい", "たく", "たかっ", "そう",
    "すぎ", "やす", "にく", "つつ", "なが", "ながら", "おり", "おる",
    "ち", "ちゃ", "じゃ", "ちゃう", "じゃう", "ちま", "じま",
)
I_ADJ_ENDINGS = (
    "い", "く", "くっ", "くて", "くな", "くない", "か", "かっ", "かった",
    "け", "けれ", "ければ", "さ", "み", "そう", "げ", "すぎ",
)
NA_ADJ_ENDINGS = ("な", "に", "だ", "で", "さ", "そう", "すぎ")


def is_unified_han(ch: str) -> bool:
    return foldgen.is_unified_han(ch, IDEOGRAPH_BLOCKS)


def is_jis_kanji(ch: str) -> bool:
    """Return True if a Unified Han scalar is in JIS X 0213:2004 (rejects Mainland-only forms)."""
    try:
        ch.encode("euc_jis_2004")
        return True
    except UnicodeEncodeError:
        return False


def is_hiragana_char(ch: str) -> bool:
    cp = ord(ch)
    return 0x3041 <= cp <= 0x3096


def is_katakana_char(ch: str) -> bool:
    cp = ord(ch)
    return 0x30A1 <= cp <= 0x30FA


def is_pure_hiragana(text: str) -> bool:
    return bool(text) and all(is_hiragana_char(ch) for ch in text)


def is_valid_reading(text: str) -> bool:
    return is_pure_hiragana(text) and text[0] not in LEADING_FORBIDDEN_KANA


def is_valid_key_char(ch: str) -> bool:
    return (
        is_unified_han(ch)
        or ch == "\u3005"
        or is_hiragana_char(ch)
        or is_katakana_char(ch)
        or ch == "\u30fc"
    )


def katakana_to_hiragana(text: str) -> str:
    """Convert Katakana U+30A1..U+30F6 to Hiragana U+3041..U+3096."""
    out = []
    for ch in text:
        cp = ord(ch)
        if 0x30A1 <= cp <= 0x30F6:
            out.append(chr(cp - 0x60))
        else:
            out.append(ch)
    return "".join(out)


def expand_choonpu_hiragana(text: str) -> str:
    """Convert katakana to hiragana and resolve prolonged sound mark into vowel."""
    hira = katakana_to_hiragana(text)
    if "\u30fc" not in hira:
        return hira
    vowel_a = frozenset("あかさたなはまやらわがざだばぱぁゃゎ")
    vowel_i = frozenset("いきしちにひみりぎじぢびぴぃ")
    vowel_u = frozenset("うくすつぬふむゆるぐずづぶぷぅゅ")
    vowel_e = frozenset("えけせてねへめれげぜでべぺぇ")
    vowel_o = frozenset("おこそとのほもよろをごぞどぼぽぉょ")
    out: list[str] = []
    for ch in hira:
        if ch == "\u30fc" and out:
            prev = out[-1]
            if prev in vowel_a:
                out.append("あ")
            elif prev in vowel_i:
                out.append("い")
            elif prev in vowel_u:
                out.append("う")
            elif prev in vowel_e:
                out.append("え")
            elif prev in vowel_o:
                out.append("う")
            else:
                out.append(ch)
        else:
            out.append(ch)
    return "".join(out)


def is_particle_prefix(okurigana: str) -> list[str]:
    """Return all particles of which `okurigana` is a prefix."""
    return [p for p in PARTICLES if p.startswith(okurigana)]


def clean_tsv(value: str) -> str:
    return value.replace("\t", "\\t").replace("\r", "\\r").replace("\n", "\\n")


def read_reviewed(path: pathlib.Path) -> set[tuple[str, str, str, str]]:
    """Load exact finding suppression keys from a 5-column reviewed TSV."""
    reviewed: set[tuple[str, str, str, str]] = set()
    if not path.exists():
        return reviewed
    for row_number, raw_line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        if not raw_line.strip() or raw_line.lstrip().startswith("#"):
            continue
        fields = raw_line.split("\t")
        if len(fields) != 5:
            raise ValueError(f"{path}:{row_number}: expected five tab-separated columns")
        reviewed.add((fields[0], fields[1], fields[2], fields[3]))
    return reviewed


def iter_tsv_lines(path: pathlib.Path):
    """Yield (line_number, raw_line, fields) for non-comment, non-blank rows."""
    for line_number, raw in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        line = raw.rstrip("\r\n")
        if not line.strip() or line.lstrip().startswith("#"):
            continue
        yield line_number, line, line.split("\t")


def fetch_edrdg_archives(cache_dir: pathlib.Path) -> tuple[bool, list[str]]:
    """Download missing EDRDG reference archives atomically into cache_dir."""
    cache_dir.mkdir(parents=True, exist_ok=True)
    errors: list[str] = []
    for key, filename in EDRDG_FILES.items():
        dest = cache_dir / filename
        if dest.exists() and dest.stat().st_size > 0:
            continue
        url = EDRDG_BASE_URL + filename
        staged: pathlib.Path | None = None
        try:
            with tempfile.NamedTemporaryFile(dir=cache_dir, prefix=f".{filename}-", delete=False) as tmp:
                staged = pathlib.Path(tmp.name)
            req = urllib.request.Request(url, headers={"User-Agent": "libfold-ja-checker/1.0"})
            with urllib.request.urlopen(req, timeout=30) as resp, staged.open("wb") as out:
                while True:
                    chunk = resp.read(65536)
                    if not chunk:
                        break
                    out.write(chunk)
            staged.replace(dest)
            staged = None
        except (urllib.error.URLError, OSError, TimeoutError) as exc:
            errors.append(f"{key} ({url}): {exc}")
        finally:
            if staged is not None:
                staged.unlink(missing_ok=True)
    return not errors, errors


def load_kanjidic2(path: pathlib.Path) -> tuple[dict[str, set[str]], dict[str, set[tuple[str, str]]]]:
    """Parse KANJIDIC2 into (char -> attested readings, char -> dotted (stem, tail) kun pairs)."""
    readings: dict[str, set[str]] = defaultdict(set)
    dotted_kun: dict[str, set[tuple[str, str]]] = defaultdict(set)
    with gzip.open(path, "rb") as stream:
        for _, elem in ET.iterparse(stream, events=("end",)):
            if elem.tag != "character":
                continue
            lit_el = elem.find("literal")
            if lit_el is not None and lit_el.text:
                ch = lit_el.text
                for r_el in elem.findall(".//reading"):
                    rtype = r_el.attrib.get("r_type")
                    if rtype not in ("ja_on", "ja_kun") or not r_el.text:
                        continue
                    norm = katakana_to_hiragana(r_el.text.strip()).strip("-")
                    if not norm:
                        continue
                    if "." in norm:
                        stem_part, tail_part = norm.split(".", 1)
                        tail_clean = tail_part.replace(".", "")
                        if stem_part:
                            readings[ch].add(stem_part)
                            dotted_kun[ch].add((stem_part, tail_clean))
                        full = stem_part + tail_clean
                        if full:
                            readings[ch].add(full)
                    else:
                        readings[ch].add(norm)
            elem.clear()
    return readings, dotted_kun


def load_jmdict_pairs(path: pathlib.Path) -> tuple[dict[str, set[str]], dict[str, list[tuple[str, str]]]]:
    """Parse JMdict or JMnedict XML.gz into keb -> set of hiragana readings, plus prefix index."""
    by_key: dict[str, set[str]] = defaultdict(set)
    by_han_prefix: dict[str, list[tuple[str, str]]] = defaultdict(list)
    with gzip.open(path, "rb") as stream:
        for _, elem in ET.iterparse(stream, events=("end",)):
            if elem.tag != "entry":
                continue
            kebs = [el.text for el in elem.findall("k_ele/keb") if el.text]
            if kebs:
                for r_ele in elem.findall("r_ele"):
                    reb_el = r_ele.find("reb")
                    if reb_el is None or not reb_el.text:
                        continue
                    raw_reb = reb_el.text
                    norm_rebs = {katakana_to_hiragana(raw_reb)}
                    if "\u30fc" in raw_reb:
                        norm_rebs.add(expand_choonpu_hiragana(raw_reb))
                    restrs = [el.text for el in r_ele.findall("re_restr") if el.text]
                    targets = restrs if restrs else kebs
                    for keb in targets:
                        for reb in norm_rebs:
                            by_key[keb].add(reb)
                            # Index leading Han prefix for okurigana attestation.
                            han_len = 0
                            while han_len < len(keb) and is_unified_han(keb[han_len]):
                                han_len += 1
                            if 0 < han_len < len(keb) and is_pure_hiragana(keb[han_len:]):
                                by_han_prefix[keb[:han_len]].append((keb[han_len:], reb))
            elem.clear()
    return by_key, by_han_prefix


def inflection_matches_tail(dict_tail: str, okurigana: str) -> bool:
    """Return True if `okurigana` is a valid inflectional prefix of `dict_tail`."""
    if not dict_tail or not okurigana:
        return False
    if dict_tail.startswith(okurigana):
        return True
    # i-adjective (e.g. dict_tail = "しい" or "い", okurigana = "しく", "しかっ", "く", "かっ")
    if dict_tail.endswith("い"):
        prefix = dict_tail[:-1]
        if okurigana.startswith(prefix):
            rem = okurigana[len(prefix):]
            if any(end.startswith(rem) or rem.startswith(end) for end in I_ADJ_ENDINGS if rem):
                return True
    # na-adjective dictionary forms ending in な or plain
    if dict_tail.endswith("な"):
        prefix = dict_tail[:-1]
        if okurigana.startswith(prefix):
            rem = okurigana[len(prefix):]
            if any(end.startswith(rem) for end in NA_ADJ_ENDINGS if rem):
                return True
    # Ichidan verb ending in る (e.g. dict_tail = "きる", "まれる", "える", "ける", "る")
    if dict_tail.endswith("る"):
        stem = dict_tail[:-1]
        if okurigana.startswith(stem):
            rem = okurigana[len(stem):]
            if rem == "" or any(c.startswith(rem) or (c and rem.startswith(c)) for c in VERB_CONTINUATIONS):
                return True
    # Godan verb ending in う/く/ぐ/す/つ/ぬ/ぶ/む/る
    last = dict_tail[-1]
    if last in GODAN_ENDINGS:
        prefix = dict_tail[:-1]
        if okurigana.startswith(prefix):
            rem = okurigana[len(prefix):]
            if rem:
                for row_kana in GODAN_ENDINGS[last]:
                    if rem == row_kana:
                        return True
                    if rem.startswith(row_kana):
                        tail_after = rem[len(row_kana):]
                        if any(
                            c.startswith(tail_after) or (c and tail_after.startswith(c))
                            for c in VERB_CONTINUATIONS
                            if c
                        ):
                            return True
    return False


def attest_okurigana_reading(
    stem: str,
    okurigana: str,
    reading: str,
    dotted_kun: dict[str, set[tuple[str, str]]],
    jmdict_prefixes: dict[str, list[tuple[str, str]]],
) -> bool:
    """Return True if (stem, okurigana, reading) is attested by KANJIDIC2 or JMdict."""
    stem_reading = reading[: len(reading) - len(okurigana)]
    # 1. KANJIDIC2 dotted ja_kun for single-kanji stems.
    if len(stem) == 1 and stem in dotted_kun:
        for kun_stem, kun_tail in dotted_kun[stem]:
            if kun_stem == stem_reading and inflection_matches_tail(kun_tail, okurigana):
                return True
            # K-hen irregular verb 来る (く.る -> き/こ stems).
            if kun_stem == "く" and kun_tail == "る" and stem_reading in ("き", "こ"):
                if inflection_matches_tail("る", okurigana):
                    return True
    # 2. JMdict entries starting with the same Han stem.
    for dict_tail, dict_reb in jmdict_prefixes.get(stem, ()):
        if dict_reb.endswith(dict_tail) and len(dict_reb) > len(dict_tail):
            dict_stem_reading = dict_reb[: len(dict_reb) - len(dict_tail)]
            if dict_stem_reading == stem_reading and inflection_matches_tail(dict_tail, okurigana):
                return True
            if dict_stem_reading == "く" and dict_tail == "る" and stem_reading in ("き", "こ"):
                if inflection_matches_tail("る", okurigana):
                    return True
        if dict_tail.startswith(okurigana) and dict_reb.startswith(reading):
            return True
    return False


def validate_field_basics(
    findings: list[tuple[str, int, str, str, str, str]],
    filename: str,
    line_number: int,
    key: str,
    fields: list[str],
) -> bool:
    """Check NFC UTF-8, byte length <= 255, and no stray outer spaces."""
    ok = True
    for idx, field in enumerate(fields):
        if field != unicodedata.normalize("NFC", field):
            findings.append((filename, line_number, key, "nfc", clean_tsv(field), "NFC"))
            ok = False
        if len(field.encode("utf-8")) > 255:
            findings.append((filename, line_number, key, "length", str(len(field.encode("utf-8"))), "<=255"))
            ok = False
        if field != field.strip():
            findings.append((filename, line_number, key, "whitespace", f"col{idx + 1}:{clean_tsv(field)}", "trimmed"))
            ok = False
    return ok


def check_tables(
    ja_dir: pathlib.Path,
    *,
    reviewed_path: pathlib.Path | None = None,
    cache_dir: pathlib.Path = TOOLS_CACHE,
    offline: bool = False,
    fetch: bool = False,
) -> tuple[list[tuple[str, int, str, str, str, str]], dict[str, int], list[str]]:
    """Run structural and optional EDRDG dictionary attestation checks.

    Returns (active_findings, stats, notes).
    Each finding is (filename, line_number, key, kind, ours, reference).
    """
    findings: list[tuple[str, int, str, str, str, str]] = []
    notes: list[str] = []
    stats: dict[str, int] = {"kanji": 0, "standalone": 0, "okurigana": 0, "words": 0, "names": 0, "suppressed": 0}

    reviewed = read_reviewed(reviewed_path) if reviewed_path is not None else set()

    kanji_path = ja_dir / "kanji.tsv"
    oku_path = ja_dir / "okurigana.tsv"
    words_path = ja_dir / "words.tsv"
    names_path = ja_dir / "names.tsv"

    for p in (kanji_path, oku_path, words_path, names_path):
        if not p.exists():
            findings.append((p.name, 0, p.name, "missing-file", "", str(p)))

    standalone_kanji: set[str] = set()
    kanji_rows: list[tuple[int, str, str, str, str]] = []
    oku_rows: list[tuple[int, str, str, str, str]] = []
    word_rows: list[tuple[int, str, str, str]] = []
    name_rows: list[tuple[int, str, str, str]] = []

    # 1. kanji.tsv: strictly 4 columns: kanji<TAB>reading<TAB>alternate<TAB>standalone
    if kanji_path.exists():
        seen_kanji: dict[str, int] = {}
        for line_number, _, fields in iter_tsv_lines(kanji_path):
            if len(fields) != 4:
                findings.append(("kanji.tsv", line_number, fields[0] if fields else "", "format", str(len(fields)), "4"))
                continue
            kanji, reading, alternate, standalone = fields
            validate_field_basics(findings, "kanji.tsv", line_number, kanji, fields)
            if len(kanji) != 1 or not is_unified_han(kanji):
                findings.append(("kanji.tsv", line_number, kanji, "kanji-key", clean_tsv(kanji), "1 Unified Han"))
            elif not is_jis_kanji(kanji):
                findings.append(("kanji.tsv", line_number, kanji, "non-jis", kanji, "JIS X 0213"))
            if kanji in seen_kanji:
                findings.append(("kanji.tsv", line_number, kanji, "duplicate", kanji, f"line {seen_kanji[kanji]}"))
            else:
                seen_kanji[kanji] = line_number
            if not is_valid_reading(reading):
                findings.append(("kanji.tsv", line_number, kanji, "reading", clean_tsv(reading), "hiragana"))
            if alternate:
                if not is_valid_reading(alternate):
                    findings.append(("kanji.tsv", line_number, kanji, "alternate", clean_tsv(alternate), "hiragana"))
                elif alternate == reading:
                    findings.append(("kanji.tsv", line_number, kanji, "alternate-same", alternate, reading))
            if standalone not in ("", "1"):
                findings.append(("kanji.tsv", line_number, kanji, "standalone", clean_tsv(standalone), "'' or '1'"))
            if standalone == "1":
                standalone_kanji.add(kanji)
            kanji_rows.append((line_number, kanji, reading, alternate, standalone))
        stats["kanji"] = len(kanji_rows)
        stats["standalone"] = len(standalone_kanji)

    # 2. okurigana.tsv: 3 or 4 columns: stem<TAB>okurigana<TAB>reading[<TAB>alternate]
    if oku_path.exists():
        seen_oku: dict[tuple[str, str], int] = {}
        for line_number, _, fields in iter_tsv_lines(oku_path):
            if len(fields) not in (3, 4):
                findings.append(("okurigana.tsv", line_number, fields[0] if fields else "", "format", str(len(fields)), "3 or 4"))
                continue
            stem, okurigana, reading = fields[0], fields[1], fields[2]
            alternate = fields[3] if len(fields) == 4 else ""
            row_key = f"{stem}+{okurigana}"
            validate_field_basics(findings, "okurigana.tsv", line_number, row_key, fields)
            if not stem or not all(is_unified_han(ch) for ch in stem):
                findings.append(("okurigana.tsv", line_number, row_key, "stem", clean_tsv(stem), "Unified Han"))
            elif not all(is_jis_kanji(ch) for ch in stem):
                findings.append(("okurigana.tsv", line_number, row_key, "non-jis", stem, "JIS X 0213"))
            if not is_pure_hiragana(okurigana):
                findings.append(("okurigana.tsv", line_number, row_key, "okurigana", clean_tsv(okurigana), "hiragana"))
            if not is_valid_reading(reading):
                findings.append(("okurigana.tsv", line_number, row_key, "reading", clean_tsv(reading), "hiragana"))
            elif is_pure_hiragana(okurigana) and (not reading.endswith(okurigana) or len(reading) <= len(okurigana)):
                findings.append(("okurigana.tsv", line_number, row_key, "okurigana-suffix", reading, f"*+{okurigana}"))
            if alternate:
                if not is_valid_reading(alternate):
                    findings.append(("okurigana.tsv", line_number, row_key, "alternate", clean_tsv(alternate), "hiragana"))
                elif alternate == reading:
                    findings.append(("okurigana.tsv", line_number, row_key, "alternate-same", alternate, reading))
                elif is_pure_hiragana(okurigana) and (not alternate.endswith(okurigana) or len(alternate) <= len(okurigana)):
                    findings.append(("okurigana.tsv", line_number, row_key, "okurigana-suffix", alternate, f"*+{okurigana}"))
            pair = (stem, okurigana)
            if pair in seen_oku:
                findings.append(("okurigana.tsv", line_number, row_key, "duplicate", row_key, f"line {seen_oku[pair]}"))
            else:
                seen_oku[pair] = line_number
            if stem in standalone_kanji and is_pure_hiragana(okurigana):
                collisions = is_particle_prefix(okurigana)
                if collisions:
                    findings.append((
                        "okurigana.tsv",
                        line_number,
                        row_key,
                        "particle-collision",
                        okurigana,
                        ",".join(collisions),
                    ))
            oku_rows.append((line_number, stem, okurigana, reading, alternate))
        stats["okurigana"] = len(oku_rows)

    # 3. words.tsv and names.tsv: 2 or 3 columns: key<TAB>reading[<TAB>alternate]
    for filename, path, bucket in (("words.tsv", words_path, word_rows), ("names.tsv", names_path, name_rows)):
        if not path.exists():
            continue
        seen_keys: dict[str, int] = {}
        for line_number, _, fields in iter_tsv_lines(path):
            if len(fields) not in (2, 3):
                findings.append((filename, line_number, fields[0] if fields else "", "format", str(len(fields)), "2 or 3"))
                continue
            key, reading = fields[0], fields[1]
            alternate = fields[2] if len(fields) == 3 else ""
            validate_field_basics(findings, filename, line_number, key, fields)
            if not key or not all(is_valid_key_char(ch) for ch in key):
                findings.append((filename, line_number, key, "key", clean_tsv(key), "Han/Kana"))
            elif len(key) < 2:
                findings.append((filename, line_number, key, "key-length", clean_tsv(key), ">=2"))
            if key in seen_keys:
                findings.append((filename, line_number, key, "duplicate", key, f"line {seen_keys[key]}"))
            else:
                seen_keys[key] = line_number
            if not is_valid_reading(reading):
                findings.append((filename, line_number, key, "reading", clean_tsv(reading), "hiragana"))
            if alternate:
                if not is_valid_reading(alternate):
                    findings.append((filename, line_number, key, "alternate", clean_tsv(alternate), "hiragana"))
                elif alternate == reading:
                    findings.append((filename, line_number, key, "alternate-same", alternate, reading))
            bucket.append((line_number, key, reading, alternate))
        stats["words" if filename == "words.tsv" else "names"] = len(bucket)

    # 4. Optional EDRDG reference attestation (strictly check-only).
    if not offline:
        if fetch:
            ok, fetch_errors = fetch_edrdg_archives(cache_dir)
            if not ok:
                for err in fetch_errors:
                    notes.append(f"fetch-warning: {err}")

        kanjidic_path = cache_dir / EDRDG_FILES["kanjidic2"]
        jmdict_path = cache_dir / EDRDG_FILES["jmdict"]
        jmnedict_path = cache_dir / EDRDG_FILES["jmnedict"]

        kanji_ref: dict[str, set[str]] = {}
        dotted_kun: dict[str, set[tuple[str, str]]] = {}
        if kanjidic_path.exists():
            kanji_ref, dotted_kun = load_kanjidic2(kanjidic_path)
            notes.append(f"attested kanji against {kanjidic_path}")
            for line_number, kanji, reading, alternate, _ in kanji_rows:
                ref_set = kanji_ref.get(kanji, set())
                if reading and is_valid_reading(reading) and reading not in ref_set:
                    findings.append(("kanji.tsv", line_number, kanji, "unattested-kanji", reading, "kanjidic2"))
                if alternate and is_valid_reading(alternate) and alternate not in ref_set:
                    findings.append(("kanji.tsv", line_number, kanji, "unattested-kanji", alternate, "kanjidic2"))
        else:
            notes.append(f"skipped kanjidic2 attestation (missing {kanjidic_path})")

        jmdict_keys: dict[str, set[str]] = {}
        jmdict_prefixes: dict[str, list[tuple[str, str]]] = {}
        if jmdict_path.exists():
            jmdict_keys, jmdict_prefixes = load_jmdict_pairs(jmdict_path)
            notes.append(f"attested words/okurigana against {jmdict_path}")
        else:
            notes.append(f"skipped jmdict attestation (missing {jmdict_path})")

        jmnedict_keys: dict[str, set[str]] = {}
        if jmnedict_path.exists():
            jmnedict_keys, _ = load_jmdict_pairs(jmnedict_path)
            notes.append(f"attested names against {jmnedict_path}")
        else:
            notes.append(f"skipped jmnedict attestation (missing {jmnedict_path})")

        if kanjidic_path.exists() or jmdict_path.exists():
            for line_number, stem, okurigana, reading, alternate in oku_rows:
                row_key = f"{stem}+{okurigana}"
                if is_valid_reading(reading) and reading.endswith(okurigana) and len(reading) > len(okurigana):
                    if not attest_okurigana_reading(stem, okurigana, reading, dotted_kun, jmdict_prefixes):
                        findings.append(("okurigana.tsv", line_number, row_key, "unattested-okurigana", reading, "kanjidic2+jmdict"))
                if alternate and is_valid_reading(alternate) and alternate.endswith(okurigana) and len(alternate) > len(okurigana):
                    if not attest_okurigana_reading(stem, okurigana, alternate, dotted_kun, jmdict_prefixes):
                        findings.append(("okurigana.tsv", line_number, row_key, "unattested-okurigana", alternate, "kanjidic2+jmdict"))

        if jmdict_path.exists() or jmnedict_path.exists():
            for line_number, key, reading, alternate in word_rows:
                ref_set = jmdict_keys.get(key, set()) | jmnedict_keys.get(key, set())
                if is_valid_reading(reading) and reading not in ref_set:
                    findings.append(("words.tsv", line_number, key, "unattested-word", reading, "jmdict+jmnedict"))
                if alternate and is_valid_reading(alternate) and alternate not in ref_set:
                    findings.append(("words.tsv", line_number, key, "unattested-word", alternate, "jmdict+jmnedict"))
            for line_number, key, reading, alternate in name_rows:
                # Pure-kana keys self-attest when their reading matches katakana->hiragana.
                if all(not is_unified_han(ch) for ch in key):
                    hira_key = expand_choonpu_hiragana(key)
                    if reading == hira_key and not alternate:
                        continue
                ref_set = jmnedict_keys.get(key, set()) | jmdict_keys.get(key, set())
                if is_valid_reading(reading) and reading not in ref_set:
                    findings.append(("names.tsv", line_number, key, "unattested-name", reading, "jmnedict+jmdict"))
                if alternate and is_valid_reading(alternate) and alternate not in ref_set:
                    findings.append(("names.tsv", line_number, key, "unattested-name", alternate, "jmnedict+jmdict"))

    # Apply reviewed suppressions strictly to dictionary-attestation findings.
    suppressed = 0
    active: list[tuple[str, int, str, str, str, str]] = []
    for item in findings:
        _, _, key, kind, ours, ref = item
        if kind.startswith("unattested-") and (key, kind, ours, ref) in reviewed:
            suppressed += 1
            continue
        active.append(item)
    stats["suppressed"] = suppressed
    return active, stats, notes


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Check-only validator for Japanese fold tables.")
    sub = parser.add_subparsers(dest="command", required=True)
    chk = sub.add_parser("check", help="Validate data/tables/ja/*.tsv structurally and against cached EDRDG XMLs.")
    chk.add_argument("--ja-dir", type=pathlib.Path, default=DEFAULT_JA_DIR, help="Directory containing ja/*.tsv.")
    chk.add_argument("--reviewed", type=pathlib.Path, default=DEFAULT_REVIEWED_FILE, help="Reviewed exceptions TSV.")
    chk.add_argument("--cache-dir", type=pathlib.Path, default=TOOLS_CACHE, help="EDRDG reference cache directory.")
    chk.add_argument("--offline", action="store_true", help="Skip EDRDG dictionary attestation and network access.")
    chk.add_argument("--fetch", action="store_true", help="Download missing EDRDG archives into cache-dir.")

    args = parser.parse_args(argv)
    if args.command != "check":
        parser.error(f"unsupported subcommand: {args.command}")

    findings, stats, notes = check_tables(
        args.ja_dir,
        reviewed_path=args.reviewed,
        cache_dir=args.cache_dir,
        offline=args.offline,
        fetch=args.fetch,
    )
    for note in notes:
        print(f"# {note}", file=sys.stderr)
    print(
        f"# checked kanji={stats['kanji']} (standalone={stats['standalone']}) "
        f"okurigana={stats['okurigana']} words={stats['words']} names={stats['names']} "
        f"suppressed={stats['suppressed']} findings={len(findings)}",
        file=sys.stderr,
    )
    for filename, line_number, key, kind, ours, ref in findings:
        print(f"{filename}:{line_number}\t{key}\t{kind}\t{ours}\t{ref}")
    return 1 if findings else 0


if __name__ == "__main__":
    raise SystemExit(main())

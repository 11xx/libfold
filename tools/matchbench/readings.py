"""The reading systems in the match test: each turns a spelling into Latin letters, some in several ways.

libfold reads through build/fold-cli. The others are optional packages, pinned in requirements.txt.
Every system passes through the same clean-up, so none gains from punctuation or accents.
"""

import re
import subprocess
import unicodedata
from collections.abc import Callable, Iterable
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
CLI = ROOT / "build" / "fold-cli"

UROMAN_CODES = {
    "ru": "rus", "uk": "ukr", "be": "bel", "bg": "bul", "sr": "srp", "el": "ell", "hy": "hye", "ka": "kat",
    "ar": "ara", "fa": "fas", "he": "heb", "hi": "hin", "bn": "ben", "ta": "tam", "te": "tel", "th": "tha",
    "zh": "zho", "ja": "jpn", "ko": "kor", "de": "deu", "tr": "tur", "vi": "vie", "lt": "lit", "pl": "pol",
}  # fmt: skip

APOSTROPHES = "'\u2019\u02bc\u02bb`\u02b9\u02ba"
Reader = Callable[[str, list[str]], list[list[str]]]


def words(text: str) -> str:
    """Lower-case a to z, one space between words, or nothing if a letter is left unread."""
    text = unicodedata.normalize("NFKD", text.casefold())
    text = "".join(ch for ch in text if not unicodedata.combining(ch))
    text = re.sub(f"[{APOSTROPHES}]", "", text)
    if re.search(r"[^\W\d_a-z]", text):
        return ""
    return " ".join(re.findall("[a-z]+", text))


def distinct(readings: Iterable[str]) -> list[str]:
    return [reading for reading in dict.fromkeys(words(r) for r in readings) if reading]


def fold_cli(arguments: list[str], texts: list[str]) -> list[str]:
    run = subprocess.run([CLI, *arguments], input="\n".join(texts) + "\n", capture_output=True, text=True, check=True)
    lines = run.stdout.split("\n")[:-1]
    if len(lines) != len(texts):
        raise ValueError(f"fold-cli gave {len(lines)} lines for {len(texts)} texts")
    return lines


def libfold(arguments: Callable[[str], list[str]]) -> Reader:
    def read(lang: str, texts: list[str]) -> list[list[str]]:
        return [distinct(line.split("\x1f")) for line in fold_cli(arguments(lang), texts)]

    return read


def languages_known() -> set[str]:
    listing = subprocess.run([CLI, "--list-conventions"], capture_output=True, text=True, check=True).stdout
    return {code for codes in re.findall(r"\[([a-z ]+)\]$", listing, re.MULTILINE) for code in codes.split()}


def own(lang: str) -> list[str]:
    """The conventions of the language alone, or the primary fold for a language without any.

    Chinese and Japanese names cross over in the same characters, so each keeps the other's readings.
    """
    if lang in ("ja", "zh"):
        return ["--segments", "--conventions", "ja,zh"]
    return ["--segments", "--conventions", lang] if lang in languages_known() else ["--primary"]


def anyascii(_lang: str, texts: list[str]) -> list[list[str]]:
    from anyascii import anyascii as convert

    return [distinct([convert(text)]) for text in texts]


def icu(_lang: str, texts: list[str]) -> list[list[str]]:
    from icu import Transliterator

    convert = Transliterator.createInstance("Any-Latin; Latin-ASCII").transliterate
    return [distinct([convert(text)]) for text in texts]


def uroman_part(lang: str, texts: list[str]) -> list[list[str]]:
    import uroman as package

    convert = package.Uroman().romanize_string
    code = UROMAN_CODES.get(lang)
    return [distinct([convert(text, lcode=code)]) for text in texts]


def uroman(lang: str, texts: list[str]) -> list[list[str]]:
    """In four processes, since this rival takes hundreds of times longer than the others."""
    parts = [texts[i::4] for i in range(4)]
    with ProcessPoolExecutor(4) as pool:
        found = list(pool.map(uroman_part, [lang] * 4, parts))
    return [found[i % 4][i // 4] for i in range(len(texts))]


def sudachi(lang: str, texts: list[str]) -> list[list[str]]:
    """Sudachi for Japanese, and AnyAscii for the kana it gives and for every other language."""
    if lang != "ja":
        return anyascii(lang, texts)
    from sudachipy import dictionary, tokenizer

    tagger = dictionary.Dictionary().create()
    mode = tokenizer.Tokenizer.SplitMode.C
    kana = [" ".join(m.reading_form() or m.surface() for m in tagger.tokenize(text, mode)) for text in texts]
    return anyascii(lang, kana)


READERS: dict[str, Reader] = {
    "libfold": libfold(lambda _lang: ["--segments"]),
    "libfold-own": libfold(own),
    "libfold-primary": libfold(lambda _lang: ["--primary"]),
    "anyascii": anyascii,
    "icu": icu,
    "uroman": uroman,
    "sudachi": sudachi,
}


def sound_keys(readings: list[list[str]]) -> list[frozenset[str]]:
    """The 0.3.0 sound key of each whole reading, as an application would compare them."""
    joined = sorted({reading.replace(" ", "") for group in readings for reading in group})
    lines = fold_cli(["--tokens", "--sound"], joined)
    keys = {text: [t for t in line.split(" ") if t.startswith("~")] for text, line in zip(joined, lines, strict=True)}
    return [frozenset(key for r in group for key in keys[r.replace(" ", "")]) for group in readings]


def ten_lines(reading: str) -> str:
    """The simple rule to beat: merge letters that often trade places, drop doubles and all but a first vowel."""
    text = reading.replace(" ", "")
    for old, new in (("sch", "s"), ("sh", "s"), ("ch", "k"), ("kh", "k"), ("ph", "f"), ("th", "t"), ("x", "ks")):
        text = text.replace(old, new)
    text = text.translate(str.maketrans("cqgdbvwzjy", "kkktpffsii"))
    text = re.sub(r"(.)\1+", r"\1", text)
    return text[:1] + re.sub("[aeiouh]", "", text[1:])

#!/usr/bin/env python3
"""Collect one item per person, place, word or title, with its spelling in each language.

Reads the pinned archives of sources.json, none of which ships with libfold, and writes
items.tsv: item, kind, source, language, spelling. The same archives give the same bytes.
"""

import argparse
import gzip
import hashlib
import json
import re
import sys
import tarfile
import unicodedata
import urllib.request
from pathlib import Path

HERE = Path(__file__).resolve().parent

# language: the scripts a spelling in it may use, by the first word of the Unicode character name
LATIN = "en de fr es pt it nl sv pl cs hu ro lt tr vi id fi".split()
SCRIPTS = {lang: {"LATIN"} for lang in LATIN} | {
    "ru": {"CYRILLIC"},
    "uk": {"CYRILLIC"},
    "be": {"CYRILLIC"},
    "bg": {"CYRILLIC"},
    "sr": {"CYRILLIC"},
    "el": {"GREEK"},
    "hy": {"ARMENIAN"},
    "ka": {"GEORGIAN"},
    "ar": {"ARABIC"},
    "fa": {"ARABIC"},
    "he": {"HEBREW"},
    "hi": {"DEVANAGARI"},
    "bn": {"BENGALI"},
    "ta": {"TAMIL"},
    "te": {"TELUGU"},
    "th": {"THAI"},
    "zh": {"CJK"},
    "ja": {"CJK", "HIRAGANA", "KATAKANA", "KATAKANA-HIRAGANA"},
    "ko": {"HANGUL"},
}
# What someone types for a Chinese or Japanese spelling
TYPED = {"zh": "zh-Latn", "ja": "ja-Latn"}
SCRIPTS |= {typed: {"LATIN"} for typed in TYPED.values()}

LOCALES = {"zh": ["zh_CN", "zh-Hans", "zh_Hans"], "sr": ["sr", "sr-Cyrl"], "pt": ["pt", "pt_PT"]}

# Places with one of these are translated in some languages and written by sound in others.
GENERIC = re.compile(
    r"\b(north|south|east|west|northern|southern|eastern|western|central|upper|lower|new|old|great|grand|big|little|"
    r"saint|st|san|santa|sankt|islands?|isles?|river|lake|mount|mountains?|province|region|city|town|county|district|"
    r"state|territory|coast|cape|port|fort|bay|beach|springs?|falls|valley|hills?|park|point|field|harbou?r|bridge|"
    r"time|republic|federal|capital|municipality|airport|station|base|and|of|the|de|la|le|el|los|las|al)\b",
    re.IGNORECASE,
)


def archive(name: str, spec: dict, cache: Path, offline: bool) -> Path:
    path = cache / spec["url"].rsplit("/", 1)[1]
    if not path.exists():
        if offline:
            sys.exit(f"{path} is missing")
        print(f"downloading {spec['url']}", file=sys.stderr)
        part = path.with_name(path.name + ".part")
        with urllib.request.urlopen(spec["url"]) as response, part.open("wb") as out:
            while block := response.read(1 << 20):
                out.write(block)
        part.rename(path)
    with path.open("rb") as handle:
        if hashlib.file_digest(handle, "sha512").hexdigest() != spec["sha512"]:
            sys.exit(f"{path} is not the pinned {name} archive")
    return path


def members(path: Path, pattern: str) -> dict[str, bytes]:
    wanted = re.compile(pattern)
    found = {}
    with tarfile.open(path) as tar:
        for entry in tar:
            if entry.isfile() and (match := wanted.search(entry.name)):
                found["/".join(match.groups())] = tar.extractfile(entry).read()
    return found


ESCAPES = {"n": "\n", "t": "\t", "r": ""}


def unquote(text: str) -> str:
    return re.sub(r"\\(.)", lambda match: ESCAPES.get(match[1], match[1]), text.strip()[1:-1])


def read_po(data: bytes) -> list[tuple[str, str, str, str]]:
    """The translated entries of a gettext file: context, original, translation, comments."""
    entries = []
    for block in re.split(r"\n\s*\n", data.decode("utf-8", "replace")):
        fields: dict[str, str] = {}
        comments = []
        current = ""
        fuzzy = False
        for line in block.split("\n"):
            if line.startswith("#"):
                fuzzy |= line.startswith("#,") and "fuzzy" in line
                if line.startswith("#."):
                    comments.append(line[2:].strip())
                continue
            match = re.match(r'(msgctxt|msgid_plural|msgid|msgstr)(\[\d+\])?\s+(".*")\s*$', line)
            if match:
                current = match[1] + (match[2] or "")
                fields[current] = unquote(match[3])
            elif line.startswith('"') and current:
                fields[current] += unquote(line)
        if not fuzzy and fields.get("msgid") and fields.get("msgstr"):
            entries.append((fields.get("msgctxt", ""), fields["msgid"], fields["msgstr"], "\n".join(comments)))
    return entries


def by_language(files: dict[str, bytes]) -> dict[str, bytes]:
    chosen = {}
    for lang in SCRIPTS:
        for locale in LOCALES.get(lang, [lang]):
            if locale in files:
                chosen[lang] = files[locale]
                break
    return chosen


def clean(lang: str, text: str) -> str:
    """The spelling alone, or nothing when it is not one in this language."""
    text = unicodedata.normalize("NFC", text)
    text = re.sub(r"[\u200e\u200f\u202a-\u202e\u2066-\u2069]", "", text)
    text = re.sub(r"\s*[(\uff08\[].*?[)\uff09\]]", "", text)
    text = " ".join(text.split()).strip(" .,;:\u200c\u200d")
    if not 2 <= len(text) <= 60 or any(ch.isdigit() for ch in text):
        return ""
    letters = [ch for ch in text if ch.isalpha()]
    if not letters:
        return ""
    for ch in letters:
        if unicodedata.name(ch, "?").replace("-", " ").split()[0] not in {s.split("-")[0] for s in SCRIPTS[lang]}:
            return ""
    return text


def people(path: Path, add) -> None:
    files = by_language(members(path, r"/po/stellarium-planetary-features/([^/]+)\.po$"))
    known = re.compile(r"\([A-Z][a-z]+\); ([^;()]+); [A-Z][^;]*\([^)]*\d{3,4}[^)]*\)")
    given_names: dict[str, dict[str, str]] = {}
    tables = {lang: read_po(data) for lang, data in files.items()}
    for lang, entries in tables.items():
        for context, original, text, _ in entries:
            if context == "origin" and ";" in original:
                given = original.split(";")[0].strip()
                translated = re.split("[;\u061b]", text)[0].strip()
                if text != original:
                    given_names.setdefault(given, {})[lang] = translated
    for lang, entries in tables.items():
        for context, original, text, comments in entries:
            match = known.search(comments)
            if context != "crater" or not match or original.count(" ") > 1:
                continue
            item = f"crater:{original}"
            add(item, "person", "stellarium", "en", original)
            if text != original or lang in LATIN:
                add(item, "person", "stellarium", lang, text)
            given = match[1].strip()
            if " " not in original and "." not in given and lang in given_names.get(given, {}) and text != original:
                full = f"origin:{given} {original}"
                add(full, "person", "stellarium-full", "en", f"{given} {original}")
                add(full, "person", "stellarium-full", lang, f"{given_names[given][lang]} {text}")


def places(path: Path, add, source: str, pattern: str) -> None:
    for lang, data in by_language(members(path, pattern)).items():
        for context, original, text, _ in read_po(data):
            if GENERIC.search(original) or original.count(" ") > 1:
                continue
            if source == "iso-codes" and (" " in original or " " in text):
                continue
            item = f"{source}:{context}:{original}"
            add(item, "place", source, "en", original)
            if text != original or lang in LATIN:
                add(item, "place", source, lang, text)


def time_zones(path: Path, add) -> None:
    files = members(path, r"/main/([^/]+)/timeZoneNames\.json$")
    for lang, data in by_language(files).items():
        zones = json.loads(data)["main"].popitem()[1]["dates"]["timeZoneNames"]["zone"]
        stack = [("", zones)]
        while stack:
            name, node = stack.pop()
            if isinstance(node.get("exemplarCity"), str):
                if not GENERIC.search(name.replace("_", " ")):
                    add(f"zone:{name}", "place", "cldr-dates", lang, node["exemplarCity"])
            else:
                stack.extend((f"{name}/{key}", child) for key, child in node.items() if isinstance(child, dict))


def elements(path: Path, add) -> None:
    for lang, data in by_language(members(path, r"/po/([^/]+)/kalzium\.po$")).items():
        for _, original, text, comments in read_po(data):
            # Newer elements carry one international name. Older ones are translated.
            if re.fullmatch(r"[A-Z][a-z]+ium", original):
                add(f"element:{original}", "word", "kalzium", "en", original)
                add(f"element:{original}", "word", "kalzium", lang, text)


def books(path: Path, add) -> None:
    files = {}
    for name, data in members(path, r"/locales\.d/([A-Za-z_]+)-utf8\.conf$").items():
        files[name] = data
    for lang, data in by_language(files).items():
        section = data.decode("utf-8", "replace").split("[Text]")[-1].split("[Book Abbrevs]")[0]
        for line in section.splitlines():
            original, _, text = line.partition("=")
            if text and re.fullmatch(r"[A-Z][a-z]+", original.strip()):
                add(f"book:{original.strip()}", "title", "sword", "en", original.strip())
                add(f"book:{original.strip()}", "title", "sword", lang, text)


def chinese(path: Path, add) -> None:
    data = next(iter(members(path, r"(cedict_ts)\.u8$").values())).decode("utf-8")
    title = re.compile(r"/[^/]*\b(novel|film|movie|title of|TV series|opera|play|poem|song|book)\b", re.IGNORECASE)
    for line in data.splitlines():
        match = re.match(r"(\S+) (\S+) \[([^\]]+)\] (/.*)/", line)
        if not match or not re.fullmatch(r"(?:[A-Za-z:]+[1-5] ?)+", match[3]):
            continue
        syllables = [re.sub("[1-5]", "", s).replace("u:", "\u00fc") for s in match[3].split()]
        if len(syllables) < 2 or len(syllables) != len(match[2]):
            continue
        kind = "title" if title.search(match[4]) and len(syllables) > 2 else "word"
        item = f"cedict:{match[2]}:{match[3]}"
        add(item, kind, "cc-cedict", "zh", match[2])
        add(item, kind, "cc-cedict", "zh-Latn", (" " if kind == "title" else "").join(syllables).lower())


HEPBURN = {"SI": "shi", "TI": "chi", "TU": "tsu", "HU": "fu", "ZI": "ji", "DI": "ji", "DU": "zu", "WO": "o", "N": "n"}


def romaji(kana: str) -> str:
    """Hepburn as typed without macrons, or nothing for kana outside ordinary words."""
    out = ""
    double = False
    for ch in kana:
        name = unicodedata.name(ch, "")
        if ch == "\u30fc":
            continue
        match = re.fullmatch(r"(?:HIRAGANA|KATAKANA) LETTER (SMALL )?([A-Z]+)", name)
        if not match:
            return ""
        small, sound = match[1], match[2]
        if small and sound == "TU":
            double = True
            continue
        if small and sound in ("YA", "YU", "YO"):
            if not out.endswith("i"):
                return ""
            out = out[:-1] + ("" if out.endswith(("shi", "chi", "ji")) else "y") + sound[1].lower()
            continue
        if small:
            return ""
        sound = HEPBURN.get(sound, sound.lower())
        if double:
            sound = ("t" if sound.startswith("ch") else sound[0]) + sound
            double = False
        out += sound
    return re.sub(r"ou|oo", "o", out.replace("uu", "u"))


def japanese(path: Path, add) -> None:
    files = members(path, r"(e(?:nam)?dict)\.gz$")
    for line in gzip.decompress(files["edict"]).decode("euc_jp", "replace").splitlines():
        match = re.match(r"(\S+) \[(\S+)\] /(.*)/", line)
        if match and "(P)" in match[3] and len(match[1]) > 1 and (typed := romaji(match[2])):
            add(f"edict:{match[1]}:{match[2]}", "word", "edict", "ja", match[1])
            add(f"edict:{match[1]}:{match[2]}", "word", "edict", "ja-Latn", typed)
    for line in gzip.decompress(files["enamdict"]).decode("euc_jp", "replace").splitlines():
        match = re.match(r"(\S+) \[(\S+)\] /\(h\) ([A-Z][a-z]+ [A-Z][a-z]+)[ /(]", line)
        if match:
            add(f"enamdict:{match[1]}:{match[2]}", "person", "enamdict", "ja", match[1])
            add(f"enamdict:{match[1]}:{match[2]}", "person", "enamdict", "ja-Latn", match[3])


def collect(cache: Path, offline: bool) -> dict[str, tuple[str, str, dict[str, str]]]:
    items: dict[str, tuple[str, str, dict[str, str]]] = {}

    def add(item: str, kind: str, source: str, lang: str, text: str) -> None:
        if text := clean(lang, text):
            items.setdefault(item, (kind, source, {}))[2].setdefault(lang, text)

    cache.mkdir(parents=True, exist_ok=True)
    specs = json.loads((HERE / "sources.json").read_text())
    paths = {name: archive(name, spec, cache, offline) for name, spec in specs.items()}
    people(paths["stellarium"], add)
    places(paths["libgweather"], add, "libgweather", r"/po-locations/([^/]+)\.po$")
    places(paths["iso-codes"], add, "iso-codes", r"/iso_3166-2/([^/]+)\.po$")
    time_zones(paths["cldr-dates"], add)
    elements(paths["kalzium"], add)
    books(paths["sword"], add)
    chinese(paths["cc-cedict"], add)
    japanese(paths["edict"], add)
    return {name: item for name, item in items.items() if len(item[2]) > 1}


def write(items: dict[str, tuple[str, str, dict[str, str]]], path: Path) -> None:
    with path.open("w", encoding="utf-8", newline="\n") as out:
        for name in sorted(items):
            kind, source, labels = items[name]
            for lang in sorted(labels):
                print(name.replace("\t", " "), kind, source, lang, labels[lang], sep="\t", file=out)
    print(f"{len(items)} items, sha256 {hashlib.sha256(path.read_bytes()).hexdigest()}", file=sys.stderr)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cache", type=Path, required=True, help="directory of the downloaded archives")
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--offline", action="store_true")
    args = parser.parse_args()
    write(collect(args.cache, args.offline), args.out)


if __name__ == "__main__":
    main()

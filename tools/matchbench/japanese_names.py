#!/usr/bin/env python3
"""Count Japanese family and given names over people on Wikidata, and write what names.tsv does not have.

Whole names go to family-parts.tsv and given-parts.tsv, the usual sounds of single kanji to the part_ lists of rules.json.
PEOPLE has one person on a line: item, Japanese label and name in kana, separated by tabs. Whoever makes it leaves out
the people that a test will score. The labels and the kana are CC0.
"""

import argparse
import itertools
import json
import math
import re
import unicodedata
from collections import Counter, defaultdict
from pathlib import Path

TABLES = Path(__file__).resolve().parent.parent.parent / "data" / "tables" / "ja"
KANJI = "一-鿿"
SHAPES = {
    "family": re.compile(f"[{KANJI}][{KANJI}々]{{0,3}}"),
    "given": re.compile(f"[{KANJI}][{KANJI}々]{{0,3}}|[ぁ-ゖー]{{2,6}}|[ァ-ヺー]{{2,6}}"),
}
# The holder of a title or of a stage name with a number has no family name in front, or none that reads as written.
TITLES = re.compile("^初代|代目|(天皇|親王|女王|太夫)$")
LEAST_ONE_KANJI = 20
# How much rarer a split is taken to be for each half whose sound can't be divided among its kanji
MISFIT = 0.01
HEAD = """\
# key<TAB>reading[<TAB>alternate]
# {} names that count only inside a whole name. names.tsv has the ones that also stand alone.
# A dot separates vowels of two kanji. Counted by tools/matchbench/japanese_names.py over people on Wikidata, CC0.
"""

Person = tuple[str, str, str]  # The name without spaces, then the family and the given name in hiragana
Counts = dict[str, Counter[str]]


def hiragana(text: str) -> str:
    return "".join(chr(ord(ch) - 0x60) if "ァ" <= ch <= "ヶ" else ch for ch in unicodedata.normalize("NFC", text))


def read_people(path: Path, excluded: set[str]) -> dict[Person, int]:
    """Each distinct person with the length of the family name where the label has a space, or 0."""
    people: dict[Person, int] = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        _, label, kana = line.split("\t")
        words = re.split("[ \u3000・]", re.sub(r"\s*[(（].*", "", label).strip())
        sounds = hiragana(kana).split()
        name = "".join(words)
        if len(sounds) == 2 and all(re.fullmatch("[ぁ-ゖー]+", sound) for sound in sounds) and name not in excluded:
            if re.fullmatch(f"[{KANJI}][{KANJI}々ぁ-ゖァ-ヺー]+", name) and not TITLES.search(name):
                people.setdefault((name, *sounds), len(words[0]) if len(words) == 2 else 0)
    return people


def places_to_split(name: str, known: int) -> list[int]:
    """Where both halves have the shape of a name. A name like 一ノ瀬 before a given name has no such place."""
    return [
        k
        for k in ([known] if known else range(1, len(name)))
        if SHAPES["family"].fullmatch(name[:k]) and SHAPES["given"].fullmatch(name[k:])
    ]


def split_names(people: dict[Person, int], kanji: dict[str, set[str]]) -> tuple[Counts, Counts]:
    """Split each name where its parts are commonest with their sounds, counted again and again until they agree.

    A half whose sound can't come from its kanji counts for less. Without that, names that occur once would tie.
    """
    ways = {
        (name, family, given): {
            k: MISFIT ** ((divide(name[:k], family, kanji) is None) + (divide(name[k:], given, kanji) is None))
            for k in places_to_split(name, known)
        }
        for (name, family, given), known in people.items()
    }
    weights: tuple[Counter, Counter] | None = None
    for _ in range(9):
        found: tuple[Counter, Counter] = (Counter(), Counter())
        for (name, family, given), places in ways.items():
            likely = [
                fit * (weights[0][name[:k], family] * weights[1][name[k:], given] if weights else 1.0)
                for k, fit in places.items()
            ]
            total = sum(likely)
            for k, weight in zip(places, likely, strict=True):
                if weight > total / 1000:
                    found[0][name[:k], family] += weight / total
                    found[1][name[k:], given] += weight / total
        weights = found
    families, givens = defaultdict(Counter), defaultdict(Counter)
    for (name, family, given), places in ways.items():
        if places:
            k = max(
                places,
                key=lambda k: (places[k] * weights[0][name[:k], family] * weights[1][name[k:], given], -abs(k - 2)),
            )
            families[name[:k]][family] += 1
            givens[name[k:]][given] += 1
    return families, givens


def usual_sounds(name: str, spellings: dict[str, dict[str, str]]) -> set[str]:
    """What the reader makes of a given name after a listed family name when the given name is not listed."""
    ways = []
    for at, ch in enumerate(name):
        table, other = ("given_medials", "")
        if at == 0:
            table, other = "given_initials", "given_alternates"
        if at + 1 == len(name):
            table, other = "given_finals", "given_final_alternates"
        if ch not in spellings[table]:
            return set()
        ways.append({spellings[table][ch], spellings.get(other, {}).get(ch, spellings[table][ch])})
    return {"".join(way) for way in itertools.product(*ways)} if 2 <= len(name) <= 3 else set()


def sounds_of_kanji(spellings: dict[str, dict[str, str]]) -> dict[str, set[str]]:
    sounds: dict[str, set[str]] = defaultdict(set)
    for name, table in spellings.items():
        if name.startswith(("family_", "given_", "part_")):
            for ch, sound in table.items():
                sounds[ch].add(sound)
    for line in (TABLES / "kanji.tsv").read_text(encoding="utf-8").splitlines():
        if line and not line.startswith("#"):
            ch, *rest = line.split("\t")
            sounds[ch] |= {sound for sound in rest if re.fullmatch("[ぁ-ゖー]+", sound)}
    return sounds


VOICED = dict(zip("かきくけこさしすせそたちつてとはひふへほ", "がぎぐげござじずぜぞだぢづでどばびぶべぼ", strict=True))
VOICED |= {"ち": "ぢじ", "つ": "づず", "は": "ばぱ", "ひ": "びぴ", "ふ": "ぶぷ", "へ": "べぺ", "ほ": "ぼぽ"}


def with_voiced(kanji: dict[str, set[str]]) -> dict[str, set[str]]:
    """Each sound also as it can begin after another kanji, such as がわ for かわ."""
    return {
        ch: sounds | {voice + sound[1:] for sound in sounds for voice in VOICED.get(sound[0], "")}
        for ch, sounds in kanji.items()
    }


# Letters that never begin the sound of a kanji
CONTINUES = set("ゃゅょっーぁぃぅぇぉん")
# The letters after which う or お would only lengthen the vowel
LENGTHENED = {
    "う": set("うくすつぬふむゆるぐずづぶぷおこそとのほもよろをごぞどぼぽょゅ"),
    "お": set("おこそとのほもよろをごぞどぼぽょ"),
}


def divide(name: str, sound: str, kanji: dict[str, set[str]]) -> list[str] | None:
    """The sound shared among the kanji of a name, each with a sound of its own, or None. Kana stand for themselves."""
    if not name:
        return None if sound else []
    own = kanji.get(name[0], {hiragana(name[0])})
    for start in sorted(own, key=len, reverse=True):
        if sound.startswith(start):
            rest = name[1:].replace("々", name[0], 1) if name[1:2] == "々" else name[1:]
            if (tail := divide(rest, sound[len(start) :], kanji)) is not None:
                return [start, *tail]
    return None


def with_breaks(name: str, sound: str, kanji: dict[str, set[str]]) -> str:
    """A dot where the sound of a kanji begins with a vowel that the kanji before it would swallow.

    A name in kana gets none, because こうじ is typed koji too.
    """
    if not re.search(f"[{KANJI}]", name):
        return sound
    parts = divide(name, sound, kanji) or [sound]
    out = parts[0]
    for part in parts[1:]:
        out += ("." if out[-1] in LENGTHENED.get(part[0], ()) else "") + part
    return out


def rows(
    counts: Counts,
    role: str,
    least: int,
    listed: dict[str, set[str]],
    spellings: dict[str, dict[str, str]],
    fitting: dict[str, set[str]],
) -> list[list[str]]:
    """Names that enough people have, with a second sound that a fifth of them have. Listed names only gain a second one.

    A sound that the kanji explain needs two people, and any other as many as a name does.

    A given name that the reader gets right from the usual sounds of its kanji needs no row.
    """
    kanji = sounds_of_kanji(spellings)
    found = []
    for name, sounds in counts.items():
        total = sum(sounds.values())
        # Almost any kanji is somebody's family name. The common ones are few.
        if total < (LEAST_ONE_KANJI if role == "family" and len(name) == 1 else least) or not SHAPES[role].fullmatch(
            name
        ):
            continue
        if role == "given" and name.startswith("郎"):
            continue  # The rest of a longer name, such as 八郎右衛門
        ordered = sorted(sounds, key=lambda sound: (-sounds[sound], sound))
        kept = [ordered[0], *(sound for sound in ordered[1:2] if sounds[sound] >= total / 5)]
        kept = [sound for sound in kept if sounds[sound] >= (2 if divide(name, sound, fitting) else least)]
        if not re.search(f"[{KANJI}]", name):
            kept = [sound for sound in kept if sound == hiragana(name)]
        if name in listed:
            kept = [] if len(listed[name]) > 1 else [sound for sound in kept if sound not in listed[name]][:1]
        elif role == "given" and set(kept) <= usual_sounds(name, spellings):
            kept = []
        if kept:
            found.append([name, *(with_breaks(name, sound, kanji) for sound in kept)])
    return sorted(found)


def divisions(name: str, sound: str) -> list[list[str]]:
    """The ways to share a sound among the kanji of a name, one to four letters each."""
    if len(name) == 1:
        return [[sound]] if len(sound) <= 4 else []
    ends = range(1, min(4, len(sound) - 1) + 1)
    return [[sound[:k], *rest] for k in ends if sound[k] not in CONTINUES for rest in divisions(name[1:], sound[k:])]


def usual_kanji(counts: Counts) -> dict[int, dict[str, Counter[str]]]:
    """The sounds of each kanji as the first (0), a middle (1) or the last (2) of a name, found like the splits."""
    cases = []
    for name, sounds in counts.items():
        if 2 <= len(name) <= 3 and re.fullmatch(f"[{KANJI}]+", name):
            places = [0, *[1] * (len(name) - 2), 2]
            cases += [(list(zip(places, name, strict=True)), divisions(name, s), min(n, 20)) for s, n in sounds.items()]
    weights: tuple[Counter, Counter] | None = None
    for _ in range(8):
        found: tuple[Counter, Counter] = (Counter(), Counter())
        for kanji, ways, people in cases:
            likely = [
                math.prod(
                    (weights[0][at, part] + 0.01) / (weights[1][at] + 1) if weights else 1.0
                    for at, part in zip(kanji, way, strict=True)
                )
                for way in ways
            ]
            for way, weight in zip(ways, likely, strict=True):
                for at, part in zip(kanji, way, strict=True):
                    found[0][at, part] += people * weight / sum(likely)
                    found[1][at] += people * weight / sum(likely)
        weights = found
    out: dict[int, dict[str, Counter[str]]] = {0: {}, 1: {}, 2: {}}
    for ((place, ch), part), weight in sorted(weights[0].items()):
        if weight >= 1:
            out[place].setdefault(ch, Counter())[part] = weight
    return out


def add_sounds(rules: dict, role: str, counts: Counts) -> int:
    """Fill the part_ lists with kanji that the reviewed lists lack, where at least half of five people agree."""
    places = {"initials": 0, "medials": 1, "finals": 2} if role == "given" else {"initials": 0, "finals": 2}
    learned = usual_kanji(counts)
    added = 0
    for name, place in places.items():
        reviewed = rules["spellings"][f"{role}_{name}"]
        rules["spellings"][f"part_{role}_{name}"] = found = {}
        for ch, sounds in sorted(learned[place].items()):
            sound, people = max(sounds.items(), key=lambda item: item[1])
            if ch not in reviewed and sounds.total() >= 5 and people >= sounds.total() / 2:
                found[ch] = sound
        added += len(found)
    return added


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("people", type=Path)
    parser.add_argument("--exclude", type=Path, help="names to leave out, one on a line")
    parser.add_argument("--least", type=int, default=3, help="people that have to share a part")
    args = parser.parse_args()
    excluded = set(args.exclude.read_text(encoding="utf-8").split()) if args.exclude else set()
    people = read_people(args.people, excluded)
    listed: dict[str, dict[str, set[str]]] = {"family": {}, "given": {}}
    for line in (TABLES / "names.tsv").read_text(encoding="utf-8").splitlines():
        fields = line.split("\t")
        if len(fields) == 4 and (role := fields[3].split()[0]) in listed:
            listed[role][fields[0]] = {fields[1], fields[2]} - {""}
    print(f"{len(people)} people")
    rules = json.loads((TABLES / "rules.json").read_text(encoding="utf-8"))
    for name in rules["spellings"]:
        if name.startswith("part_"):
            rules["spellings"][name] = {}
    sounds = with_voiced(sounds_of_kanji(rules["spellings"]))
    for role, counts in zip(listed, split_names(people, sounds), strict=True):
        kanji = add_sounds(rules, role, counts)
        found = rows(counts, role, args.least, listed[role], rules["spellings"], sounds)
        text = HEAD.format(role.title()) + "".join("\t".join(row) + "\n" for row in found)
        (TABLES / f"{role}-parts.tsv").write_text(text, encoding="utf-8")
        print(f"{len(found)} {role} names and the sounds of {kanji} kanji")
    (TABLES / "rules.json").write_text(json.dumps(rules, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()

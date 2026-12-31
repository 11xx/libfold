#!/usr/bin/env python3
"""Why do libfold's links and AnyAscii miss different people? Compare that with what chance in the training names does.

The names behind the reference's tables are cut into two halves, several times over. Each half teaches one table to each
reader, as large as the ones in use. Two tables of one reader from different halves differ by chance alone. Then every
pair that one reader finds and the other misses is set beside the spellings that libfold offers for it.
"""

import argparse
import copy
import dataclasses
import functools
import json
import os
import re
import shutil
import subprocess
import sys
from collections import Counter, defaultdict
from collections.abc import Collection
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np

import readings
import run
import sample
import trial

SPLITS = 4
CHECKED = 500_000
# How learn_links pulls languages together, as in the reference: libfold's readings with one shared table under each language's own, AnyAscii without.
READERS = {"R.full": ("300", "0"), "A.anyplain": ("0", "0")}
SMALL = ("300", ".01")
SETTINGS = READERS | {"R.small": SMALL, "A.anysmall": SMALL}
# The language that stands for any that the links do not know
GENERAL = "und"
LONGEST, MOST_LETTERS, MOST_READINGS = 48, 40, 64
Label = tuple[str, str, str, list[str]]  # Item, part, language and readings


def reference_labels(path: Path) -> list[Label]:
    rows = (line.split("\t") for line in path.read_text(encoding="utf-8").splitlines())
    return [(item, part, lang, spelled.split("|")) for item, part, lang, spelled in rows]


def whole(label: Label) -> bool:
    """Whether no reading was cut short or left out, which the reference asks of the labels it learns from."""
    spelled = label[3]
    longest = max(len(text) for text in spelled)
    most = max(len(text.replace(" ", "")) for text in spelled)
    return 0 < longest < LONGEST and most <= MOST_LETTERS and len(spelled) < MOST_READINGS


def vocabulary(labels: list[Label], pair_count: int = 4) -> str:
    """Every letter of a language, and each pair of letters that is there often enough."""
    counts: dict[str, Counter] = defaultdict(Counter)
    for _, _, lang, spelled in labels:
        for text in (reading.replace(" ", "") for reading in spelled):
            counts[lang].update(text)
            counts[lang].update(text[k : k + 2] for k in range(len(text) - 1))
    lines = []
    for lang in sorted(counts):
        for spelling in sorted(s for s, n in counts[lang].items() if len(s) == 1 or n >= pair_count):
            sound = "".join(ch for ch in spelling if ch.isalpha()) or "-"
            lines.append(f"{lang}\t{spelling}\t{sound}\t{counts[lang][spelling]}\n")
    return "".join(lines)


def sparse_vocabulary(labels: list[Label], sparse: Collection[str], pair_count: int) -> str:
    """The same, but languages with few names or none have every spelling of the others, however seldom they show it."""
    full = vocabulary([label for label in labels if label[2] not in sparse], pair_count).splitlines(True)
    lines = defaultdict(list)
    for line in full:
        lines[line.split("\t")[0]].append(line)
    everywhere = {line.split("\t")[1] for line in full}
    for lang in sparse:
        own = vocabulary([label for label in labels if label[2] == lang], 1).splitlines()
        seen = {line.split("\t")[1]: line.split("\t")[3] for line in own}
        for text in sorted(everywhere | {text for text in seen if len(text) == 1}):
            lines[lang].append(f"{lang}\t{text}\t{text}\t{seen.get(text, 0)}\n")
    return "".join(line for lang in sorted(lines) for line in lines[lang])


def learn(task: tuple[str, list[Label], Path, int]) -> None:
    """One table of one reader, by tools/learn_links.c."""
    system, labels, place, pair_count = task
    teach(system, labels, vocabulary(labels, pair_count), place)


def teach(system: str, labels: list[Label], spellings: str, place: Path) -> None:
    """The same with a vocabulary of the caller's. The table is the same with any number of threads."""
    mode, name = system.split(".")
    place.mkdir(parents=True, exist_ok=True)
    rows = (f"{item}\t0\t{lang}\t{'|'.join(spelled)}\n" for item, _, lang, spelled in labels)
    (place / f"strings.{mode}").write_text("".join(rows), encoding="utf-8")
    (place / f"vocab.{mode}").write_text(spellings, encoding="utf-8")
    trainer = readings.ROOT / "build" / "learn_links"
    alone = {"OMP_NUM_THREADS": "4"} | os.environ
    subprocess.run([trainer, place, mode, name, *SETTINGS[system]], env=alone, check=True, stdout=subprocess.DEVNULL)


def halves(labels: list[Label], split: int) -> list[list[Label]]:
    order = sorted({label[0] for label in labels}, key=lambda item: sample.draw("half", split, item))
    first = set(order[: len(order) // 2])
    kept = [label for label in labels if whole(label)]
    return [[label for label in kept if (label[0] in first) == side] for side in (True, False)]


def learn_all(args: argparse.Namespace) -> dict[str, Path]:
    """The directory of each table: the ones in use, which are not learned again here, and those of the halves."""
    places = {"used R.full": args.reference / "dev", "used A.anyplain": args.anyascii}
    tasks = []
    for system in READERS:
        mode = system[0]
        source = args.reference / "dev" if mode == "R" else args.anyascii
        labels = reference_labels(source / f"strings.{mode}")
        learned = [label for label in labels if label[1] == "0"]
        if vocabulary(learned) != (source / f"vocab.{mode}").read_text(encoding="utf-8"):
            sys.exit(f"the spelling groups of {system} do not come out as in the reference")
        for split in range(SPLITS):
            for side, half in enumerate(halves(labels, split)):
                place = args.work / f"{mode}{split}{side}"
                places[f"{split}{side} {system}"] = place
                tasks.append((system, half, place, 4))
    with ProcessPoolExecutor(4) as pool:
        list(pool.map(learn, tasks))
    return places


def letters(text: str) -> str:
    return " ".join(re.sub("[^a-z0-9 ]", "", re.sub(r"[-=.,;:/\\|&+()\[\]{}<>_\s]", " ", text)).split())


def library_readings(labels: list[tuple[str, str]]) -> list[list[str]]:
    """The readings that the library compares, which the reference cleans up in the same way."""
    out: list[list[str]] = [[] for _ in labels]
    known = readings.languages_known()
    for lang in sorted({lang for lang, _ in labels}):
        where = [i for i, label in enumerate(labels) if label[0] == lang]
        own = ["--segments", "--conventions", lang] if lang in known else ["--primary"]
        lines = readings.fold_cli(own, [labels[i][1] for i in where])
        for i, line in zip(where, lines, strict=True):
            found = (letters(text) for text in line.split("\x1f") if text.isascii())
            out[i] = [text for text in dict.fromkeys(found) if text]
    return out


def charge(count: int) -> int:
    """What the library takes off for this many readings: 22 parts for each doubling, by its integer logarithm."""
    log = 256 * (max(count, 1).bit_length() - 1)
    rest = (count << 16) >> (log // 256)
    for step in (128, 64, 32, 16, 8, 4, 2, 1):
        rest = rest * rest >> 16
        if rest >= 2 << 16:
            rest >>= 1
            log += step
    return (22 * log + 128) >> 8


def short(items: list[sample.Item]) -> list[sample.Item]:
    """Items without the spellings that a reader turns into more letters than the reference's scorer takes."""
    where = [(item, *label) for item in items for label in item.labels.items()]
    offered = library_readings([(lang, text) for _, lang, text in where])
    out = {item.name: dataclasses.replace(item, labels={}) for item in items}
    for (item, lang, text), own in zip(where, offered, strict=True):
        if all(len(t.replace(" ", "")) <= MOST_LETTERS for t in (*own, trial.anyascii_words(text))):
            out[item.name].labels[lang] = text
    left = sum(len(item.labels) for item in out.values())
    print(f"{len(where) - left} of {len(where)} spellings are too long and left out", file=sys.stderr)
    return [item for item in out.values() if len(item.labels) > 1]


class Names:
    """The pairs of one kind of name in one sample, and the score of every method on them."""

    def __init__(self, items: list[sample.Item], kind: str = "person", per_pair: int = 40) -> None:
        inside = short([item for item in items if item.kind == kind])
        self.pairs = sample.pairs(inside, per_pair, trial.RANDOM, close=False)
        self.which = np.concatenate([self.pairs.true, self.pairs.random])
        self.offered = library_readings(self.pairs.labels)
        self.rival = [trial.anyascii_words(text) for _, text in self.pairs.labels]
        words = np.array([len(text.split()) for text in self.rival])
        self.words = words[self.pairs.true].min(1)

    def spelled(self, mode: str) -> list[list[str]]:
        if mode == "A":
            return [[text] for text in self.rival]
        if mode in "R0":
            return self.offered
        # libfold's readings with AnyAscii's spelling as one more
        return [list(dict.fromkeys([*own, other])) for own, other in zip(self.offered, self.rival, strict=True)]

    def score(self, mode: str, system: str, tables: Path, args: argparse.Namespace) -> np.ndarray:
        """mode is A, R, 0 for libfold's readings without a charge, or + for AnyAscii's spelling as one more of them."""
        spelled = self.spelled(mode)
        lines = [
            f"{lang}\t{'|'.join(own[:MOST_READINGS])}"
            for (lang, _), own in zip(self.pairs.labels, spelled, strict=True)
        ]
        scores = trial.score_spellings(lines, self.which, system, tables, args)
        if mode not in "A0":
            taken = np.array([charge(len(own[:MOST_READINGS])) for own in spelled])
            scores = scores - taken[self.which].sum(1)
        return scores

    @functools.cached_property
    def draws(self) -> run.Draws:
        return run.Draws([self.pairs])

    def hits(self, scores: np.ndarray) -> np.ndarray:
        count = len(self.pairs.true)
        return self.draws.hits(scores[:count], scores[count:])


def score_table(task: tuple[Names, str, str, Path, argparse.Namespace]) -> np.ndarray:
    people, name, mode, tables, args = task
    os.environ["OMP_NUM_THREADS"] = "1"
    own = argparse.Namespace(**vars(args) | {"work": args.work / f"score {name}"})
    scores = people.score(mode, name.rsplit(" ", 1)[1], tables, own)
    shutil.rmtree(own.work)
    return scores


def chance(people: Names, hits: dict[str, np.ndarray]) -> dict:
    """How often two tables disagree, by whether they share a reader and whether they share their names."""
    kinds: dict[str, list[np.ndarray]] = defaultdict(list)
    lead = []
    for split in range(SPLITS):
        r, a = ([hits[f"{split}{side} {system}"] for side in (0, 1)] for system in READERS)
        kinds["libfold, other names"].append(r[0] != r[1])
        kinds["AnyAscii, other names"].append(a[0] != a[1])
        for side in (0, 1):
            kinds["both readers, same names"].append(r[side] != a[side])
            kinds["both readers, other names"].append(r[side] != a[1 - side])
            lead.append(people.draws.gain(r[side], a[side]))
    mean = {name: np.mean(values, 0, np.float32) for name, values in kinds.items()}
    alone = (mean["libfold, other names"] + mean["AnyAscii, other names"]) / 2
    points = people.draws.points
    out: dict[str, object] = {name: points(value) for name, value in mean.items()}
    out["chance"] = points(alone)
    out["reader, beyond chance"] = points(mean["both readers, other names"] - alone)
    out["same names, against libfold with other names"] = points(
        mean["both readers, same names"] - mean["libfold, other names"]
    )
    out["lead of libfold in each half"] = lead
    for name, part in (("one word", people.words <= 1), ("more words", people.words > 1)):
        if part.any():
            out[name] = {n: points(v, part) for n, v in mean.items()}
    return out


def causes(people: Names, scores: dict[str, np.ndarray], hits: dict[str, np.ndarray]) -> dict:
    """For each kind of pair: whether libfold offers AnyAscii's spelling, and how far below its cutoff the pair is."""
    count = len(people.pairs.true)
    names = ("used R.full", "used A.anyplain", "added R.full")
    own, other, more = (hits[name][0] for name in names)
    offers = np.array(
        [
            text.replace(" ", "") in {reading.replace(" ", "") for reading in offered}
            for text, offered in zip(people.rival, people.offered, strict=True)
        ]
    )
    both = offers[people.pairs.true].all(1)
    below = {
        name: run.cutoff(scores[system][count:]) - scores[system][:count]
        for name, system in zip(("libfold", "AnyAscii"), names, strict=False)
    }
    kinds = {
        "both find": own & other,
        "only libfold": own & ~other,
        "only AnyAscii": other & ~own,
        "neither": ~own & ~other,
    }
    out: dict[str, object] = {}
    for words, inside in (
        ("all", people.words >= 0),
        ("one word", people.words <= 1),
        ("more words", people.words > 1),
    ):
        out[words] = {
            name: {
                "pairs": int((kind & inside).sum()),
                "names": len(set(people.pairs.groups[kind & inside].tolist())),
                "libfold offers AnyAscii's spelling": int((kind & inside & both).sum()),
                "found with that spelling added": int((kind & inside & more).sum()),
                "below libfold's cutoff, quartiles": quartiles(below["libfold"][kind & inside]),
                "below AnyAscii's cutoff, quartiles": quartiles(below["AnyAscii"][kind & inside]),
            }
            for name, kind in kinds.items()
        }
    missing: dict[str, dict[str, list[str]]] = {}
    for pair, only in zip(people.pairs.true, kinds["only AnyAscii"], strict=True):
        for i in pair[~offers[pair]] if only else ():
            missing.setdefault(people.pairs.labels[i][0], {})[people.rival[i]] = people.offered[i]
    counts = {lang: len(found) for lang, found in missing.items()}
    out["spellings not offered, by language, only AnyAscii"] = dict(sorted(counts.items(), key=lambda x: -x[1]))
    out["libfold over AnyAscii"] = people.draws.gain(hits["used R.full"], hits["used A.anyplain"])
    out["gain from AnyAscii's spelling as one more reading"] = people.draws.gain(
        hits["added R.full"], hits["used R.full"]
    )
    for lang, found in missing.items():
        for spelling, offered in sorted(found.items()):
            print(f"{lang}\t{spelling}\t{' | '.join(offered)}", file=sys.stderr)
    return out


def quartiles(values: np.ndarray) -> list[int]:
    return [int(x) for x in np.percentile(values, [25, 50, 75])] if len(values) else []


def check_against_library(people: Names, args: argparse.Namespace) -> None:
    """Stop unless the reference's scorer agrees with the library on the links in use, on some of the pairs."""
    trial.build_scorer(args.work)
    some = copy.copy(people)
    some.which = people.which[: len(people.pairs.true) + CHECKED]
    library = trial.score_links(some.pairs.labels, some.which, args.links / "links.full", args.work)
    scores = some.score("R", "R.full", args.reference / "dev", args)
    floor = -(1 << 20)
    if wrong := int((np.maximum(library, floor) != np.maximum(scores, floor)).sum()):
        sys.exit(f"{wrong} scores differ from the library")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reference", type=Path, required=True)
    parser.add_argument("--anyascii", type=Path, required=True, help="directory of the tables learned from AnyAscii")
    parser.add_argument("--links", type=Path, default=readings.ROOT / "build" / "match")
    parser.add_argument("--items", type=Path, required=True, help="items.tsv of collect.py")
    parser.add_argument("--wikidata", metavar="NAME", help="a sample of wikidata.py instead of the development names")
    parser.add_argument("--cache", type=Path, help="where wikidata.py keeps what it fetched")
    parser.add_argument("--work", type=Path, default=readings.ROOT / "build" / "misses")
    parser.add_argument("--count", action="store_true", help="say how many names there are, and score none")
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    args.work.mkdir(parents=True, exist_ok=True)
    if args.wikidata:
        import wikidata

        archives = sample.load(args.items)
        drawn = wikidata.sealed(wikidata.listed_in(args.wikidata), args.cache, archives)
        items = trial.draw_items(args.reference, [item for item in drawn if item.kind == "person"])
    else:
        items = trial.draw("development", args.reference, args.items)
    people = Names(items)
    words = np.bincount(np.minimum(people.words, 3))[1:]
    print(f"{len(people.pairs.true)} true pairs of people, by words {words.tolist()}", file=sys.stderr)
    if args.count:
        return
    check_against_library(people, args)
    places = learn_all(args)
    tasks = [(people, name, name.rsplit(" ", 1)[1][0], place, args) for name, place in places.items()]
    tasks.append((people, "added R.full", "+", places["used R.full"], args))
    with ProcessPoolExecutor(4) as pool:
        scores = dict(zip((task[1] for task in tasks), pool.map(score_table, tasks), strict=True))
    hits = {name: people.hits(s) for name, s in scores.items()}
    found = {name: run.share(hit[0], people.draws.weights) for name, hit in hits.items()}
    result = {"found": found, "chance": chance(people, hits), "causes": causes(people, scores, hits)}
    text = json.dumps(result, indent=1, ensure_ascii=False) + "\n"
    if args.out:
        args.out.write_text(text, encoding="utf-8")
    sys.stdout.write(text)


if __name__ == "__main__":
    main()

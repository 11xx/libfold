#!/usr/bin/env python3
"""How well do names match in a language that the links never learned, or learned from a few names only?

Whole families of languages are kept out of the training names. Then some of their names come back, and every table is
scored beside links that learned all of them, with every pair of languages counting alike. The plan is in
trials/2026-12-new-languages.md.

`make links-tools` builds the two programs that this needs. It stops unless the names are the ones behind the links files
and the control has the bytes of the links that the gate scored. Those come from the readings of commit 32ead0d, so
--fold-cli has to name a build of it.
"""

import argparse
import copy
import hashlib
import json
import os
import subprocess
import sys
from collections import defaultdict
from collections.abc import Collection
from concurrent.futures import ProcessPoolExecutor, ThreadPoolExecutor
from pathlib import Path
from typing import NamedTuple

import numpy as np

import engine
import even
import gate
import learn_files
import misses
import more_names
import readings
import run
import sample
import trial
import wikidata

SYSTEM, PROFILE = "R.full", "full"
SIZES, DRAWS = (16, 64, 256), 3
RANDOM, PER_PAIR = 1_000_000, 200
OUTSIDE = tuple(lang for lang in run.LANGUAGES if "-" not in lang and lang not in trial.SHARED)
GROUPS = {
    "East Asia": ("ja", "ko", "zh"),
    "India": ("bn", "hi", "ta", "te"),
    "Greek": ("el",),
    "Thai": ("th",),
    "Ukrainian": ("uk",),
    "Vietnamese": ("vi",),
    "outside": OUTSIDE,
}
# The row that stands in for a language when it is withheld: a related language, or one that lent it many words
RELATIVES = {
    **dict.fromkeys(("ja", "ko", "zh"), "vi"),
    **dict.fromkeys(("bn", "hi"), "fa"),
    **dict.fromkeys(("uk", "be", "bg", "sr"), "ru"),
    **dict.fromkeys(("es", "it", "pt", "ro"), "fr"),
    **dict.fromkeys(("nl", "sv"), "de"),
    "cs": "pl",
}
Lessons = set[tuple[str, str]]  # The items that teach a withheld language, each with that language


class Table(NamedTuple):
    group: str
    size: int | None  # Items for each withheld language, or None for all of them
    draw: int = 0
    own: bool = False  # Whether a withheld language has only the spellings that its own names show

    def folder(self, work: Path) -> Path:
        size = "all" if self.size is None else f"{self.size}.{self.draw}{'.own' if self.own else ''}"
        return work / f"{self.group} {size}"


INSIDE = Table("inside", None)


def control(group: str) -> Table:
    """Links that learned every language of the test from all names. Most groups share the ones that the gate scored."""
    return Table(group, None) if group == "outside" else INSIDE


def tables_of(group: str) -> list[Table]:
    restored = [Table(group, size, draw) for size in SIZES for draw in range(DRAWS)]
    return [control(group), Table(group, 0), Table(group, 64, 0, True), *restored]


def taught(args: argparse.Namespace) -> list[sample.Item]:
    """The items behind the links files, with their spellings in the languages outside the links as well."""
    learned = learn_files.names_learned(args.items, args.learned)
    if (found := learn_files.digest(learned)) != gate.HASHES["taught"]:
        sys.exit(f"the names to learn from have the hash {found}, not the one of the names behind the links")
    names = {item.name for item in learned}
    items = [i for i in wikidata.known(wikidata.listed_in(more_names.LEARN), args.learned) if i.name in names]
    for item in items:
        item.labels = {
            lang: text
            for lang, text in item.labels.items()
            if lang in trial.SHARED or (lang in OUTSIDE and not trial.NUMBER.search(text))
        }
    return items


def lessons(kinds: dict[str, str], labels: list[misses.Label], away: Collection[str], size: int, draw: int) -> Lessons:
    """For each withheld language the first items of a hashed order that have it, half people and half places."""
    have = {(name, lang) for name, _, lang, _ in labels}
    order = sorted(kinds, key=lambda name: sample.draw("restore", draw, name))
    return {
        (name, lang)
        for lang in away
        for kind in trial.KINDS
        for name in [n for n in order if kinds[n] == kind and (n, lang) in have][: size // 2]
    }


def claim(work: Path, labels: list[misses.Label]) -> None:
    """Keep a work folder to one set of names and readings, because the tables in it are not learned again."""
    found = hashlib.sha256(json.dumps(labels).encode()).hexdigest()
    note = work / "learned-from.sha256"
    if not note.exists():
        if any(work.rglob(f"links.{PROFILE}")):
            sys.exit(f"{work} has tables, and nothing says what taught them")
        note.write_text(found)
    if note.read_text() != found:
        sys.exit(f"the tables in {work} were learned from other names or readings")


def learn(table: Table, kinds: dict[str, str], labels: list[misses.Label], pair_count: int, work: Path) -> None:
    """One links file, kept for the next run. The weights and the names behind it go away again."""
    folder = table.folder(work)
    if (folder / f"links.{PROFILE}").exists():
        return
    away = GROUPS.get(table.group, ())
    known = {*trial.SHARED, *away} if table.size is None else {*trial.SHARED} - {*away}
    back = lessons(kinds, labels, away, table.size, table.draw) if table.size else set()
    kept = [label for label in labels if label[2] in known or (label[0], label[2]) in back]
    if table.size is None or table.own:
        vocabulary = misses.vocabulary(kept, pair_count)
    else:
        sparse = away if table.size else (misses.GENERAL,)
        vocabulary = misses.sparse_vocabulary(kept, sparse, pair_count)
    misses.teach(SYSTEM, kept, vocabulary, folder)
    learn_files.make_file((SYSTEM, folder, folder), raised=False)
    for name in (f"{PROFILE}.costs", f"{PROFILE}.background", "strings.R"):
        (folder / name).unlink()


class Test(NamedTuple):
    group: str
    kind: str
    sides: int  # How many names of a pair are in a withheld language

    def folder(self, work: Path) -> Path:
        return work / f"{self.group} {self.kind} {self.sides}"


def draw_pairs(test: Test, items: list[sample.Item]) -> sample.Pairs:
    away = GROUPS[test.group]
    inside = [item for item in items if item.kind == test.kind]

    def among(a: str, b: str) -> bool:
        return (a in away) + (b in away) == test.sides

    return sample.pairs(inside, PER_PAIR, RANDOM, close=False, even=True, among=among)


# How a name in a withheld language is read and which row of the links it takes when they never learned it
STAND_INS = {
    "general": lambda lang: misses.GENERAL,
    "general, plain reading": lambda lang: misses.GENERAL,
    "relative": lambda lang: RELATIVES.get(lang, misses.GENERAL),
    "English": lambda lang: "en",
}


def write_names(test: Test, pairs: sample.Pairs, work: Path) -> None:
    """What the scorer reads: the pairs, and the readings under the code of the row that each name takes."""
    folder = test.folder(work)
    folder.mkdir(exist_ok=True)
    np.concatenate([pairs.true, pairs.random]).astype("<i4").tofile(folder / "pairs")
    own = misses.library_readings(pairs.labels)
    plain = misses.library_readings([(misses.GENERAL, text) for _, text in pairs.labels])
    away = GROUPS[test.group]
    for name, stand_in in {"learned": lambda lang: lang, **STAND_INS}.items():
        with (folder / f"{name}.tsv").open("w", encoding="utf-8") as out:
            for (lang, _), mine, simple in zip(pairs.labels, own, plain, strict=True):
                found = simple if name == "general, plain reading" and lang in away else mine
                code = stand_in(lang) if lang in away else lang
                print(code, "|".join(found[: misses.MOST_READINGS]), sep="\t", file=out)


def score(test: Test, table: Table, names: str, work: Path) -> np.ndarray:
    folder = test.folder(work)
    out = folder / f"{table.folder(work).name} {names}.scores"
    links = table.folder(work) / f"links.{PROFILE}"
    subprocess.run([work / "trial", links, folder / f"{names}.tsv", folder / "pairs", out, "given"], check=True)
    found = np.fromfile(out, "<i4")
    out.unlink()
    return found


def score_all(test: Test, work: Path, pool: ThreadPoolExecutor) -> dict[str, np.ndarray]:
    jobs = {
        "control": (control(test.group), "learned"),
        **{name: (Table(test.group, 0), name) for name in STAND_INS},
        "64, own spellings": (Table(test.group, 64, 0, True), "learned"),
        **{f"{size}, draw {i + 1}": (Table(test.group, size, i), "learned") for size in SIZES for i in range(DRAWS)},
    }
    running = {name: pool.submit(score, test, table, names, work) for name, (table, names) in jobs.items()}
    return {name: job.result() for name, job in running.items()}


def compare(task: tuple[Test, sample.Pairs, dict[str, np.ndarray], int]) -> dict:
    """Shares found with the range of drawing whole groups of names again.

    Each pair of languages counts alike in the true pairs, in the random pairs that set a cutoff or pass one, and again
    in every draw.
    """
    test, pairs, scores, review = task
    draws = even.Even(pairs)
    away = {lang: run.LANGUAGES.index(lang) for lang in GROUPS[test.group]}
    withheld = np.isin(draws.languages, list(away.values()))
    related = np.isin(draws.languages, [run.LANGUAGES.index(lang) for lang in RELATIVES])
    parts = {"all": np.ones(len(draws.keys), bool), "with a relative": (related | ~withheld).all(1)}
    parts |= {lang: (draws.languages == i).any(1) for lang, i in away.items() if len(away) > 1}
    means: dict[str, dict[str, np.ndarray]] = defaultdict(dict)
    fixed = {}
    for name, found in scores.items():
        true, rand = found[: len(pairs.true)], found[len(pairs.true) :]
        shares = draws.found(true, draws.cutoffs(rand))
        for part, here in parts.items():
            if here.any():
                means[part][name] = 100 * np.nanmean(shares[:, here], axis=1)
        if name != "ten-line rule":
            above = 100 * np.nanmean(draws.found(true, np.full(len(draws.times), review)), axis=1)
            passing = gate.spread(draws.passing(rand, review))
            fixed[name] = {"of a million": [round(x, 1) for x in passing], "found": run.Draws.span(above)}
    for rows in means.values():
        rows |= {str(size): np.mean([rows[f"{size}, draw {i + 1}"] for i in range(DRAWS)], axis=0) for size in SIZES}
    every, near = means["all"], means.get("with a relative", {})
    span = run.Draws.span
    out = {
        "size": {"true": len(pairs.true), "random": len(pairs.random), "groups": len(set(pairs.groups.tolist()))},
        "found": {name: span(found) for name, found in every.items()},
        "over the control": {name: span(row - every["control"]) for name, row in every.items() if name != "control"},
        "general over": {
            name: span(every["general"] - every[name])
            for name in ("ten-line rule", "general, plain reading", "English")
        },
        "64 over 64, own spellings": span(every["64, draw 1"] - every["64, own spellings"]),
        "at the cutoff for review in the file": fixed,
        "by language": {
            lang: {name: span(means[lang][name]) for name in ("control", "general", "16", "64", "256")}
            for lang in away
            if lang in means
        },
    }
    if near:
        out["general over the relative, where there is one"] = span(near["general"] - near["relative"])
    return out


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--items", type=Path, required=True, help="items.tsv of collect.py")
    parser.add_argument("--learned", type=Path, required=True, help="where wikidata.py keeps what it fetched")
    parser.add_argument("--work", type=Path, default=readings.ROOT / "build" / "new-languages")
    parser.add_argument("--fold-cli", type=Path, default=readings.CLI, help="the build whose readings taught the links")
    parser.add_argument("--groups", nargs="+", choices=GROUPS, default=list(GROUPS))
    parser.add_argument("--threads", type=int, default=os.cpu_count() or 1)
    parser.add_argument("--learn", action="store_true", help="make the links files and score nothing")
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    args.work.mkdir(parents=True, exist_ok=True)
    readings.CLI = args.fold_cli
    items = taught(args)
    kinds = {item.name: item.kind for item in items}
    labels = more_names.spelled(items, "R")
    inside = sum(label[2] in trial.SHARED for label in labels)
    pair_count = round(more_names.PAIR_COUNT * inside / more_names.PAIR_LABELS)
    print(f"{len(items)} items, {inside} labels, {len(labels)} with the languages outside", file=sys.stderr)
    claim(args.work, labels)
    # The control comes first and alone, so that nothing else is learned beside a wrong one.
    os.environ["OMP_NUM_THREADS"] = str(args.threads)
    learn(INSIDE, kinds, labels, pair_count, args.work)
    links = INSIDE.folder(args.work) / f"links.{PROFILE}"
    gate.check(f"links.{PROFILE}", links)
    os.environ["OMP_NUM_THREADS"] = "1"  # Many tables side by side, each with one thread
    tables = list(dict.fromkeys(table for group in args.groups for table in tables_of(group)))
    tables.sort(key=lambda table: table != control("outside"))  # The longest first
    with ThreadPoolExecutor(args.threads) as pool:
        list(pool.map(lambda table: learn(table, kinds, labels, pair_count, args.work), tables))
    if args.learn:
        return

    trial.build_scorer(args.work)
    run.BUILD = args.work
    lib = engine.library(args.work)
    develop = wikidata.known(wikidata.listed_in(more_names.DEVELOP), args.learned)
    develop = [item for item in develop if item.kind in trial.KINDS]
    sample.divide(develop)
    names = {
        wide: misses.short(more_names.usable(copy.deepcopy(develop), run.LANGUAGES if wide else trial.SHARED))
        for wide in (False, True)
    }
    limits = gate.file_cutoffs(links)
    review = {kind: limits[name.replace("cities", "places")][0] for kind, name in trial.KINDS.items()}
    result: dict[str, dict] = {group: {} for group in args.groups}
    with ThreadPoolExecutor(args.threads) as pool, ProcessPoolExecutor(2) as counting:
        waiting = {}
        for group in args.groups:
            for kind in trial.KINDS:
                for sides in (1, 2) if len(GROUPS[group]) > 1 else (1,):
                    test = Test(group, kind, sides)
                    pairs = draw_pairs(test, names[group == "outside"])
                    write_names(test, pairs, args.work)
                    scores = score_all(test, args.work, pool)
                    rule = run.scorer(lib, trial.RULES["ten-line-rule"], pairs.labels, None)
                    scores["ten-line rule"] = np.asarray(rule(np.concatenate([pairs.true, pairs.random])), np.int32)
                    waiting[test] = counting.submit(compare, (test, pairs, scores, review[kind]))
                    print(*test, len(pairs.true), "true pairs", file=sys.stderr, flush=True)
        for test, job in waiting.items():
            result[test.group][f"{test.kind}, {'both sides' if test.sides == 2 else 'one side'}"] = job.result()
    text = json.dumps(result, indent=1, ensure_ascii=False) + "\n"
    if args.out:
        args.out.write_text(text, encoding="utf-8")
    sys.stdout.write(text)


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""Learn links and AnyAscii's tables from growing lists of names, and score them on people and places they never met.

The names come from wikidata.py and the trainer from the reference of `make match-reference`, which is not in this
repository. The plan is in trials/2026-12-more-names.md.
"""

import argparse
import copy
import json
import os
import shutil
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np

import misses
import readings
import run
import sample
import trial
import wikidata

LEARN, DEVELOP, GATE = "2026-12-links", "2026-12-wikidata", "2026-12-links-gate"
SIZES = {"1500": 1500, "6000": 6000, "all": None}
SUBSETS = (450, 900)
SYSTEMS = ("R.full", "R.small", "A.anyplain", "A.anysmall")
# A pair of letters gets a row once it occurs 4 times in 16,078 labels, as in the reference.
PAIR_COUNT, PAIR_LABELS = 4, 16078


def apart(learn: list[sample.Item], tests: list[sample.Item]) -> list[sample.Item]:
    """The items that share no whole spelling with any test, and people no family name."""
    copies = [sample.Item(f"test:{i}", item.kind, item.source, item.labels) for i, item in enumerate(tests)]
    sample.divide(both := [*copies, *learn])
    taken = {item.group for item in copies}
    families = {wikidata.last_word(item) for item in tests if item.kind == "person"}
    kept = [item for item in both[len(copies) :] if item.group not in taken]
    return [i for i in kept if i.kind != "person" or not wikidata.last_word(i) or wikidata.last_word(i) not in families]


def usable(items: list[sample.Item]) -> list[sample.Item]:
    """Items in the languages of the links, without those that state a number."""
    for item in items:
        item.labels = {lang: text for lang, text in item.labels.items() if lang in trial.SHARED}
    return [i for i in items if len(i.labels) > 1 and not any(trial.NUMBER.search(t) for t in i.labels.values())]


def nested(items: list[sample.Item]) -> dict[str, list[sample.Item]]:
    """Half people and half places, every size inside the next."""
    order = sorted(items, key=lambda item: sample.draw("learn", item.name))
    kinds = [[item for item in order if item.kind == kind] for kind in trial.KINDS]
    most = min(map(len, kinds))
    return {
        name: [i for kind in kinds for i in kind[: min(most, (size or 2 * most) // 2)]] for name, size in SIZES.items()
    }


def to_learn(args: argparse.Namespace, archives: list[sample.Item]) -> dict[str, list[sample.Item]]:
    """What is left of the list to learn from, in every size, without anything that meets a test or the gate."""
    learn, develop, gate = (wikidata.known(wikidata.listed_in(name), args.cache) for name in (LEARN, DEVELOP, GATE))
    kept = usable(apart(learn, [*archives, *(i for i in develop if i.kind in trial.KINDS), *gate]))
    sizes = nested(kept)
    print(f"{len(learn)} items to learn from, {len(kept)} kept: {[len(v) for v in sizes.values()]}", file=sys.stderr)
    return sizes


def spelled(items: list[sample.Item], system: str) -> list[misses.Label]:
    where = [(item.name, *label) for item in items for label in sorted(item.labels.items())]
    if system.startswith("R"):
        found = misses.library_readings([(lang, text) for _, lang, text in where])
    else:
        found = [[trial.anyascii_words(text)] for *_, text in where]
    labels = [(name, "0", lang, own) for (name, lang, _), own in zip(where, found, strict=True) if own and own[0]]
    return [label for label in labels if misses.whole(label)]


def learning_tasks(items: list[sample.Item], places: dict[str, Path], reference: Path) -> list[tuple]:
    """What misses.learn needs for a table of every system."""
    labels = {mode: spelled(items, mode) for mode in "RA"}
    counts = {mode: round(PAIR_COUNT * len(found) / PAIR_LABELS) for mode, found in labels.items()}
    return [(system, labels[system[0]], place, reference, counts[system[0]]) for system, place in places.items()]


def score_table(task: tuple[misses.Names, str, Path, argparse.Namespace]) -> np.ndarray:
    people, name, tables, args = task
    os.environ["OMP_NUM_THREADS"] = "1"
    system = name.split(" ")[1]
    mode = "0" if name.endswith("uncharged") else system[0]
    own = argparse.Namespace(**vars(args) | {"work": args.work / f"score {os.getpid()}"})
    scores = people.score(mode, system, tables, own)
    shutil.rmtree(own.work)
    return np.maximum(scores, run.NONE + 1).astype(np.int32)


def compare(names: misses.Names, scores: dict[str, np.ndarray]) -> dict:
    hits = {name: names.hits(s) for name, s in scores.items()}
    langs, draws = run.languages_of(names.pairs), names.draws
    out: dict[str, dict] = {"found": {name: run.share(hit[0], draws.weights) for name, hit in hits.items()}}
    out["pairs"] = {"true": len(names.pairs.true), "random": len(names.pairs.random)}
    for size in ("used", *SIZES):
        ours, small, plain, simple = (hits[f"{size} {system}"] for system in SYSTEMS)
        out[size] = {
            "full over AnyAscii full": draws.gain(ours, plain),
            "full over AnyAscii small": draws.gain(ours, simple),
            "small over AnyAscii small": draws.gain(small, simple),
            "full over the links in use": draws.gain(ours, hits["used R.full"]),
        }
        for words, part in (("one word", names.words <= 1), ("more words", names.words > 1)):
            if part.any():
                out[size][f"full over AnyAscii full, {words}"] = draws.gain(ours, plain, part)
    lead = {size: hits[f"{size} R.full"].astype(np.float32) - hits[f"{size} A.anyplain"] for size in SIZES}
    for size in list(SIZES)[:-1]:
        out[f"all over {size}"] = {
            system: draws.gain(hits[f"all {system}"], hits[f"{size} {system}"]) for system in SYSTEMS
        }
        out[f"all over {size}"]["growth of the lead"] = draws.gain(lead["all"], lead[size])
    out["gain from the charge"] = {s: draws.gain(hits[f"all {s}"], hits[f"all {s} uncharged"]) for s in SYSTEMS[:2]}
    rows = {}
    for lang in trial.SHARED:
        here = (langs == run.LANGUAGES.index(lang)).any(1)
        if here.sum() >= 100:
            rows[lang] = draws.points(lead["all"], here)
    out["all, full over AnyAscii full by language"] = rows
    out["all, full over AnyAscii full without a language"] = {
        lang: draws.points(lead["all"], ~(langs == run.LANGUAGES.index(lang)).any(1)) for lang in trial.SHARED
    }
    out["behind"] = [lang for lang, row in rows.items() if row[2] < 0]
    return out


def shrinking(people: list[sample.Item], args: argparse.Namespace) -> dict[str, list]:
    """The lead of the links in use on more and more people, with every true pair, to see how its range shrinks."""
    order = sorted(people, key=lambda item: sample.draw("subset", item.name))
    parts = {f"{n} people, part {i + 1}": order[i * n : (i + 1) * n] for n in SUBSETS for i in range(len(order) // n)}
    parts[f"all {len(order)} people"] = order
    names = {name: misses.Names(items, "person", len(order)) for name, items in parts.items()}
    systems = {"used R.full": args.reference / "dev", "used A.anyplain": args.anyascii}
    jobs = [(name, system) for name in names for system in systems]
    with ProcessPoolExecutor(4) as pool:
        scored = pool.map(score_table, ((names[name], system, systems[system], args) for name, system in jobs))
        scores = dict(zip(jobs, scored, strict=True))
    out = {}
    for name, inside in names.items():
        ours, plain = (inside.hits(scores[name, system]) for system in systems)
        out[name] = [len(inside.pairs.true), inside.draws.gain(ours, plain)]
    return out


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reference", type=Path, required=True)
    parser.add_argument("--anyascii", type=Path, required=True, help="directory of the tables learned from AnyAscii")
    parser.add_argument("--items", type=Path, required=True, help="items.tsv of collect.py")
    parser.add_argument("--cache", type=Path, required=True, help="where wikidata.py keeps what it fetched")
    parser.add_argument("--work", type=Path, default=readings.ROOT / "build" / "more-names")
    parser.add_argument("--count", action="store_true", help="say how many names there are, and learn and score none")
    parser.add_argument("--links", type=Path, default=readings.ROOT / "build" / "match")
    parser.add_argument("--gate-size", action="store_true", help="only see how the range shrinks with more people")
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    args.work.mkdir(parents=True, exist_ok=True)
    archives = sample.load(args.items)
    develop = [i for i in wikidata.known(wikidata.listed_in(DEVELOP), args.cache) if i.kind in trial.KINDS]
    sample.divide(develop)
    if args.gate_size:
        people = trial.draw_items(args.reference, [copy.deepcopy(item) for item in develop if item.kind == "person"])
        found = json.dumps(shrinking(people, args), indent=1) + "\n"
        if args.out:
            args.out.write_text(found, encoding="utf-8")
        sys.stdout.write(found)
        return
    sizes = to_learn(args, archives)
    tests = {
        DEVELOP: usable(develop),
        **{name: trial.draw(name, args.reference, args.items) for name in ("development", "spent")},
    }
    named = {
        (name, part): misses.Names(items, kind) for name, items in tests.items() for kind, part in trial.KINDS.items()
    }
    for key, names in named.items():
        print(*key, f"{len(names.pairs.true)} true pairs", file=sys.stderr)
    if args.count:
        return
    places = {f"used {s}": args.reference / "dev" if s[0] == "R" else args.anyascii for s in SYSTEMS}
    tasks = []
    for size, items in sizes.items():
        own = {system: args.work / f"{size}.{system}" for system in SYSTEMS}
        places |= {f"{size} {system}": place for system, place in own.items()}
        tasks += learning_tasks(items, own, args.reference)
    tasks.reverse()  # The longest first
    with ProcessPoolExecutor(4) as pool:
        list(pool.map(misses.learn, tasks))
    places |= {f"all {system} uncharged": places[f"all {system}"] for system in SYSTEMS[:2]}
    for names in named.values():
        misses.check_against_library(names, args)
    jobs = [(key, name) for key in named for name in places]
    with ProcessPoolExecutor(4) as pool:
        scored = pool.map(score_table, ((named[key], name, places[name], args) for key, name in jobs))
        scores = dict(zip(jobs, scored, strict=True))
    result = {" ".join(key): compare(names, {n: scores[key, n] for n in places}) for key, names in named.items()}
    text = json.dumps(result, indent=1, ensure_ascii=False) + "\n"
    if args.out:
        args.out.write_text(text, encoding="utf-8")
    sys.stdout.write(text)


if __name__ == "__main__":
    main()

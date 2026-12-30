#!/usr/bin/env python3
"""Learn links and AnyAscii's tables from growing lists of names, and score them on people and places they never met.

The names come from wikidata.py and the trainer from the reference of `make match-reference`, which is not in this
repository. The plan is in trials/2026-12-more-names.md.
"""

import argparse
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


def spelled(items: list[sample.Item], system: str) -> list[misses.Label]:
    where = [(item.name, *label) for item in items for label in sorted(item.labels.items())]
    if system.startswith("R"):
        found = misses.library_readings([(lang, text) for _, lang, text in where])
    else:
        found = [[trial.anyascii_words(text)] for *_, text in where]
    labels = [(name, "0", lang, own) for (name, lang, _), own in zip(where, found, strict=True) if own and own[0]]
    return [label for label in labels if misses.whole(label)]


def score_table(task: tuple[misses.Names, str, Path, argparse.Namespace]) -> np.ndarray:
    people, name, tables, args = task
    os.environ["OMP_NUM_THREADS"] = "1"
    system = name.split(" ")[1]
    own = argparse.Namespace(**vars(args) | {"work": args.work / f"score {os.getpid()}"})
    scores = people.score(system[0], system, tables, own)
    shutil.rmtree(own.work)
    return scores


def compare(names: misses.Names, scores: dict[str, np.ndarray]) -> dict:
    hits = {name: names.found(s) for name, s in scores.items()}
    langs = run.languages_of(names.pairs)
    out: dict[str, dict] = {"found": {name: run.share(hit, names.weights) for name, hit in hits.items()}}
    out["pairs"] = {"true": len(names.pairs.true), "random": len(names.pairs.random)}
    for size in ("used", *SIZES):
        ours, small, plain, simple = (hits[f"{size} {system}"] for system in SYSTEMS)
        out[size] = {
            "full over AnyAscii full": names.points(ours, plain),
            "full over AnyAscii small": names.points(ours, simple),
            "small over AnyAscii small": names.points(small, simple),
            "full over the links in use": names.points(ours, hits["used R.full"]),
        }
        for words, part in (("one word", names.words <= 1), ("more words", names.words > 1)):
            inside = (names.weights[part], names.pairs.groups[part])
            out[size][f"full over AnyAscii full, {words}"] = run.gain(ours[part], plain[part], *inside)
    for size in list(SIZES)[:-1]:
        out[f"all over {size}"] = {
            system: names.points(hits[f"all {system}"], hits[f"{size} {system}"]) for system in SYSTEMS
        }
        ours = hits["all R.full"].astype(float) - hits[f"{size} R.full"]
        out[f"all over {size}"]["growth of the lead"] = names.points(
            ours - hits["all A.anyplain"], -hits[f"{size} A.anyplain"].astype(float)
        )
    rows = {}
    for lang in trial.SHARED:
        here = (langs == run.LANGUAGES.index(lang)).any(1)
        if here.sum() >= 100:
            inside = (names.weights[here], names.pairs.groups[here])
            rows[lang] = run.gain(hits["all R.full"][here], hits["all A.anyplain"][here], *inside)
    out["all, full over AnyAscii full by language"] = rows
    out["behind"] = [lang for lang, row in rows.items() if row[2] < 0]
    return out


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reference", type=Path, required=True)
    parser.add_argument("--anyascii", type=Path, required=True, help="directory of the tables learned from AnyAscii")
    parser.add_argument("--items", type=Path, required=True, help="items.tsv of collect.py")
    parser.add_argument("--cache", type=Path, required=True, help="where wikidata.py keeps what it fetched")
    parser.add_argument("--work", type=Path, default=readings.ROOT / "build" / "more-names")
    parser.add_argument("--count", action="store_true", help="say how many names there are, and learn and score none")
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    args.work.mkdir(parents=True, exist_ok=True)
    archives = sample.load(args.items)
    develop = wikidata.known(wikidata.listed_in(DEVELOP), args.cache)
    learn = wikidata.known(wikidata.listed_in(LEARN), args.cache)
    gate = wikidata.known(wikidata.listed_in(GATE), args.cache)
    kept = usable(apart(learn, [*archives, *develop, *gate]))
    sizes = nested(kept)
    print(f"{len(learn)} items to learn from, {len(kept)} kept: {[len(v) for v in sizes.values()]}", file=sys.stderr)
    tests = {
        "2026-12-wikidata": trial.draw_items(args.reference, [i for i in develop if i.kind in trial.KINDS]),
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
        labels = {mode: spelled(items, mode) for mode in "RA"}
        for system in SYSTEMS:
            places[f"{size} {system}"] = args.work / f"{size}.{system}"
            count = round(PAIR_COUNT * len(labels[system[0]]) / PAIR_LABELS)
            tasks.append((system, labels[system[0]], places[f"{size} {system}"], args.reference, count))
    tasks.reverse()  # The longest first
    with ProcessPoolExecutor(4) as pool:
        list(pool.map(misses.learn, tasks))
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

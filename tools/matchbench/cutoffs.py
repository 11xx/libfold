#!/usr/bin/env python3
"""Fit the cutoffs of links files on names from two sources, and count what passes on names left out of the fit.

The review cutoff lets at most 1 in 10,000 random pairs pass, and the match cutoff at most 1 in 1,000 look-alikes. Each
is the higher of the ones that the two fitting samples ask for, because one source alone sets it too low for another.
The links have to be learned from the names of more_names.py, which stay clear of all but the last sample.
"""

import argparse
import json
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np

import more_names
import readings
import run
import sample
import trial
import wikidata

FIT, LEFT_OUT = ("development", "wikidata"), ("spent", "reference")
RATES = {"review": 1e-4, "match": 1e-3}
NEAREST, LANGUAGE_PAIRS = 5, 8
RANDOM = 5_000_000


def samples(args: argparse.Namespace) -> dict[str, list[sample.Item]]:
    archives = sample.load(args.items)
    sample.divide(archives)
    archives = [item for item in archives if item.kind in trial.KINDS]
    develop = [i for i in wikidata.known(wikidata.listed_in(more_names.DEVELOP), args.cache) if i.kind in trial.KINDS]
    sample.divide(develop)
    learned = wikidata.known(wikidata.listed_in(more_names.LEARN), args.cache)
    reference = more_names.apart(trial.draw_wikidata(args.reference), [*learned, *develop])
    sample.divide(reference)
    return {
        "development": more_names.usable([item for item in archives if item.part in sample.FOLDS]),
        "wikidata": more_names.usable(develop),
        "spent": more_names.usable([item for item in archives if item.part == "blind"]),
        "reference": reference,
    }


def lookalikes(items: list[sample.Item], labels: dict[tuple[str, str], int]) -> np.ndarray:
    """Each item beside the items with the most similar English spelling, in a few pairs of languages."""
    pairs = set()
    items = [item for item in items if readings.words(item.labels.get("en", ""))]
    by_name = {item.name: item for item in items}
    for name, near in sample.neighbours(items).items():
        item = by_name[name]
        for other in near[:NEAREST]:
            options = [(a, b) for a in item.labels for b in other.labels if a != b]
            options.sort(key=lambda pair: sample.draw("look-alike", name, other.name, *pair))
            for a, b in options[:LANGUAGE_PAIRS]:
                if item.labels[a].casefold() != other.labels[b].casefold():
                    ends = ((a, item.labels[a]), (b, other.labels[b]))
                    pairs.add(tuple(sorted(labels.setdefault(end, len(labels)) for end in ends)))
    return np.array(sorted(pairs), np.int32)


def score(task: tuple[str, str, list[sample.Item], Path, Path]) -> tuple[str, str, dict]:
    name, kind, items, links, work = task
    work = work / f"{name}-{kind}"
    work.mkdir(parents=True, exist_ok=True)
    trial.build_scorer(work)
    pairs = sample.pairs(items, 40, RANDOM, close=False, even=True)
    labels = {label: i for i, label in enumerate(pairs.labels)}
    near = lookalikes(items, labels)
    pairs.labels = list(labels)
    which = np.concatenate([pairs.true, pairs.random, near])
    ends = np.cumsum([len(pairs.true), len(pairs.random)])
    found = {}
    for profile in trial.LINKS:
        parts = np.split(trial.score_links(pairs.labels, which, links / f"links.{profile}", work), ends)
        found[profile] = dict(zip(("true", "review", "match"), parts, strict=True))
    return name, kind, found


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reference", type=Path, required=True)
    parser.add_argument("--links", type=Path, required=True, help="directory of links.full and links.small")
    parser.add_argument("--items", type=Path, required=True, help="items.tsv of collect.py")
    parser.add_argument("--cache", type=Path, required=True, help="where wikidata.py keeps what it fetched")
    parser.add_argument("--work", type=Path, default=readings.ROOT / "build" / "cutoffs")
    parser.add_argument("--count", action="store_true", help="say how many names there are, and score none")
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    drawn = samples(args)
    tasks = [
        (name, kind, [item for item in items if item.kind == kind], args.links, args.work)
        for name, items in drawn.items()
        for kind in trial.KINDS
    ]
    for name, kind, items, *_ in tasks:
        print(f"{name}, {kind}: {len(items)} items, {len(lookalikes(items, {}))} look-alikes", file=sys.stderr)
    if args.count:
        return
    with ProcessPoolExecutor(4) as pool:
        scored = {(name, kind): found for name, kind, found in pool.map(score, tasks)}
    out: dict[str, dict] = {}
    for profile in trial.LINKS:
        for kind in trial.KINDS:
            asked = {n: {w: run.cutoff(scored[n, kind][profile][w], r) for w, r in RATES.items()} for n in FIT}
            review = max(asked[name]["review"] for name in FIT)
            chosen = {"review": review, "match": max(review, *(asked[name]["match"] for name in FIT))}
            row = {"asked": asked, "chosen": chosen}
            for name in (*FIT, *LEFT_OUT):
                s = scored[name, kind][profile]
                row[name] = {
                    "random above review": int((s["review"] > chosen["review"]).sum()),
                    "random": len(s["review"]),
                    "look-alikes above match": int((s["match"] > chosen["match"]).sum()),
                    "look-alikes": len(s["match"]),
                    "true above review": round(100 * float((s["true"] > chosen["review"]).mean()), 1),
                    "true above match": round(100 * float((s["true"] > chosen["match"]).mean()), 1),
                }
            out[f"{profile} {kind}"] = row
    text = json.dumps(out, indent=1) + "\n"
    if args.out:
        args.out.write_text(text, encoding="utf-8")
    sys.stdout.write(text)


if __name__ == "__main__":
    main()

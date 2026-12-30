#!/usr/bin/env python3
"""Fit the cutoffs of links files on names from two sources, and count what passes on names left out of the fit.

The review cutoff lets at most 1 in 10,000 random pairs pass, and the match cutoff at most 1 in 1,000 look-alikes. Each
is the higher of the ones that the two fitting samples ask for, because one source alone sets it too low for another.
"""

import argparse
import json
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np

import readings
import run
import sample
import trial

FIT, LEFT_OUT = ("development", "held"), ("spent", "sealed")
RATES = {"review": 1e-4, "match": 1e-3}
NEAREST, LANGUAGE_PAIRS = 5, 8
RANDOM = 1_000_000


def samples(reference: Path, path: Path) -> dict[str, list[sample.Item]]:
    wikidata = trial.draw_wikidata(reference)
    held = [item for item in wikidata if item.source == "held"]
    known = {item.group for item in held}
    return {
        "development": trial.draw("development", reference, path),
        "held": held,
        "spent": trial.draw("spent", reference, path),
        "sealed": [item for item in wikidata if item.source == "sealed" and item.group not in known],
    }


def lookalikes(items: list[sample.Item], labels: dict[tuple[str, str], int]) -> np.ndarray:
    """Each item beside the items with the most similar English spelling, in a few pairs of languages."""
    pairs = set()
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
    pairs = sample.pairs(items, 40, RANDOM, close=False)
    labels = {label: i for i, label in enumerate(pairs.labels)}
    near = lookalikes(items, labels)
    pairs.labels = list(labels)
    which = np.concatenate([pairs.true, pairs.random, near])
    ends = np.cumsum([len(pairs.true), len(pairs.random)])
    found = {}
    for profile in trial.LINKS:
        parts = np.split(trial.score_links(pairs, which, links / f"links.{profile}", work), ends)
        found[profile] = dict(zip(("true", "review", "match"), parts, strict=True))
    return name, kind, found


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reference", type=Path, required=True)
    parser.add_argument("--links", type=Path, default=readings.ROOT / "build" / "match")
    parser.add_argument("--items", type=Path, required=True, help="items.tsv of collect.py")
    parser.add_argument("--work", type=Path, default=readings.ROOT / "build" / "cutoffs")
    parser.add_argument("--count", action="store_true", help="say how many names there are, and score none")
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    drawn = samples(args.reference, args.items)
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
    old = json.loads((args.reference / "dev" / "cutoffs.json").read_text())
    out: dict[str, dict] = {}
    for profile in trial.LINKS:
        for kind, part in trial.KINDS.items():
            asked = {n: {w: run.cutoff(scored[n, kind][profile][w], r) for w, r in RATES.items()} for n in FIT}
            review = max(asked[name]["review"] for name in FIT)
            chosen = {"review": review, "match": max(review, *(asked[name]["match"] for name in FIT))}
            before = {w: int(value * 32) for w, value in zip(RATES, old[f"{profile}/{part}"], strict=True)}
            row = {"asked": asked, "chosen": chosen, "before": before}
            for name in (*FIT, *LEFT_OUT):
                s = scored[name, kind][profile]
                row[name] = {}
                for which, cutoffs in (("chosen", chosen), ("before", before)):
                    row[name][which] = {
                        "random above review": int((s["review"] > cutoffs["review"]).sum()),
                        "random": len(s["review"]),
                        "look-alikes above match": int((s["match"] > cutoffs["match"]).sum()),
                        "look-alikes": len(s["match"]),
                        "true above review": round(100 * float((s["true"] > cutoffs["review"]).mean()), 1),
                        "true above match": round(100 * float((s["true"] > cutoffs["match"]).mean()), 1),
                    }
            out[f"{profile} {kind}"] = row
    text = json.dumps(out, indent=1) + "\n"
    if args.out:
        args.out.write_text(text, encoding="utf-8")
    sys.stdout.write(text)


if __name__ == "__main__":
    main()

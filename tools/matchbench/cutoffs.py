#!/usr/bin/env python3
"""Fit the cutoffs of links files on names from two sources, and count what passes on names left out of the fit.

The review cutoff lets at most 1 in 10,000 random pairs pass, and the match cutoff at most 1 in 1,000 look-alikes. Each
is the higher of the ones that the two fitting samples ask for, because one source alone sets it too low for another.

With --cache it fits the links of gate.py, on other samples and with look-alikes that both have an English name.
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

FIT, LEFT_OUT = ("development", "held"), ("spent", "sealed")
MORE_FIT, MORE_LEFT_OUT = ("development", more_names.DEVELOP), ("spent", "reference")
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


def more_samples(args: argparse.Namespace) -> dict[str, list[sample.Item]]:
    """The two samples to fit on, and two that share no spelling and no English last word of a person with them.

    The names of the reference are apart from those that the links learned from too. The others were kept out of the
    learning.
    """
    archives = sample.load(args.items)
    learned = more_names.to_learn(args, archives)["all"]
    listed = wikidata.known(wikidata.listed_in(more_names.DEVELOP), args.cache)
    fresh = [item for item in listed if item.kind in trial.KINDS]
    sample.divide(fresh)
    outside = trial.draw("development", args.reference, args.items)
    fit = dict(zip(MORE_FIT, (outside, more_names.usable(fresh)), strict=True))
    met = [item for items in fit.values() for item in items]
    spent, reference = trial.draw("spent", args.reference, args.items), trial.draw_wikidata(args.reference)
    left_out = (more_names.apart(spent, met), more_names.apart(reference, [*met, *learned]))
    return fit | dict(zip(MORE_LEFT_OUT, left_out, strict=True))


def lookalikes(items: list[sample.Item], labels: dict[tuple[str, str], int], english: bool = False) -> np.ndarray:
    """Each item beside the items with the most similar English spelling, in a few pairs of languages.

    Items without an English spelling all count as alike, unless english leaves them out.
    """
    pairs = set()
    items = [item for item in items if "en" in item.labels or not english]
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


def score(task: tuple[str, str, list[sample.Item], argparse.Namespace]) -> tuple[str, str, dict]:
    name, kind, items, args = task
    links, work = args.links, args.work
    work = work / f"{name}-{kind}"
    work.mkdir(parents=True, exist_ok=True)
    trial.build_scorer(work)
    pairs = sample.pairs(items, 40, trial.RANDOM if args.cache else RANDOM, close=False)
    labels = {label: i for i, label in enumerate(pairs.labels)}
    near = lookalikes(items, labels, english=bool(args.cache))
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
    parser.add_argument("--cache", type=Path, help="where wikidata.py keeps what it fetched, for the links of gate.py")
    parser.add_argument("--work", type=Path, default=readings.ROOT / "build" / "cutoffs")
    parser.add_argument("--count", action="store_true", help="say how many names there are, and score none")
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    fit, left_out = (MORE_FIT, MORE_LEFT_OUT) if args.cache else (FIT, LEFT_OUT)
    drawn = more_samples(args) if args.cache else samples(args.reference, args.items)
    tasks = [
        (name, kind, [item for item in items if item.kind == kind], args)
        for name, items in drawn.items()
        for kind in trial.KINDS
    ]
    for name, kind, items, _ in tasks:
        near = len(lookalikes(items, {}, english=bool(args.cache)))
        print(f"{name}, {kind}: {len(items)} items, {near} look-alikes", file=sys.stderr)
    if args.count:
        return
    with ProcessPoolExecutor(4) as pool:
        scored = {(name, kind): found for name, kind, found in pool.map(score, tasks)}
    old = json.loads((args.reference / "dev" / "cutoffs.json").read_text())
    out: dict[str, dict] = {}
    for profile in trial.LINKS:
        for kind, part in trial.KINDS.items():
            asked = {n: {w: run.cutoff(scored[n, kind][profile][w], r) for w, r in RATES.items()} for n in fit}
            review = max(asked[name]["review"] for name in fit)
            chosen = {"review": review, "match": max(review, *(asked[name]["match"] for name in fit))}
            tried = {"chosen": chosen}
            if not args.cache:
                before = zip(RATES, old[f"{profile}/{part}"], strict=True)
                tried["before"] = {which: int(value * 32) for which, value in before}
            row = {"asked": asked, **tried}
            for name in (*fit, *left_out):
                s = scored[name, kind][profile]
                row[name] = {}
                for which, cutoffs in tried.items():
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

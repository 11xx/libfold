#!/usr/bin/env python3
"""Learn the links for the gate, fix them and their cutoffs, fetch the names of the gate and score them once.

The steps, in this order: --learn, cutoffs.py --cache, --fix, --rehearse, --fetch and --score. The plan is in
blind/2026-12-links-gate.md. What --fix and --fetch write into the file beside it has to be committed before --score.
"""

import argparse
import hashlib
import json
import os
import subprocess
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np

import cutoffs
import engine
import misses
import more_names
import readings
import run
import sample
import trial
import wikidata

GATE, REHEARSAL = more_names.GATE, more_names.DEVELOP
PLAN = wikidata.HERE / "blind" / f"{GATE}.md"
FIXED, RESULT = PLAN.with_suffix(".fixed.json"), PLAN.with_suffix(".json")
OURS, ANYASCII, SIMPLE = ("links.full", "links.small"), trial.RIVALS, tuple(trial.RULES)
TABLES = {"links.full": "R.full", "links.small": "R.small", "anyplain": "A.anyplain", "anysmall": "A.anysmall"}


def learn(args: argparse.Namespace, learned: list[sample.Item]) -> None:
    """A table for each system from all the names there are, and libfold's packed into links files without cutoffs."""
    places = {system: args.work / system for system in TABLES.values()}
    tasks = more_names.learning_tasks(learned, places, args.reference)
    with ProcessPoolExecutor(4) as pool:
        list(pool.map(misses.learn, tasks))
    weights = args.work / "weights"
    (weights / "dev").mkdir(parents=True, exist_ok=True)
    for profile in trial.LINKS:
        for path in (args.work / f"R.{profile}").iterdir():
            (weights / "dev" / path.name).unlink(missing_ok=True)
            (weights / "dev" / path.name).hardlink_to(path)
    subprocess.run([readings.ROOT / "build" / "match_reference", weights, args.work, "tables"], check=True)
    develop = [i for i in wikidata.known(wikidata.listed_in(REHEARSAL), args.cache) if i.kind == "person"]
    sample.divide(develop)
    names = misses.Names(more_names.usable(develop))
    names.which = names.which[: len(names.pairs.true) + misses.CHECKED]
    trial.build_scorer(args.work)
    for profile in trial.LINKS:
        library = trial.score_links(names.pairs, names.which, args.work / f"links.{profile}", args.work)
        reference = names.score("R", f"R.{profile}", args.work / f"R.{profile}", args)
        floor = -(1 << 20)
        if wrong := int((np.maximum(library, floor) != np.maximum(reference, floor)).sum()):
            sys.exit(f"{wrong} scores of links.{profile} differ from the reference's scorer")
        print(f"links.{profile}: {len(library)} scores are those of the reference's scorer")


def digests(work: Path) -> dict[str, str]:
    """One hash for each links file, and one for everything that AnyAscii's tables are read from."""
    found = {}
    for name, system in TABLES.items():
        place = work / system
        table = [work / name] if name in OURS else [place / f"fit.{name}", place / "vocab.A"]
        table += [] if name in OURS else [place / f"{name}.background", place / f"{name}.costs"]
        found[name] = hashlib.sha256(b"".join(path.read_bytes() for path in table)).hexdigest()
    return found


def fix(args: argparse.Namespace) -> None:
    """Write the fitted cutoffs into the links files, and the hashes and the cutoffs beside the plan."""
    fitted = json.loads(args.cutoffs.read_text(encoding="utf-8"))
    chosen = {}
    for links in OURS:
        rows = {kind: fitted[f"{links.removeprefix('links.')} {kind}"]["chosen"] for kind in trial.KINDS}
        chosen[links] = {kind: [row["review"], row["match"]] for kind, row in rows.items()}
        # The files call the kinds people and places.
        trial.with_cutoffs(args.work / links, {"people": chosen[links]["person"], "places": chosen[links]["place"]})
    fixed = {"sha256": digests(args.work), "cutoffs for review and match": chosen}
    FIXED.write_text(json.dumps(fixed, indent=1) + "\n", encoding="utf-8")


def score_rival(task: tuple[misses.Names, str, argparse.Namespace]) -> np.ndarray:
    names, name, args = task
    os.environ["OMP_NUM_THREADS"] = "2"
    own = argparse.Namespace(**vars(args) | {"work": args.work / f"score {name}"})
    return names.score("A", TABLES[name], args.work / TABLES[name], own).astype(np.int32)


def score(names: misses.Names, args: argparse.Namespace) -> dict[str, np.ndarray]:
    found = {name: trial.score_links(names.pairs, names.which, args.work / name, args.work) for name in OURS}
    with ProcessPoolExecutor(2) as pool:
        found |= zip(ANYASCII, pool.map(score_rival, [(names, name, args) for name in ANYASCII]), strict=True)
    run.BUILD = args.work
    lib = engine.library(args.work)
    for name, method in trial.RULES.items():
        found[name] = np.asarray(run.scorer(lib, method, names.pairs.labels, None)(names.which))
    return {name: scores.astype(np.int32) for name, scores in found.items()}


def compare(names: misses.Names, scores: dict[str, np.ndarray]) -> dict:
    draws, count = names.draws, len(names.pairs.true)
    hits = {name: names.hits(s) for name, s in scores.items()}
    langs = run.languages_of(names.pairs)
    out = {
        "true pairs": count,
        "random pairs": len(names.pairs.random),
        "found": {name: run.share(hit[0], draws.weights) for name, hit in hits.items()},
        "cutoff": {name: run.cutoff(s[count:]) for name, s in scores.items()},
    }
    for ours in OURS:
        out[f"{ours} over"] = {name: draws.gain(hits[ours], hits[name]) for name in (*ANYASCII, *SIMPLE)}
    lead = hits["links.full"].astype(np.int8) - hits["anyplain"]
    by_language, without = {}, {}
    for lang in trial.SHARED:
        here = (langs == run.LANGUAGES.index(lang)).any(1)
        by_language[lang] = draws.points(lead, here)
        without[lang] = draws.points(lead, ~here)
    out["links.full over anyplain by language"] = by_language
    out["links.full over anyplain without a language"] = without
    out["behind anyplain"] = [lang for lang, row in by_language.items() if row[2] < 0]
    return out


def at_fixed_cutoffs(
    names: misses.Names, items: list[sample.Item], scores: np.ndarray, links: str, limits: list[int], work: Path
) -> dict:
    """What passes the cutoffs that the links file came with."""
    review, match = limits
    count = len(names.pairs.true)
    labels = {label: i for i, label in enumerate(names.pairs.labels)}
    near = cutoffs.lookalikes(items, labels, english=True)
    others = sample.Pairs(list(labels), *[near] * 3, near[:, 0], near[:, 0])
    alike = trial.score_links(others, near, work / links, work)
    return {
        "random pairs above review, of a million": names.draws.passing(scores[count:], review),
        "random pairs above match, of a million": names.draws.passing(scores[count:], match),
        "look-alikes": len(near),
        "look-alikes above match, in 1,000": round(1000 * float((alike > match).mean()), 2),
        "true pairs above review, in percent": run.share(scores[:count] > review, names.draws.weights),
        "true pairs above match, in percent": run.share(scores[:count] > match, names.draws.weights),
    }


def test(items: list[sample.Item], learned: list[sample.Item], args: argparse.Namespace) -> dict:
    """The names that share nothing with those learned from, scored with every table. Only counts are printed."""
    limits = json.loads(FIXED.read_text(encoding="utf-8"))["cutoffs for review and match"]
    listed = len(items)
    kept = more_names.usable(more_names.apart(items, learned))
    print(f"{listed} items, {len(kept)} left without numbers and what the links learned from", file=sys.stderr)
    trial.build_scorer(args.work)
    out: dict[str, dict] = {}
    for kind in trial.KINDS:
        inside = misses.short([item for item in kept if item.kind == kind])
        names = misses.Names(inside, kind, args.per_pair or len(inside))
        spelled = {lang: sum(lang in item.labels for item in inside) for lang in trial.SHARED}
        out[kind] = {"items": len(inside), "items by language": spelled}
        print(kind, json.dumps(out[kind]), len(names.pairs.true), "true pairs", file=sys.stderr)
        if args.count:
            continue
        scores = score(names, args)
        out[kind] |= compare(names, scores)
        for links in OURS:
            out[kind][f"{links} at its cutoffs"] = at_fixed_cutoffs(
                names, inside, scores[links], links, limits[links][kind], args.work
            )
    return out


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    todo = parser.add_mutually_exclusive_group(required=True)
    todo.add_argument("--learn", action="store_true")
    todo.add_argument("--fix", action="store_true", help="put the cutoffs in the files and write down their hashes")
    todo.add_argument("--rehearse", action="store_true", help=f"score {REHEARSAL} the way the gate will be")
    todo.add_argument("--fetch", action="store_true", help="get the names of the gate and write down their hash")
    todo.add_argument("--score", action="store_true", help="once")
    parser.add_argument("--reference", type=Path, required=True)
    parser.add_argument("--items", type=Path, required=True, help="items.tsv of collect.py")
    parser.add_argument("--cache", type=Path, required=True, help="where wikidata.py keeps what it fetched")
    parser.add_argument("--work", type=Path, required=True, help="where the tables and the links files are kept")
    parser.add_argument("--cutoffs", type=Path, help="what cutoffs.py wrote, for --fix")
    parser.add_argument("--count", action="store_true", help="with --rehearse or --score, only say how many names")
    parser.add_argument("--per-pair", type=int, help="with --rehearse, so many true pairs of two languages, not all")
    parser.add_argument("--out", type=Path, help="with --rehearse")
    args = parser.parse_args()
    args.work.mkdir(parents=True, exist_ok=True)
    if args.per_pair and not args.rehearse:
        parser.error("--per-pair is for --rehearse")
    if args.fix:
        fix(args)
        return
    if args.fetch:
        fixed = json.loads(FIXED.read_text(encoding="utf-8"))
        fixed["sha256"][GATE] = wikidata.exact(GATE, args.cache)[1]
        FIXED.write_text(json.dumps(fixed, indent=1) + "\n", encoding="utf-8")
        return
    learned = more_names.to_learn(args, sample.load(args.items))["all"]
    if args.learn:
        learn(args, learned)
        return
    fixed = json.loads(FIXED.read_text(encoding="utf-8"))["sha256"]
    for name, digest in digests(args.work).items():
        if digest != fixed[name]:
            sys.exit(f"{name} is not the table that was fixed")
    if args.rehearse:
        path = wikidata.listed_in(REHEARSAL)
        items = [item for item in wikidata.known(path, args.cache) if item.kind in trial.KINDS]
    else:
        if RESULT.exists():
            sys.exit(f"{RESULT} exists: the gate is scored once")
        written, digest = wikidata.exact(GATE, args.cache)
        if digest != fixed.get(GATE):
            sys.exit("the names of the gate do not have the hash that was fixed")
        items = sample.load(written)
    text = json.dumps(test(items, learned, args), indent=1, ensure_ascii=False) + "\n"
    out = args.out if args.rehearse else None if args.count else RESULT
    if out:
        out.write_text(text, encoding="utf-8")
    sys.stdout.write(text)


if __name__ == "__main__":
    main()

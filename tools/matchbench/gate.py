#!/usr/bin/env python3
"""Score the links files once on names that nobody has read or scored, beside AnyAscii with the same comparison.

blind/2026-12-links-gate.md says beforehand what each result will change. Everything that could still be tuned is held
to its hash below. --count says how many names there are and scores none.
"""

import argparse
import hashlib
import json
import struct
import sys
from collections import Counter
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np

import collect
import cutoffs
import engine
import learn_files
import misses
import more_names
import readings
import run
import sample
import trial
import wikidata

PLAN = wikidata.listed_in(more_names.GATE).with_suffix(".md")
RESULT = PLAN.with_suffix(".json")
FLOOR = {"person": 450, "place": 270}  # 90 percent of what the list was drawn for
FILES = {"libfold full": "full", "libfold small": "small", "AnyAscii full": "anyplain", "AnyAscii small": "anysmall"}
# The names at their revisions, the spellings that taught the links, and what learn_files.py made of them
HASHES = {
    "names": "",
    "learned": "0695b627921d510f21bc78ad469bc5c0c3273388946562e82e667eeb6d4d2131",
    "links.full": "0e4723c8bdbdf03f256d4af3271bc23b811f3bb7e011072c3d1c6d73f85fda46",
    "links.small": "7d985e3ab54d485b228eab2330a55832ebbc67ebe6aa28e4a8a078031c0980d3",
    "links.anyplain": "4704a0070a620692495e40274dd4d3cd38b681ff26843437991d895bba157a2b",
    "links.anysmall": "bfc3c963e0fce5207e0eeca13fa788977f7e76a8ed2878a2a77c2a137c41b06b",
}


def check(name: str, path: Path) -> None:
    if (found := hashlib.sha256(path.read_bytes()).hexdigest()) != HASHES[name]:
        sys.exit(f"{path} has the hash {found}, not the one the plan was written for")


def names_of(args: argparse.Namespace) -> list[sample.Item]:
    """What is left of the gate once nothing in it shares a spelling, or a person's last word, with the names learned."""
    gate = [i for i in wikidata.known(wikidata.listed_in(more_names.GATE), args.cache) if i.kind in trial.KINDS]
    check("names", args.cache / f"{more_names.GATE}.tsv")
    taught = learn_files.names_learned(args.items, args.learned)
    check("learned", args.learned / f"{more_names.LEARN}.tsv")
    print(f"{len(taught)} items taught the links", file=sys.stderr)
    left = more_names.usable(more_names.apart(gate, taught))
    sample.divide(left)
    print(f"{len(gate)} items listed, {len(left)} left", file=sys.stderr)
    return left


def file_cutoffs(links: Path) -> dict[str, tuple[int, int]]:
    """The last section of a links file, see data/LINKS.md."""
    rows = struct.iter_unpack("<8s2i", links.read_bytes()[-16 * len(trial.KINDS) :])
    return {name.rstrip(b"\0").decode(): (review, match) for name, review, match in rows}


def strangers(pairs: sample.Pairs, above: np.ndarray) -> int:
    """How many different pairs of names the random pairs above a cutoff are."""
    return len(np.unique(np.sort(pairs.owners[pairs.random[above]], axis=1), axis=0))


def score_kind(kind: str, items: list[sample.Item], args: argparse.Namespace) -> dict:
    own = argparse.Namespace(**vars(args) | {"work": args.work / kind})
    own.work.mkdir(parents=True, exist_ok=True)
    run.BUILD = own.work
    trial.build_scorer(own.work)
    pairs = sample.pairs(items, len(items), trial.RANDOM, close=False)
    labels = {label: i for i, label in enumerate(pairs.labels)}
    near = cutoffs.lookalikes(items, labels)
    pairs.labels = list(labels)
    which = np.concatenate([pairs.true, pairs.random, near])
    plain = [(lang, trial.anyascii_words(text)) for lang, text in pairs.labels]
    lib = engine.library(own.work)
    scores = {}
    for name, profile in FILES.items():
        given = (pairs.labels, "") if name.startswith("libfold") else (plain, "AnyAscii")
        scores[name] = trial.score_links(given[0], which, args.links / f"links.{profile}", own.work, given[1])
    for name, method in trial.RULES.items():
        scores[name] = np.asarray(run.scorer(lib, method, pairs.labels, None)(which)).astype(np.int64)
    ends = np.cumsum([len(pairs.true), len(pairs.random)])
    parts = {name: dict(zip(("true", "random", "near"), np.split(s, ends), strict=True)) for name, s in scores.items()}

    draws = run.Draws([pairs])
    hits = {name: draws.hits(s["true"], s["random"]) for name, s in parts.items()}
    out: dict[str, dict] = {
        "size": {"items": len(items), "true": len(pairs.true), "random": len(pairs.random), "look-alikes": len(near)},
        "found": {name: run.share(hit[0], draws.weights) for name, hit in hits.items()},
        "found at 1 in 1,000 look-alikes": {
            name: run.share(s["true"] > run.cutoff(s["near"], 1e-3), draws.weights) for name, s in parts.items()
        },
        "gain": {
            f"libfold {n} over {name}": draws.gain(hits[f"libfold {n}"], hits[name])
            for n in trial.LINKS
            for name in hits
            if name != f"libfold {n}"
        },
    }
    for n in trial.LINKS:
        review, match = file_cutoffs(args.links / f"links.{n}")[trial.KINDS[kind].replace("cities", "places")]
        s = parts[f"libfold {n}"]
        out[f"libfold {n}, cutoffs of the file"] = {
            "random above review": int((s["random"] > review).sum()),
            "of a million": draws.passing(s["random"], review),
            "different pairs of names": strangers(pairs, s["random"] > review),
            "look-alikes above match": int((s["near"] > match).sum()),
            "true above review": run.share(s["true"] > review, draws.weights),
            "true above match": run.share(s["true"] > match, draws.weights),
        }
    langs = run.languages_of(pairs)
    words = np.array([len(text.split()) for _, text in plain])[pairs.true].min(1)
    ours, rival = hits["libfold full"], hits["AnyAscii full"]
    lead = ours.astype(np.int8) - rival
    out["full over AnyAscii full"] = {
        **{name: draws.points(lead, part) for name, part in (("one word", words <= 1), ("more words", words > 1))},
        "by language": {},
        "without a language": {},
        "by pair of scripts": {},
    }
    rows = out["full over AnyAscii full"]
    for lang in trial.SHARED:
        here = (langs == run.LANGUAGES.index(lang)).any(1)
        rows["by language"][lang] = draws.points(lead, here)
        rows["without a language"][lang] = draws.points(lead, ~here)
    out["behind"] = [lang for lang, row in rows["by language"].items() if row[2] < 0]
    scripts = np.array(["/".join(sorted(collect.SCRIPTS[lang])).lower() for lang in run.LANGUAGES])[langs]
    keys = np.array([" and ".join(sorted(pair)) for pair in scripts.tolist()])
    for key in np.unique(keys).tolist():
        here = keys == key
        rows["by pair of scripts"][key] = {
            "true": int(here.sum()),
            "found": run.share(ours[0][here], draws.weights[here]),
            "gain": draws.points(lead, here),
        }
    return out


def verdict(found: dict[str, dict]) -> dict[str, bool]:
    """The rules of the plan, each for people and places together."""
    gains = [kind["gain"] for kind in found.values()]
    rules = {
        f"{n} leads {name}": all(gain[f"libfold {n} over {name}"][1] > 0 for gain in gains)
        for n, name in (("full", "AnyAscii full"), ("full", "AnyAscii small"), ("small", "AnyAscii small"))
    }
    rules |= {
        f"{n} is 5 points over every rule": all(gain[f"libfold {n} over {r}"][1] >= 5 for gain in gains for r in trial.RULES)
        for n in trial.LINKS
    }
    for n in trial.LINKS:
        rows = [(kind["size"], kind[f"libfold {n}, cutoffs of the file"]) for kind in found.values()]
        rules[f"the cutoffs of {n} hold"] = all(
            row["random above review"] <= 2e-4 * size["random"]
            and row["look-alikes above match"] <= 2e-3 * size["look-alikes"]
            for size, row in rows
        )
    return rules


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--links", type=Path, required=True, help="what learn_files.py made")
    parser.add_argument("--items", type=Path, required=True, help="items.tsv of collect.py")
    parser.add_argument("--cache", type=Path, required=True, help="where the names of the gate are kept, no others")
    parser.add_argument("--learned", type=Path, required=True, help="where the names that taught the links are kept")
    parser.add_argument("--work", type=Path, default=readings.ROOT / "build" / "gate")
    parser.add_argument("--count", action="store_true", help="say how many names there are, and score none")
    args = parser.parse_args()
    if not PLAN.exists():
        sys.exit(f"write {PLAN} first: what each result will change")
    if RESULT.exists():
        sys.exit(f"{RESULT} exists: the gate is scored once")
    for profile in FILES.values():
        check(f"links.{profile}", args.links / f"links.{profile}")
    names = names_of(args)
    left = {}
    for kind in trial.KINDS:
        left[kind] = misses.short([item for item in names if item.kind == kind])
        counts = Counter(lang for item in left[kind] for lang in item.labels)
        print(kind, len(left[kind]), {lang: counts[lang] for lang in trial.SHARED})
        if short := [lang for lang in trial.SHARED if counts[lang] < FLOOR[kind]]:
            sys.exit(f"{kind}: below the floor in {' '.join(short)}")
    if args.count:
        return
    with ProcessPoolExecutor(2) as pool:
        found = dict(zip(left, pool.map(score_kind, left, left.values(), [args] * len(left)), strict=True))
    text = json.dumps({"rules": verdict(found), **found}, indent=1, ensure_ascii=False) + "\n"
    RESULT.write_text(text, encoding="utf-8")
    sys.stdout.write(text)


if __name__ == "__main__":
    main()

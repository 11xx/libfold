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
from concurrent.futures import ProcessPoolExecutor, ThreadPoolExecutor
from pathlib import Path

import numpy as np

import collect
import cutoffs
import engine
import even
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
# The names at their revisions, the names that taught the links, and what learn_files.py made of them
HASHES = {
    "names": "c0bf1a38e303442439f1dffc4a42e91eb0c2ea569fdbc852af332702c69be550",
    "taught": "70af4199d5edabd9d637f203750eb12a46d605f3af987bd3bbb28fb8ca357a3c",
    "links.full": "630fb3263fc68406b2832af8018eafb1a7d38512481b55e570423df1ab370c38",
    "links.small": "919978ad19e3744b066b716795423472257f82e060c84ad9996a0e94205168e9",
    "links.anyplain": "9b7125889ee506821cd02feb3ccb8dd8b37d052680940407818dfe46de707906",
    "links.anysmall": "d6de3d4574e43d34174acb76602b48cd36a72884cbdb87e0b8d07d8502ef14a8",
}


def check(name: str, path: Path) -> None:
    if (found := hashlib.sha256(path.read_bytes()).hexdigest()) != HASHES[name]:
        sys.exit(f"{path} has the hash {found}, not the one the plan was written for")


def names_of(args: argparse.Namespace) -> list[sample.Item]:
    """What is left of the gate once nothing in it shares a spelling, or a person's last word, with the names learned."""
    gate = [i for i in wikidata.known(wikidata.listed_in(more_names.GATE), args.cache) if i.kind in trial.KINDS]
    check("names", args.cache / f"{more_names.GATE}.tsv")
    taught = learn_files.names_learned(args.items, args.learned)
    if (found := learn_files.digest(taught)) != HASHES["taught"]:
        sys.exit(f"the names that taught the links have the hash {found}, not the one the plan was written for")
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
    pairs = sample.pairs(items, len(items), trial.RANDOM, close=False, even=True)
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

    draws = even.Even(pairs)
    limits = {name: draws.cutoffs(s["random"]) for name, s in parts.items()}
    found = {name: draws.found(s["true"], limits[name]) for name, s in parts.items()}
    out: dict[str, dict] = {
        "size": {"items": len(items), "true": len(pairs.true), "random": len(pairs.random), "look-alikes": len(near)},
        "found": {name: even.points(rates)[0] for name, rates in found.items()},
        "gain": {
            f"libfold {n} over {name}": even.points(found[f"libfold {n}"], rates)
            for n in trial.LINKS
            for name, rates in found.items()
            if name != f"libfold {n}"
        },
    }
    for n in trial.LINKS:
        review, match = file_cutoffs(args.links / f"links.{n}")[trial.KINDS[kind].replace("cities", "places")]
        s = parts[f"libfold {n}"]
        at_file, at_match = (
            draws.found(s["true"], np.full(len(draws.times), limit)) for limit in (review, match)
        )
        out[f"libfold {n}, cutoffs of the file"] = {
            "of a million random pairs above review": spread(draws.passing(s["random"], review)),
            "different pairs of names among them": strangers(pairs, s["random"] > review),
            "of 1,000 look-alikes above match": 1000 * float((s["near"] > match).mean()),
            "true above review": even.points(at_file)[0],
            "true above match": even.points(at_match)[0],
            "what these names ask for": {"review": int(limits[f"libfold {n}"][0]), "match": run.cutoff(s["near"], 1e-3)},
        }
    ours, rival = found["libfold full"], found["AnyAscii full"]
    words = np.array([len(text.split()) for _, text in plain])[pairs.true].min(1)
    out["full over AnyAscii full"] = rows = {
        name: even.points(
            *(draws.found(parts[n]["true"], limits[n], part) for n in ("libfold full", "AnyAscii full"))
        )
        for name, part in (("one word", words <= 1), ("more words", words > 1))
    }
    rows["by language"] = {lang: even.points(ours, rival, ~draws.without(lang)) for lang in trial.SHARED}
    with ThreadPoolExecutor(4) as pool:
        leads = pool.map(lambda lang: without(draws, parts, lang), trial.SHARED)
        rows["without a language"] = dict(zip(trial.SHARED, leads, strict=True))
    names = ["/".join(sorted(collect.SCRIPTS[lang])).lower() for lang in run.LANGUAGES]
    keys = np.array([" and ".join(sorted(names[i] for i in pair)) for pair in draws.languages.tolist()])
    rows["by pair of scripts"] = {
        key: {"found": even.points(ours, 0.0, keys == key)[0], "gain": even.points(ours, rival, keys == key)}
        for key in np.unique(keys).tolist()
    }
    out["behind"] = [lang for lang, row in rows["by language"].items() if row[2] < 0]
    out["rests on"] = [lang for lang, row in rows["without a language"].items() if row[1] <= 0]
    return out


def spread(values: np.ndarray) -> list[float]:
    return [float(x) for x in (values[0], *np.percentile(values[1:], [2.5, 97.5]))]


def without(draws: even.Even, parts: dict[str, dict[str, np.ndarray]], lang: str) -> list[float]:
    """The lead as if nobody had drawn names in a language, with cutoffs that its random pairs had no part in."""
    kept = draws.without(lang)
    ours, rival = (
        draws.found(parts[name]["true"], draws.cutoffs(parts[name]["random"], kept))
        for name in ("libfold full", "AnyAscii full")
    )
    return even.points(ours, rival, kept)


def verdict(found: dict[str, dict]) -> dict[str, bool]:
    """The rules of the plan, each for people and places together. They go by numbers that nobody has rounded."""
    gains = [kind["gain"] for kind in found.values()]
    rules = {
        f"{n} leads {name}": all(gain[f"libfold {n} over {name}"][1] > 0 for gain in gains)
        for n, name in (("full", "AnyAscii full"), ("full", "AnyAscii small"), ("small", "AnyAscii small"))
    }
    for n in trial.LINKS:
        lows = [gain[f"libfold {n} over {rule}"][1] for gain in gains for rule in trial.RULES]
        rules[f"{n} is 5 points over every rule"] = min(lows) >= 5
        for name, kind in found.items():
            row = kind[f"libfold {n}, cutoffs of the file"]
            rules[f"review of {n} holds for {name}"] = row["of a million random pairs above review"][0] <= 200
            rules[f"match of {n} holds for {name}"] = row["of 1,000 look-alikes above match"] <= 2
    return rules


def rounded(value: object) -> object:
    if isinstance(value, dict):
        return {key: rounded(inner) for key, inner in value.items()}
    if isinstance(value, list):
        return [rounded(inner) for inner in value]
    return round(value, 3) if isinstance(value, float) else value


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
    text = json.dumps({"rules": verdict(found), **rounded(found)}, indent=1, ensure_ascii=False) + "\n"
    RESULT.write_text(text, encoding="utf-8")
    sys.stdout.write(text)


if __name__ == "__main__":
    main()

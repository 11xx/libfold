#!/usr/bin/env python3
"""Score reading systems and comparisons on names, words and titles spelled in two languages.

Without options this is the development test, five folds of names anyone may look at. --leak-check proves that the
names being scored had no part in the learning. --blind scores a sealed sample once. README.md has the rest.
"""

import argparse
import hashlib
import json
import pickle
import sys
from collections.abc import Callable
from pathlib import Path
from typing import NamedTuple

import numpy as np

import collect
import engine
import readings
import sample
import wikidata

HERE = Path(__file__).resolve().parent
BUILD = readings.ROOT / "build" / "matchbench"
LANGUAGES = sorted(collect.SCRIPTS)
NONE = np.iinfo(np.int32).min
RATE = 1e-4

# For each kind: true pairs for a language pair, and whether its few items borrow the random pairs of every kind
KINDS = {
    "person": (40, False),
    "place": (40, False),
    "word": (40, True),
    "Chinese word": (1000, False),
    "Chinese title": (1000, False),
    "Japanese word": (1000, False),
    "Japanese person": (1000, False),
}
BLIND_KINDS = {**KINDS, "title": (40, True)}
# A sample from Wikidata has enough of every kind for random pairs of its own.
WIKIDATA_KINDS = {**dict.fromkeys(("person", "place", "word", "title"), (40, False)), "Japanese person": (1000, False)}
RANDOM, BLIND_RANDOM = 1_000_000, 5_000_000
TRAIN_PER_PAIR, TRAIN_TYPED = 100, 3000


class Method(NamedTuple):
    system: str
    comparison: str
    charge: bool = False  # Charge each reading for how seldom its rank is right
    policy: engine.Policy = engine.POLICY


METHODS = {
    "ten-line-rule": Method("anyascii", "rule"),
    "libfold-0.3-keys": Method("libfold", "keys"),
    "anyascii-letters": Method("anyascii", "letters"),
    "libfold-letters": Method("libfold", "letters"),
    "anyascii-links": Method("anyascii", "links"),
    "icu-links": Method("icu", "links"),
    "uroman-links": Method("uroman", "links"),
    "sudachi-links": Method("sudachi", "links"),
    "libfold-uncharged": Method("libfold", "links"),
    "libfold-links": Method("libfold-own", "links", True),
    "libfold-flat-charge": Method("libfold-own", "links", False, engine.Policy(0, engine.UNIT, 1, 128)),
}
# Ways to weigh several readings of one spelling, for the test of what they do to chance scores
ALTERNATIVES = {
    "anyascii-links": METHODS["anyascii-links"],
    "every reading, free": Method("libfold", "links"),
    "first reading only": Method("libfold", "links", False, engine.Policy(0, 0, 1, 1)),
    "first two readings": Method("libfold", "links", False, engine.Policy(0, 0, 1, 2)),
    "one bit per doubling": Method("libfold", "links", False, engine.Policy(0, engine.UNIT, 1, 128)),
    "best background of all": Method("libfold", "links", False, engine.Policy(1, 0, 1, 128)),
    "learned charge": Method("libfold", "links", True),
    "own conventions, free": Method("libfold-own", "links"),
    "own conventions, learned charge": Method("libfold-own", "links", True),
}
OURS, RIVAL = "libfold-links", "anyascii-links"
SHOWN = (RIVAL, "icu-links", "libfold-uncharged")  # Compared with ours for each language too


def stamp(system: str) -> str:
    source = Path(readings.__file__).read_bytes()
    if system.startswith("libfold"):
        source += readings.CLI.read_bytes()
    return hashlib.sha256(source).hexdigest()[:12]


def cached(system: str, labels: list[tuple[str, str]]) -> list[list[str]]:
    """Readings of the labels, kept between runs of the same build."""
    path = BUILD / f"readings-{system}-{stamp(system)}.pickle"
    known = pickle.loads(path.read_bytes()) if path.exists() else {}
    missing: dict[str, list[str]] = {}
    for lang, text in dict.fromkeys(labels):
        if (lang, text) not in known:
            missing.setdefault(lang, []).append(text)
    for lang, texts in missing.items():
        for text, found in zip(texts, readings.READERS[system](lang, texts), strict=True):
            known[lang, text] = found
    if missing:
        path.write_bytes(pickle.dumps(known))
    return [known[label] for label in labels]


def is_typed(item: sample.Item) -> bool:
    return any("-Latn" in lang for lang in item.labels)


def training_pairs(items: list[sample.Item]) -> tuple[list[tuple[str, str]], np.ndarray]:
    parts = [
        sample.pairs([item for item in items if not is_typed(item)], TRAIN_PER_PAIR, 0, close=False),
        sample.pairs([item for item in items if is_typed(item)], TRAIN_TYPED, 0, close=False),
    ]
    numbers: dict[tuple[str, str], int] = {}
    merged = [np.array([numbers.setdefault(x, len(numbers)) for x in p.labels], np.int32)[p.true] for p in parts]
    return list(numbers), np.concatenate(merged)


def test_pairs(items: list[sample.Item], kinds: dict, random_total: int) -> dict[str, sample.Pairs]:
    pool = [item for item in items if not is_typed(item)]
    found = {}
    for kind, (count, borrow) in kinds.items():
        inside = [item for item in items if item.kind == kind]
        found[kind] = sample.pairs(inside, count, random_total, pool if borrow else None)
    return found


def prepare(items: list[sample.Item]) -> dict:
    """For each fold, training pairs from the other four and the pairs to score."""
    key = (BUILD / "items.tsv").read_bytes() + Path(sample.__file__).read_bytes() + Path(__file__).read_bytes()
    path = BUILD / f"pairs-{hashlib.sha256(key).hexdigest()[:12]}.pickle"
    if path.exists():
        return pickle.loads(path.read_bytes())
    data = {}
    for fold in sample.FOLDS:
        train = [item for item in items if item.part in sample.FOLDS and item.part != fold]
        data[fold] = (
            training_pairs(train),
            test_pairs([item for item in items if item.part == fold], KINDS, RANDOM),
        )
    path.write_bytes(pickle.dumps(data))
    return data


def learn(lib, method: Method, labels: list[tuple[str, str]], true: np.ndarray) -> engine.Links | None:
    if method.comparison != "links":
        return None
    texts = engine.Texts(labels, cached(method.system, labels), LANGUAGES)
    links = engine.train(lib, texts, true, LANGUAGES)
    links.ranks = engine.learn_ranks(lib, texts, true, links) if method.charge else None
    return links


def scorer(lib, method: Method, labels: list[tuple[str, str]], links: engine.Links | None) -> Callable:
    found = cached(method.system, labels)
    if method.comparison == "keys":
        keys = readings.sound_keys(found)
        whole = [frozenset(r.replace(" ", "") for r in group) for group in found]
        return lambda which: np.array(
            [2 * bool(whole[a] & whole[b]) + bool(keys[a] & keys[b]) for a, b in which.tolist()]
        )
    if method.comparison == "rule":
        found = [[letters for r in group if (letters := readings.ten_lines(r))] for group in found]
    texts = engine.Texts(labels, found, LANGUAGES)
    if method.comparison == "links":
        if links.ranks is not None:
            engine.set_costs(texts, links.ranks)
        return lambda which: engine.score(lib, texts, which, links, method.policy)
    return lambda which: engine.score_plain(lib, texts, which, 2 if method.comparison == "rule" else 3)


def score_kinds(lib, method: Method, tests: dict[str, sample.Pairs], links: engine.Links | None) -> dict:
    out = {}
    for kind, pairs in tests.items():
        score = scorer(lib, method, pairs.labels, links)
        known = pairs.close[:, 1] >= 0
        close = np.full(len(pairs.true), NONE, np.int64)
        if known.any():
            close[known] = score(pairs.close[known])
        out[kind] = {"true": score(pairs.true), "random": score(pairs.random), "close": close}
    return out


def cutoff(random: np.ndarray, rate: float = RATE) -> int:
    """The score that no more than this share of random pairs exceed."""
    allowed = int(len(random) * rate)
    return int(np.partition(random, len(random) - allowed - 1)[len(random) - allowed - 1])


def languages_of(pairs: sample.Pairs) -> np.ndarray:
    return np.array([LANGUAGES.index(lang) for lang, _ in pairs.labels])[pairs.true]


def pair_weights(langs: np.ndarray) -> np.ndarray:
    """Each language pair counts alike, however many names it has."""
    _, inverse, counts = np.unique(langs[:, 0] * len(LANGUAGES) + langs[:, 1], return_inverse=True, return_counts=True)
    return 1.0 / counts[inverse]


class Draws:
    """Ranges from drawing whole groups of items again and again, with every cutoff set again in each draw.

    A random pair counts as often as its two items together, one times the other. Whatever is made here has one row for
    the sample as it is and one for each draw.
    """

    COUNT = 1000
    DEPTH = 50  # Cutoffs are first looked for above the score that this many times the rate exceed.

    def __init__(self, tests: list[sample.Pairs]) -> None:
        self.weights = pair_weights(np.concatenate([languages_of(pairs) for pairs in tests]))
        apart = [pairs.owners.astype(np.int64) + (i << 32) for i, pairs in enumerate(tests)]
        known, owners = np.unique(np.concatenate(apart), return_inverse=True)
        starts = np.cumsum([0, *(len(pairs.owners) for pairs in tests)])
        places = list(zip(starts[:-1], tests, strict=True))
        self.groups = np.concatenate([owners[start + pairs.true[:, 0]] for start, pairs in places])
        self.ends = np.concatenate([owners[start + pairs.random] for start, pairs in places])
        generator = np.random.Generator(np.random.PCG64(1))
        size = len(known)
        drawn = generator.multinomial(size, np.full(size, 1.0 / size), size=self.COUNT)
        self.times = np.concatenate([np.ones((1, size)), drawn]).astype(np.float32)
        meetings = np.bincount(self.ends[:, 0] * size + self.ends[:, 1], minlength=size * size)
        together = self.times @ meetings.reshape(size, size).astype(np.float32)
        self.allowed = RATE * np.einsum("ij,ij->i", together, self.times, dtype=np.float64)
        self.shares = self.times[:, self.groups] * self.weights.astype(np.float32)

    def cutoffs(self, random: np.ndarray) -> np.ndarray:
        """The score that no more than the rate of the random pairs of each draw exceed."""
        depth, lowest = self.DEPTH, random.min()
        while True:
            floor = cutoff(random, RATE * depth) if RATE * depth < 1 else lowest
            depth *= 4
            top = np.flatnonzero(random > floor)
            top = top[np.argsort(-random[top], kind="stable")]
            if not len(top):
                if floor == lowest:
                    return np.full(len(self.times), floor)
                continue
            starts = np.flatnonzero(np.r_[True, np.diff(random[top]) != 0])
            values = np.concatenate([random[top][starts].astype(np.int64), [floor]])
            found, enough = [], True
            for times, allowed in zip(np.array_split(self.times, 20), np.array_split(self.allowed, 20), strict=True):
                above = np.add.reduceat(times[:, self.ends[top, 0]] * times[:, self.ends[top, 1]], starts, axis=1)
                over = np.cumsum(above, axis=1, dtype=np.float64) > allowed[:, None]
                found.append(values[np.where(over.any(1), over.argmax(1), len(values) - 1)])
                enough = enough and bool(over.any(1).all())
            # Where too few pairs lie above the floor, the cutoff is further down, unless nothing is.
            if enough or floor == lowest:
                return np.concatenate(found)

    def hits(self, true: np.ndarray, random: np.ndarray) -> np.ndarray:
        """The true pairs above the cutoff of each draw."""
        return true[None, :] > self.cutoffs(random)[:, None]

    def means(self, values: np.ndarray, part: np.ndarray | slice = slice(None)) -> np.ndarray:
        """The weighted mean of what each pair adds, in points, for the sample as it is and for each draw."""
        shares = self.shares[:, part]
        with np.errstate(invalid="ignore"):
            return 100 * np.einsum("ij,ij->i", values[:, part], shares, dtype=np.float64) / shares.sum(1, np.float64)

    @staticmethod
    def span(means: np.ndarray) -> list[float]:
        """The first of those means with the 95% range of the others."""
        return [round(float(x), 2) for x in (means[0], *np.nanpercentile(means[1:], [2.5, 97.5]))]

    def points(self, values: np.ndarray, part: np.ndarray | slice = slice(None)) -> list[float]:
        return self.span(self.means(values, part))

    def gain(self, hits: np.ndarray, rival: np.ndarray, part: np.ndarray | slice = slice(None)) -> list[float]:
        return self.points(hits.astype(np.int8) - rival, part)

    def passing(self, random: np.ndarray, limit: int) -> list[float]:
        """How many of a million random pairs exceed a cutoff that was fixed before, with the 95% range."""
        ends = self.ends[random > limit]
        found = np.einsum("ij,ij->i", self.times[:, ends[:, 0]], self.times[:, ends[:, 1]], dtype=np.float64)
        rates = 1e6 * RATE * found / self.allowed
        return [round(float(x), 1) for x in (rates[0], *np.percentile(rates[1:], [2.5, 97.5]))]


def share(hits: np.ndarray, weights: np.ndarray) -> float:
    return round(100 * float(np.average(hits, weights=weights)), 1)


def report(tests: list[dict[str, sample.Pairs]], scored: dict[str, list[dict]], given: dict | None = None) -> dict:
    """Shares found at one wrong in 10,000 random pairs. given holds cutoffs that were fixed before the test."""
    out: dict[str, dict] = {}
    for kind in tests[0]:
        langs = np.concatenate([languages_of(t[kind]) for t in tests])
        draws = Draws([t[kind] for t in tests])
        weights = draws.weights
        hits = {}
        drawn = {}
        rows = {}
        for method, folds in scored.items():
            true, random, close = (np.concatenate([f[kind][x] for f in folds]) for x in ("true", "random", "close"))
            limit = cutoff(random)
            hits[method] = true > limit
            drawn[method] = draws.hits(true, random)
            known = close > NONE
            wins = (true > close) + 0.5 * (true == close)
            row = {
                "found": share(hits[method], weights),
                "cutoff": limit,
                "beats_close": share(wins[known], weights[known]),
                "close_accepted": round(100 * float(np.average(close[known] > limit, weights=weights[known])), 2),
            }
            if given is not None and kind in given.get(method, {}):
                fixed = given[method][kind]
                row["fixed_cutoff"] = fixed
                row["fixed_found"] = share(true > fixed, weights)
                row["fixed_wrong"] = int((random > fixed).sum())
                row["fixed_allowed"] = int(len(random) * RATE)
            elif len(folds) > 1:
                # A cutoff set on four folds, then counted on the fifth
                parts = [f[kind]["random"] for f in folds]
                row["carried_wrong"] = [
                    int((part > cutoff(np.concatenate(parts[:i] + parts[i + 1 :]))).sum())
                    for i, part in enumerate(parts)
                ]
                row["carried_allowed"] = int(len(parts[0]) * RATE)
            rows[method] = row
        entry = {"pairs": len(langs), "items": len(np.unique(draws.groups)), "methods": rows}
        if RIVAL in hits:
            for method in hits:
                if method != RIVAL:
                    rows[method]["gain_over_anyascii"] = draws.gain(drawn[method], drawn[RIVAL])
                    rows[method]["trailing"] = []
            entry["languages"] = {}
            for number, lang in enumerate(LANGUAGES):
                inside = (langs == number).any(axis=1)
                if inside.sum() >= 30:
                    for method in rows:
                        if method != RIVAL:
                            by = draws.gain(drawn[method], drawn[RIVAL], inside)
                            if by[2] < 0:
                                rows[method]["trailing"].append(lang)
                    entry["languages"][lang] = {
                        "pairs": int(inside.sum()),
                        **{m: share(h[inside], weights[inside]) for m, h in hits.items()},
                    }
                    if OURS in hits:
                        entry["languages"][lang]["gain_over"] = {
                            m: draws.gain(drawn[OURS], drawn[m], inside) for m in SHOWN
                        }
            if OURS in hits:
                entry["gain_over"] = {m: draws.gain(drawn[OURS], drawn[m]) for m in hits if m != OURS}
        out[kind] = entry
    return out


def junk(items: list[sample.Item], fold: str) -> list[sample.Item]:
    """The same items with every spelling of one fold replaced by letters that mean nothing."""
    out = []
    for item in items:
        labels = item.labels
        if item.part == fold:
            labels = {}
            for lang, text in item.labels.items():
                ticket = sample.draw("junk", item.name, lang)
                labels[lang] = "".join(chr(ord("a") + (ticket >> 4 * i) % 26) for i in range(max(3, len(text) % 12)))
        out.append(sample.Item(item.name, item.kind, item.source, labels, item.group, item.part))
    return out


def leak_check(lib, items: list[sample.Item]) -> bool:
    """Links learned for a fold are the same when its names become junk, and differ when another fold does."""
    digests = {}
    versions = {"nothing": items, "the tested fold": junk(items, "fold0"), "another fold": junk(items, "fold1")}
    for name, version in versions.items():
        train = [item for item in version if item.part in sample.FOLDS and item.part != "fold0"]
        links = learn(lib, METHODS[OURS], *training_pairs(train))
        digests[name] = links.digest()
        print(f"junk in {name}: {digests[name]}", flush=True)
    return digests["nothing"] == digests["the tested fold"] != digests["another fold"]


def blind(lib, items: list[sample.Item], title: str, cache: Path) -> None:
    """Score a sealed sample once, with links learned from every fold and cutoffs fixed by the development test.

    A sample with a list of items beside its page comes from Wikidata, any other from the archives.
    """
    plan, result = HERE / "blind" / f"{title}.md", HERE / "blind" / f"{title}.json"
    if not plan.exists():
        sys.exit(f"write {plan} first: what each result will change")
    if result.exists():
        sys.exit(f"{result} exists: a blind sample is scored once")
    development = json.loads((HERE / "development.json").read_text())
    given = {m: {k: development[k]["methods"][m]["cutoff"] for k in KINDS} for m in METHODS}
    listed = plan.with_suffix(".items")
    if listed.exists():
        tests = test_pairs(wikidata.sealed(listed, cache, items), WIKIDATA_KINDS, BLIND_RANDOM)
    else:
        tests = test_pairs([item for item in items if item.part == "blind"], BLIND_KINDS, BLIND_RANDOM)
    train = training_pairs([item for item in items if item.part in sample.FOLDS])
    scored = {}
    for name, method in METHODS.items():
        scored[name] = [score_kinds(lib, method, tests, learn(lib, method, *train))]
        print(name, "done", file=sys.stderr, flush=True)
    found = report([tests], scored, given)
    result.write_text(json.dumps(found, indent=1, ensure_ascii=False) + "\n")


def table(found: dict) -> str:
    kinds = list(found)
    lines = ["| Method | " + " | ".join(kinds) + " |", "|---|" + "---:|" * len(kinds)]
    for method in next(iter(found.values()))["methods"]:
        lines.append(f"| {method} | " + " | ".join(str(found[k]["methods"][method]["found"]) for k in kinds) + " |")
    return "\n".join(lines)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cache", type=Path, default=BUILD / "archives", help="where the pinned archives are kept")
    parser.add_argument("--methods", help="comma-separated names, all by default")
    parser.add_argument("--alternatives", action="store_true", help="compare ways to weigh several readings")
    parser.add_argument("--leak-check", action="store_true")
    parser.add_argument("--blind", metavar="NAME", help="score the sealed sample, once")
    parser.add_argument("--save", action="store_true", help="write the result beside this file")
    args = parser.parse_args()
    BUILD.mkdir(parents=True, exist_ok=True)
    if not (BUILD / "items.tsv").exists():
        collect.write(collect.collect(args.cache, False), BUILD / "items.tsv")
    lib = engine.library(BUILD)
    items = sample.load(BUILD / "items.tsv")
    sample.divide(items)
    if args.leak_check:
        sys.exit(0 if leak_check(lib, items) else "names from the tested fold reached the learning")
    if args.blind:
        blind(lib, items, args.blind, args.cache)
        return
    data = prepare(items)
    methods = ALTERNATIVES if args.alternatives else METHODS
    names = args.methods.split(",") if args.methods else list(methods)
    if OURS in names and not set(SHOWN) <= set(names):
        parser.error(f"{OURS} is compared with {', '.join(SHOWN)}, so name those too")
    scored: dict[str, list[dict]] = {}
    everything = [label for train, tests in data.values() for label in train[0]]
    everything += [label for _, tests in data.values() for pairs in tests.values() for label in pairs.labels]
    for name in names:
        cached(methods[name].system, everything)
        scored[name] = [
            score_kinds(lib, methods[name], tests, learn(lib, methods[name], *train)) for train, tests in data.values()
        ]
        print(name, "done", file=sys.stderr, flush=True)
    found = report([tests for _, tests in data.values()], scored)
    if args.save:
        name = "alternatives.json" if args.alternatives else "development.json"
        (HERE / name).write_text(json.dumps(found, indent=1, ensure_ascii=False) + "\n")
    print(table(found))


if __name__ == "__main__":
    main()

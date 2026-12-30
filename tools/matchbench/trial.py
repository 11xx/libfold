#!/usr/bin/env python3
"""Score links files that were learned elsewhere on development names, beside AnyAscii with the same comparison.

The links and the AnyAscii tables come from the reference of `make match-reference`, which is not in this repository.
Its trainer has to have written fit, background and costs for anyplain and anysmall into ANYASCII first, beside its
vocab.A. The names come from items.tsv of collect.py. Names of the blind parts are never read.
"""

import argparse
import json
import os
import re
import subprocess
import sys
from pathlib import Path

import numpy as np

import engine
import readings
import run
import sample

KINDS = {"person": "people", "place": "cities"}
SHARED = "ar bn de el en fa fr he hi hy ja ka ko lt pl ru ta te th tr uk vi zh".split()
RANDOM = 1_000_000
LINKS = ("full", "small")
RIVALS = ("anyplain", "anysmall")
RULES = {"ten-line-rule": run.METHODS["ten-line-rule"], "libfold-0.3-keys": run.METHODS["libfold-0.3-keys"]}


def plain(text: str) -> str:
    return re.sub(r"\s*[(,\uff08\u060c\u3001].*$", "", text).casefold().strip()


def known_names(reference: Path) -> tuple[set[tuple[str, str]], set[str]]:
    """Every spelling the reference has in each language, and every English word of four letters or more."""
    spellings, english = set(), set()
    for path in sorted((reference / "data").glob("*.json")):
        for labels in json.loads(path.read_text(encoding="utf-8")).values():
            spellings |= {(lang, plain(text)) for lang, text in labels.items()}
            english |= {word for word in readings.words(labels.get("en", "")).split() if len(word) > 3}
    return spellings, english


def draw_items(reference: Path, path: Path) -> list[sample.Item]:
    """Development items that share no spelling with the reference, and no English word."""
    items = sample.load(path)
    sample.divide(items)
    spellings, english = known_names(reference)
    kept = []
    for item in items:
        if item.part not in sample.FOLDS or item.kind not in KINDS:
            continue
        item.labels = {lang: text for lang, text in item.labels.items() if lang in SHARED}
        seen = any((lang, plain(text)) in spellings for lang, text in item.labels.items())
        if len(item.labels) > 1 and not seen and not english & set(readings.words(item.labels.get("en", "")).split()):
            kept.append(item)
    return kept


def anyascii_words(text: str) -> str:
    """The clean-up the reference gives AnyAscii."""
    from anyascii import anyascii

    apart = re.compile("[-=.\u00b7\u30fb,\u060c()]")
    text = apart.sub(" ", anyascii(apart.sub(" ", text)).lower().replace("'", ""))
    return " ".join(word for part in text.split() if (word := re.sub("[^a-z0-9]", "", part)))


def score_links(pairs: sample.Pairs, which: np.ndarray, links: Path, work: Path) -> np.ndarray:
    (work / "labels.tsv").write_text("".join(f"{lang}\t{text}\n" for lang, text in pairs.labels), encoding="utf-8")
    which.astype("<i4").tofile(work / "pairs")
    subprocess.run([work / "trial", links, work / "labels.tsv", work / "pairs", work / "scores"], check=True)
    return np.fromfile(work / "scores", "<i4").astype(np.int64)


def score_rival(pairs: sample.Pairs, which: np.ndarray, name: str, args: argparse.Namespace, kind: str) -> np.ndarray:
    """The reference's own scorer, in the units of the library."""
    place = args.work / "sealed"
    place.mkdir(exist_ok=True)
    lines = (f"{i}\t1\t{lang}\t{anyascii_words(text)}\n" for i, (lang, text) in enumerate(pairs.labels))
    (place / "strings.A").write_text("".join(lines), encoding="utf-8")
    for part in KINDS.values():
        (which if part == KINDS[kind] else which[:0]).astype("<i4").tofile(place / f"pairs.{part}test")
    tables = args.anyascii.resolve()
    settings = {"KS": "a e i o u y w b p f v m n t d th k g h s z sh ch j ts l r ng x ny", "UN": "4", "WK": ".5"}
    settings |= {"NOJOIN": "1", "SEALED": "1", "FROM": f"{tables}/fit.{name}", "RESTORE": f"{tables}/{name}"}
    settings |= {"VOC": f"{tables}/vocab.", "BENCH": name}
    scorer = (args.reference / "code" / "final").resolve()
    subprocess.run([scorer, "A", "0"], cwd=place, env=os.environ | settings, check=True, capture_output=True)
    found = np.fromfile(place / f"out.{name}.{KINDS[kind]}test", "<f4").astype(float)
    return np.maximum(np.rint(found * 32), run.NONE + 1).astype(np.int64)


def score(pairs: sample.Pairs, kind: str, args: argparse.Namespace, lib) -> dict[str, dict[str, np.ndarray]]:
    which = np.concatenate([pairs.true, pairs.random])
    found = {f"links.{name}": score_links(pairs, which, args.links / f"links.{name}", args.work) for name in LINKS}
    found |= {name: score_rival(pairs, which, name, args, kind) for name in RIVALS}
    for name, method in RULES.items():
        found[name] = np.asarray(run.scorer(lib, method, pairs.labels, None)(which)).astype(np.int64)
    return {name: {"true": s[: len(pairs.true)], "random": s[len(pairs.true) :]} for name, s in found.items()}


def summary(pairs: sample.Pairs, scores: dict[str, dict[str, np.ndarray]], fixed: dict[str, list[float]]) -> dict:
    langs = np.array([run.LANGUAGES.index(lang) for lang, _ in pairs.labels])[pairs.true]
    weights = run.pair_weights(langs)
    hits = {name: s["true"] > run.cutoff(s["random"]) for name, s in scores.items()}
    out = {
        "true": len(pairs.true),
        "random": len(pairs.random),
        "groups": len(set(pairs.groups.tolist())),
        "found": {name: run.share(hit, weights) for name, hit in hits.items()},
        "wrong": {name: int((s["random"] > run.cutoff(s["random"])).sum()) for name, s in scores.items()},
        "wrong_at_fixed_cutoff": {n: int((scores[n]["random"] > c[0] * 32).sum()) for n, c in fixed.items()},
        "found_at_fixed_cutoff": {n: run.share(scores[n]["true"] > c[0] * 32, weights) for n, c in fixed.items()},
    }
    for ours in ("links.full", "links.small"):
        out[f"{ours} gains over"] = {
            name: run.gain(hits[ours], hits[name], weights, pairs.groups) for name in hits if name != ours
        }
    behind = {}
    for lang in SHARED:
        here = (langs == run.LANGUAGES.index(lang)).any(1)
        if here.sum() >= 100:
            rows = [run.gain(hits["links.full"][here], hits[n][here], weights[here], pairs.groups[here]) for n in RIVALS]
            behind[lang] = dict(zip(RIVALS, rows, strict=True))
    out["full by language"] = behind
    return out


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reference", type=Path, required=True)
    parser.add_argument("--anyascii", type=Path, required=True, help="directory of the tables learned from AnyAscii")
    parser.add_argument("--links", type=Path, default=readings.ROOT / "build" / "match")
    parser.add_argument("--items", type=Path, required=True, help="items.tsv of collect.py")
    parser.add_argument("--work", type=Path, default=readings.ROOT / "build" / "trial")
    parser.add_argument("--count", action="store_true", help="say how many names there are, and score none")
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    args.work.mkdir(parents=True, exist_ok=True)
    items = draw_items(args.reference, args.items)
    tests = {k: sample.pairs([i for i in items if i.kind == k], 40, RANDOM, close=False) for k in KINDS}
    for kind, pairs in tests.items():
        inside = [item for item in items if item.kind == kind]
        langs = {lang for lang, _ in pairs.labels}
        print(f"{kind}: {len(inside)} items, {len(pairs.true)} true pairs, {len(pairs.random)} random, {len(langs)} languages")
    if args.count:
        return
    source = Path(__file__).with_suffix(".c")
    library = readings.ROOT / "build" / "libfold.a"
    include = readings.ROOT / "include"
    subprocess.run(["cc", "-std=c11", "-O2", "-I", include, source, library, "-o", args.work / "trial"], check=True)
    cutoffs = json.loads((args.reference / "dev" / "cutoffs.json").read_text())
    lib = engine.library(args.work)
    run.BUILD = args.work
    result = {}
    for kind, pairs in tests.items():
        fixed = {f"links.{n}": cutoffs[f"{n}/{KINDS[kind]}"] for n in LINKS}
        result[kind] = summary(pairs, score(pairs, kind, args, lib), fixed)
    text = json.dumps(result, indent=1, ensure_ascii=False) + "\n"
    if args.out:
        args.out.write_text(text, encoding="utf-8")
    sys.stdout.write(text)


if __name__ == "__main__":
    main()

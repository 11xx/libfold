#!/usr/bin/env python3
"""Score links files that were learned elsewhere on names they never met, beside AnyAscii with the same comparison.

The links and the AnyAscii tables come from the reference of `make match-reference`, which is not in this repository.
Its trainer has to have written fit, background and costs for anyplain and anysmall into ANYASCII first, beside its
vocab.A.

--names picks the sample: development names of the match test, its spent fifth, which was scored blind once and is an
ordinary sample since, or the Wikidata names that the reference kept out of its training. The first two come from
items.tsv of collect.py. The links are scored without a charge for several readings, whatever their file says, and with
--charge once more with that charge for each doubling.
"""

import argparse
import json
import os
import random
import re
import struct
import subprocess
import sys
import zlib
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np

import engine
import readings
import run
import sample
import wikidata

KINDS = {"person": "people", "place": "cities"}
SHARED = wikidata.LINKED
RANDOM = 5_000_000
LINKS = ("full", "small")
RIVALS = ("anyplain", "anysmall")
# What the reference sets for its trainer and its scorer
SCORER = {
    "KS": "a e i o u y w b p f v m n t d th k g h s z sh ch j ts l r ng x ny",
    "UN": "4",
    "WK": ".5",
    "NOJOIN": "1",
}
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


def draw_items(reference: Path, items: list[sample.Item]) -> list[sample.Item]:
    """The items that share no spelling with the reference, and no English word."""
    spellings, english = known_names(reference)
    kept = []
    for item in items:
        item.labels = {lang: text for lang, text in item.labels.items() if lang in SHARED}
        seen = any((lang, plain(text)) in spellings for lang, text in item.labels.items())
        if len(item.labels) > 1 and not seen and not english & set(readings.words(item.labels.get("en", "")).split()):
            kept.append(item)
    return kept


NUMBER = re.compile(r"\d|\b[IVX]+\b")


def draw_wikidata(reference: Path) -> list[sample.Item]:
    """The reference's own names that its tables were not learned from, without those that state a number."""
    items = []
    for kind, name in KINDS.items():
        known = json.loads((reference / "data" / f"{name}-dev.json").read_text(encoding="utf-8"))
        order = sorted(known)
        random.Random(284).shuffle(order)
        # The first half was learned from.
        held = {item: known[item] for i, item in enumerate(order) if i >= len(order) * 0.5}
        sealed = json.loads((reference / "data" / f"{name}-sealed.json").read_text(encoding="utf-8"))
        for item, labels in [*held.items(), *((i, v) for i, v in sealed.items() if i not in known)]:
            cut = {lang: re.sub(r"\s*[(,\uff08\u060c\u3001].*$", "", labels[lang]) for lang in labels if lang in SHARED}
            if len(cut) > 1 and not any(NUMBER.search(text) for text in cut.values()):
                items.append(sample.Item(f"{name}:{item}", kind, "held" if item in held else "sealed", cut))
    sample.divide(items)
    return items


def draw(names: str, reference: Path, path: Path | None) -> list[sample.Item]:
    if names == "wikidata":
        return draw_wikidata(reference)
    items = sample.load(path)
    sample.divide(items)
    parts = sample.FOLDS if names == "development" else ("blind",)
    return draw_items(reference, [item for item in items if item.part in parts and item.kind in KINDS])


def with_charge(links: Path, charge: int, out: Path) -> Path:
    """The same links file with another charge for each doubling of the readings."""
    data = bytearray(links.read_bytes())
    data[36:40] = struct.pack("<I", charge)
    data[8:12] = struct.pack("<I", zlib.crc32(data[12:]))
    out.write_bytes(data)
    return out


def with_cutoffs(links: Path, cutoffs: dict[str, tuple[int, int]]) -> None:
    """Write the scores to exceed for review and for a match into a links file, for each kind of name."""
    data = bytearray(links.read_bytes())
    for at in range(len(data) - 16 * len(cutoffs), len(data), 16):
        name = data[at : at + 8].rstrip(b"\0").decode()
        data[at + 8 : at + 16] = struct.pack("<2i", *cutoffs[name])
    data[8:12] = struct.pack("<I", zlib.crc32(data[12:]))
    links.write_bytes(data)


def anyascii_words(text: str) -> str:
    """The clean-up the reference gives AnyAscii."""
    from anyascii import anyascii

    apart = re.compile("[-=.\u00b7\u30fb,\u060c()]")
    text = apart.sub(" ", anyascii(apart.sub(" ", text)).lower().replace("'", ""))
    return " ".join(word for part in text.split() if (word := re.sub("[^a-z0-9]", "", part)))


def build_scorer(work: Path) -> None:
    source = Path(__file__).with_suffix(".c")
    library = readings.ROOT / "build" / "libfold.a"
    include = readings.ROOT / "include"
    subprocess.run(["cc", "-std=c11", "-O2", "-I", include, source, library, "-o", work / "trial"], check=True)


def score_links(pairs: sample.Pairs, which: np.ndarray, links: Path, work: Path) -> np.ndarray:
    (work / "labels.tsv").write_text("".join(f"{lang}\t{text}\n" for lang, text in pairs.labels), encoding="utf-8")
    parts = np.array_split(which, os.cpu_count() or 1)
    running = []
    for i, part in enumerate(parts):
        part.astype("<i4").tofile(work / f"pairs{i}")
        command = [work / "trial", links, work / "labels.tsv", work / f"pairs{i}", work / f"scores{i}"]
        running.append(subprocess.Popen(command))
    if any([process.wait() for process in running]):
        sys.exit(f"the pairs cannot be scored with {links}")
    return np.concatenate([np.fromfile(work / f"scores{i}", "<i4") for i in range(len(parts))]).astype(np.int64)


def score_spellings(spellings: list[str], which: np.ndarray, system: str, tables: Path, args: argparse.Namespace):
    """The reference's own scorer, in the units of the library. A spelling is a language, a tab and its readings."""
    place = args.work / "sealed"
    place.mkdir(parents=True, exist_ok=True)
    mode, name = system.split(".")
    lines = (f"{i}\t1\t{spelling}\n" for i, spelling in enumerate(spellings))
    (place / f"strings.{mode}").write_text("".join(lines), encoding="utf-8")
    which.astype("<i4").tofile(place / "pairs.peopletest")
    which[:0].astype("<i4").tofile(place / "pairs.citiestest")
    tables = tables.resolve()
    settings = SCORER | {"SEALED": "1", "FROM": f"{tables}/fit.{name}", "RESTORE": f"{tables}/{name}"}
    settings |= {"VOC": f"{tables}/vocab.", "BENCH": name}
    scorer = (args.reference / "code" / "final").resolve()
    subprocess.run([scorer, mode, "0"], cwd=place, env=os.environ | settings, check=True, capture_output=True)
    found = np.fromfile(place / f"out.{name}.peopletest", "<f4").astype(float)
    return np.maximum(np.rint(found * 32), run.NONE + 1).astype(np.int64)


def score_rival(pairs: sample.Pairs, which: np.ndarray, name: str, args: argparse.Namespace) -> np.ndarray:
    spellings = [f"{lang}\t{anyascii_words(text)}" for lang, text in pairs.labels]
    return score_spellings(spellings, which, f"A.{name}", args.anyascii, args)


def score(pairs: sample.Pairs, args: argparse.Namespace, lib) -> dict[str, dict[str, np.ndarray]]:
    which = np.concatenate([pairs.true, pairs.random])
    found = {}
    for label, charge in {"": 0, " charged": args.charge}.items() if args.charge else [("", 0)]:
        for name in LINKS:
            links = with_charge(args.links / f"links.{name}", charge, args.work / f"links.{name}")
            found[f"links.{name}{label}"] = score_links(pairs, which, links, args.work)
    found |= {name: score_rival(pairs, which, name, args) for name in RIVALS}
    for name, method in RULES.items():
        found[name] = np.asarray(run.scorer(lib, method, pairs.labels, None)(which)).astype(np.int64)
    return {name: {"true": s[: len(pairs.true)], "random": s[len(pairs.true) :]} for name, s in found.items()}


def summary(pairs: sample.Pairs, scores: dict[str, dict[str, np.ndarray]], fixed: dict[str, list[float]]) -> dict:
    langs = np.array([run.LANGUAGES.index(lang) for lang, _ in pairs.labels])[pairs.true]
    draws = run.Draws([pairs])
    weights = draws.weights
    hits = {name: draws.hits(s["true"], s["random"]) for name, s in scores.items()}
    out = {
        "true": len(pairs.true),
        "random": len(pairs.random),
        "groups": len(set(pairs.groups.tolist())),
        "found": {name: run.share(hit[0], weights) for name, hit in hits.items()},
        "wrong": {name: int((s["random"] > run.cutoff(s["random"])).sum()) for name, s in scores.items()},
        "wrong_at_fixed_cutoff": {n: int((scores[n]["random"] > c[0] * 32).sum()) for n, c in fixed.items()},
        "found_at_fixed_cutoff": {n: run.share(scores[n]["true"] > c[0] * 32, weights) for n, c in fixed.items()},
    }
    ours_all = [name for name in hits if name.startswith("links.")]
    for ours in ours_all:
        out[f"{ours} gains over"] = {name: draws.gain(hits[ours], hits[name]) for name in hits if name != ours}
    for ours in (name for name in ours_all if name.startswith("links.full")):
        rows = {}
        for lang in SHARED:
            here = (langs == run.LANGUAGES.index(lang)).any(1)
            if here.sum() >= 100:
                rows[lang] = {name: draws.gain(hits[ours], hits[name], here) for name in RIVALS}
        out["full by language" + ours.removeprefix("links.full")] = rows
        out["behind" + ours.removeprefix("links.full")] = {
            name: [lang for lang, row in rows.items() if row[name][2] < 0] for name in RIVALS
        }
    return out


def compare(kind: str, pairs: sample.Pairs, args: argparse.Namespace) -> dict:
    args.work /= kind
    args.work.mkdir(parents=True, exist_ok=True)
    build_scorer(args.work)
    cutoffs = json.loads((args.reference / "dev" / "cutoffs.json").read_text())
    run.BUILD = args.work
    fixed = {f"links.{n}": cutoffs[f"{n}/{KINDS[kind]}"] for n in LINKS}
    return summary(pairs, score(pairs, args, engine.library(args.work)), fixed)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reference", type=Path, required=True)
    parser.add_argument("--anyascii", type=Path, required=True, help="directory of the tables learned from AnyAscii")
    parser.add_argument("--links", type=Path, default=readings.ROOT / "build" / "match")
    parser.add_argument("--names", choices=("development", "spent", "wikidata"), default="development")
    parser.add_argument("--items", type=Path, help="items.tsv of collect.py, for all but wikidata")
    parser.add_argument("--charge", type=int, default=0, help="in 32nds of a natural-log unit, besides none")
    parser.add_argument("--work", type=Path, default=readings.ROOT / "build" / "trial")
    parser.add_argument("--count", action="store_true", help="say how many names there are, and score none")
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    args.work.mkdir(parents=True, exist_ok=True)
    if args.names != "wikidata" and args.items is None:
        parser.error("--items is needed")
    items = draw(args.names, args.reference, args.items)
    tests = {k: sample.pairs([i for i in items if i.kind == k], 40, RANDOM, close=False) for k in KINDS}
    for kind, pairs in tests.items():
        inside = [item for item in items if item.kind == kind]
        langs = {lang for lang, _ in pairs.labels}
        sizes = f"{len(pairs.true)} true pairs, {len(pairs.random)} random, {len(langs)} languages"
        print(f"{kind}: {len(inside)} items, {sizes}")
    if args.count:
        return
    with ProcessPoolExecutor(len(tests)) as pool:
        result = dict(zip(tests, pool.map(compare, tests, tests.values(), [args] * len(tests)), strict=True))
    text = json.dumps(result, indent=1, ensure_ascii=False) + "\n"
    if args.out:
        args.out.write_text(text, encoding="utf-8")
    sys.stdout.write(text)


if __name__ == "__main__":
    main()

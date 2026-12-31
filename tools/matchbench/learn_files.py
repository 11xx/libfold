#!/usr/bin/env python3
"""Make the links files: learn them from the names of more_names.py and give them the cutoffs of cutoffs.py, raised where
the gate found one too low.

AnyAscii gets two files of the same kind, learned from the same names, so that gate.py can score every system with the
library. `make links-tools` builds what this needs. The files come out the same every time from the same spellings and
readings, but see known() in wikidata.py on fetching the spellings again. --fold-cli names another build, for the readings
of an older commit.
"""

import argparse
import hashlib
import json
import subprocess
import sys
from collections import Counter
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import misses
import more_names
import readings
import sample
import trial
import wikidata

CUTOFFS = Path(__file__).resolve().parent / "trials" / "2026-12-gate-cutoffs.json"
GATE = Path(__file__).resolve().parent / "blind" / "2026-12-links-gate.json"
# With up to this many names a language is better off with every spelling, see trials/2026-12-new-languages.md
FEW = 256


def names_learned(archives: Path, cache: Path) -> list[sample.Item]:
    """Half people and half places, clear of every name that a test uses."""
    learn, develop, gate = (
        wikidata.known(wikidata.listed_in(name), cache)
        for name in (more_names.LEARN, more_names.DEVELOP, more_names.GATE)
    )
    develop = [item for item in develop if item.kind in trial.KINDS]
    kept = more_names.usable(more_names.apart(learn, [*sample.load(archives), *develop, *gate]))
    return more_names.nested(kept)["all"]


def digest(items: list[sample.Item]) -> str:
    """The SHA-256 of every spelling that teaches, in order."""
    lines = (f"{item.name}\t{lang}\t{text}\n" for item in items for lang, text in sorted(item.labels.items()))
    return hashlib.sha256("".join(lines).encode()).hexdigest()


def vocabulary(labels: list[misses.Label], general: bool) -> str:
    """The spellings of each language, and every spelling for one with few names or for no language in particular."""
    names = Counter(lang for _, _, lang, _ in labels)
    sparse = [lang for lang, count in names.items() if count <= FEW] + [misses.GENERAL] * general
    return misses.sparse_vocabulary(labels, sparse, round(more_names.PAIR_COUNT * len(labels) / more_names.PAIR_LABELS))


def cutoffs_of(profile: str, raised: bool = True) -> list[int]:
    """For people, then for places. The files that the gate scored have the ones that its result had not raised."""
    known, gate = (json.loads(path.read_text()) if path.exists() else {} for path in (CUTOFFS, GATE))
    gate = gate if raised else {}
    found = []
    for kind in trial.KINDS:
        row = known.get(f"{profile} {kind}", {}).get("chosen", {"review": 0, "match": 0})
        for which in ("review", "match"):
            if gate and not gate["rules"].get(f"{which} of {profile} holds for {kind}", True):
                asked = gate[kind][f"libfold {profile}, cutoffs of the file"]["what these names ask for"]
                row[which] = max(row[which], asked[which])
            found.append(row[which])
    return found


def make_file(task: tuple[str, Path, Path], raised: bool = True) -> str:
    system, folder, out = task
    reader, profile = system.split(".")
    command = [readings.ROOT / "build" / "make_links", folder, reader, profile, *map(str, cutoffs_of(profile, raised))]
    return subprocess.run([*command, out / f"links.{profile}"], check=True, capture_output=True, text=True).stdout


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--items", type=Path, required=True, help="items.tsv of collect.py")
    parser.add_argument("--cache", type=Path, required=True, help="where wikidata.py keeps what it fetched")
    parser.add_argument("--work", type=Path, default=readings.ROOT / "build" / "learned", help="for the weights")
    parser.add_argument("--fold-cli", type=Path, default=readings.CLI, help="the build whose readings teach the links")
    parser.add_argument("--general", action="store_true", help="add the row und, for languages that the links lack")
    parser.add_argument("--keep", action="store_true", help="use the weights that are there, for new cutoffs")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    readings.CLI = args.fold_cli
    places = {system: args.work / f"all.{system}" for system in more_names.SYSTEMS}
    if not args.keep:
        items = names_learned(args.items, args.cache)
        print(f"{len(items)} items to learn from, sha256 {digest(items)}", file=sys.stderr)
        labels = {mode: more_names.spelled(items, mode) for mode in "RA"}
        known = {mode: vocabulary(own, args.general and mode == "R") for mode, own in labels.items()}
        with ProcessPoolExecutor(4) as pool:
            tasks = zip(*((s, labels[s[0]], known[s[0]], place) for s, place in places.items()), strict=True)
            list(pool.map(misses.teach, *tasks))
    with ProcessPoolExecutor(4) as pool:
        for found in pool.map(make_file, [(system, place, args.out) for system, place in places.items()]):
            sys.stdout.write(found)


if __name__ == "__main__":
    main()

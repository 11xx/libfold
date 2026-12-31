#!/usr/bin/env python3
"""Make the links files: learn them from the names of more_names.py and give them the cutoffs of cutoffs.py.

AnyAscii gets two files of the same kind, learned from the same names, so that gate.py can score every system with the
library. `make links-tools` builds the two programs that this needs. The files come out the same every time from the
same spellings, but see known() in wikidata.py on fetching those again.
"""

import argparse
import hashlib
import json
import subprocess
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import misses
import more_names
import readings
import sample
import trial
import wikidata

CUTOFFS = Path(__file__).resolve().parent / "trials" / "2026-12-gate-cutoffs.json"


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


def cutoffs_of(profile: str) -> list[int]:
    known = json.loads(CUTOFFS.read_text()) if CUTOFFS.exists() else {}
    rows = [known[f"{profile} {kind}"]["chosen"] if f"{profile} {kind}" in known else {} for kind in trial.KINDS]
    return [row.get(which, 0) for row in rows for which in ("review", "match")]


def make_file(task: tuple[str, Path, Path]) -> str:
    system, folder, out = task
    reader, profile = system.split(".")
    command = [readings.ROOT / "build" / "make_links", folder, reader, profile, *map(str, cutoffs_of(profile))]
    return subprocess.run([*command, out / f"links.{profile}"], check=True, capture_output=True, text=True).stdout


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--items", type=Path, required=True, help="items.tsv of collect.py")
    parser.add_argument("--cache", type=Path, required=True, help="where wikidata.py keeps what it fetched")
    parser.add_argument("--work", type=Path, default=readings.ROOT / "build" / "learned", help="for the weights")
    parser.add_argument("--keep", action="store_true", help="use the weights that are there, for new cutoffs")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    places = {system: args.work / f"all.{system}" for system in more_names.SYSTEMS}
    if not args.keep:
        items = names_learned(args.items, args.cache)
        print(f"{len(items)} items to learn from, sha256 {digest(items)}", file=sys.stderr)
        labels = {mode: more_names.spelled(items, mode) for mode in "RA"}
        counts = {m: round(more_names.PAIR_COUNT * len(v) / more_names.PAIR_LABELS) for m, v in labels.items()}
        tasks = [(system, labels[system[0]], place, counts[system[0]]) for system, place in places.items()]
        with ProcessPoolExecutor(4) as pool:
            list(pool.map(misses.learn, tasks))
    with ProcessPoolExecutor(4) as pool:
        for found in pool.map(make_file, [(system, place, args.out) for system, place in places.items()]):
            sys.stdout.write(found)


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""Time folding, and compare it with another revision on the same machine.

usage: tools/bench.py [--against REVISION] [--limit 1.25]

Without --against, prints nanoseconds per text. With it, builds that revision
beside this tree, runs the two in turn and exits 1 when any operation takes
more than the limit times as long. A slower result is measured again before it
counts, because other work on the machine also slows a run.
"""

import argparse
import collections
import pathlib
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))

import ucd  # noqa: E402

OUT = ROOT / "build" / "bench"
LINES_PER_FILE = 300
ROUNDS = 5
RECHECKS = 3


def script_of(text: str) -> str:
    """The script of the first letter outside ASCII, by its Unicode name."""
    for ch in text:
        if ord(ch) > 0x7F and ch.isalpha():
            word = ucd.name(ch, "OTHER").split()[0].split("-")[0]
            return {"HIRAGANA": "japanese", "KATAKANA": "japanese", "CJK": "han", "LATIN": "accented"}.get(
                word, word.lower())
    return "ascii"


def corpora() -> dict[str, list[str]]:
    """Texts by script from the test corpus, dictionary words, and one long text for each kind that branches."""
    cases = [line.split("\t")[0] for line in (ROOT / "tests/fold_cases.tsv").read_text("utf-8").splitlines()
             if line and not line.startswith("#")]
    grouped = collections.defaultdict(list)
    for text in cases:
        grouped[script_of(text)].append(text)
    found = {script: texts for script, texts in grouped.items() if len(texts) >= 8 and script != "ascii"}

    def keys(path: str) -> list[str]:
        rows = (ROOT / "data/tables" / path).read_text("utf-8").splitlines()
        words = [row.split("\t")[0] for row in rows if row and not row.startswith("#")]
        return words[::max(1, len(words) // LINES_PER_FILE)][:LINES_PER_FILE]

    english = "the quick brown fox can't outrun a lazy dog on the old road".split()
    found["ascii"] = [" ".join(english[(i * k) % len(english)] for k in range(1, 5)).title() for i in range(60)]
    found["japanese-words"] = keys("ja/words.tsv")
    found["japanese-names"] = keys("ja/names.tsv")
    found["chinese-words"] = keys("han/words.tsv")
    found["japanese-long"] = ["".join(found["japanese-words"][:60])]
    found["chinese-long"] = ["".join(found["chinese-words"][:60])]
    found["ascii-long"] = [" ".join(found["ascii"])]
    return found


def build(tree: pathlib.Path, binary: pathlib.Path) -> pathlib.Path:
    subprocess.run(["make", "-s", "-j4", "build/libfold.a"], cwd=tree, check=True)
    subprocess.run(["cc", "-std=c11", "-O2", f"-I{tree}/include", tree / "tools/bench.c", tree / "build/libfold.a",
                    "-o", binary], check=True)
    return binary


def build_revision(revision: str) -> pathlib.Path:
    commit = subprocess.run(["git", "rev-parse", "--verify", f"{revision}^{{commit}}"], cwd=ROOT, check=True,
                            capture_output=True, text=True).stdout.strip()
    binary = OUT / f"bench-{commit}"
    if not binary.exists():
        tree = OUT / "revision"
        shutil.rmtree(tree, ignore_errors=True)
        tree.mkdir(parents=True)
        archive = subprocess.run(["git", "archive", commit], cwd=ROOT, check=True, capture_output=True).stdout
        subprocess.run(["tar", "-x"], cwd=tree, input=archive, check=True)
        if not (tree / "tools/bench.c").exists():
            sys.exit(f"{revision} has no tools/bench.c to build")
        build(tree, binary)
        shutil.rmtree(tree)
    return binary


def measure(binaries: list[pathlib.Path], files: list[pathlib.Path], best: list[dict]) -> None:
    """Keep the fastest time of each (file, operation), running the binaries in turn."""
    for _ in range(ROUNDS):
        for binary, times in zip(binaries, best):
            for line in subprocess.run([binary, *files], check=True, capture_output=True,
                                       text=True).stdout.splitlines():
                path, operation, ns = line.rsplit(" ", 2)
                key = (path, operation)
                times[key] = min(times.get(key, float("inf")), float(ns))


def main() -> None:
    parser = argparse.ArgumentParser(description="Time folding, and compare it with another revision.")
    parser.add_argument("--against", metavar="REVISION")
    parser.add_argument("--limit", type=float, default=1.25)
    args = parser.parse_args()

    OUT.mkdir(parents=True, exist_ok=True)
    files = []
    for name, texts in corpora().items():
        files.append(OUT / f"{name}.txt")
        files[-1].write_text("\n".join(texts) + "\n", encoding="utf-8")
    binaries = [build(ROOT, OUT / "bench")] + ([build_revision(args.against)] if args.against else [])
    best: list[dict] = [{} for _ in binaries]
    measure(binaries, files, best)

    def slower() -> list[tuple]:
        return [key for key in best[0] if args.against and best[0][key] > args.limit * best[1][key]]

    for _ in range(RECHECKS):
        if suspects := {pathlib.Path(path) for path, _ in slower()}:
            measure(binaries, sorted(suspects), best)
    for key, ns in best[0].items():
        change = f"  {ns / best[1][key]:5.2f}x{'  SLOWER' if key in slower() else ''}" if args.against else ""
        print(f"{pathlib.Path(key[0]).stem:<16} {key[1]:<9} {ns:>11,.0f} ns{change}")
    if slower():
        sys.exit(f"{len(slower())} operations take more than {args.limit} times as long as in {args.against}")


if __name__ == "__main__":
    main()

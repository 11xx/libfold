#!/usr/bin/env python3
"""Time folding, and compare it with another revision on the same machine.

usage: tools/bench.py [--against REVISION] [--limit 1.25]

Without --against, prints nanoseconds per text. With it, builds the library of
that revision too, runs both side by side and exits 1 when an operation takes
more than the limit times as long. Both use this tree's tools/bench.c and the
same compiler and flags (CC and CFLAGS), and nothing outside build/bench is
written. The revision must have the interface that tools/bench.c calls.

Other work on the machine slows a run too. A change is therefore the median of
runs taken in pairs, and counts only when a second set of pairs confirms it.
"""

import argparse
import collections
import concurrent.futures
import hashlib
import os
import pathlib
import shlex
import statistics
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))

import ucd  # noqa: E402

OUT = ROOT / "build" / "bench"
COMPILE = [*shlex.split(os.environ.get("CC", "cc")), "-std=c11", "-O2", *shlex.split(os.environ.get("CFLAGS", ""))]
LINES_PER_FILE = 300
PAIRS = 7
CONFIRMATIONS = 2


def script_of(text: str) -> str:
    """The script of the first letter outside ASCII, by its Unicode name."""
    for ch in text:
        if ord(ch) > 0x7F and ch.isalpha():
            word = ucd.name(ch, "OTHER").split()[0].split("-")[0]
            return {"HIRAGANA": "japanese", "KATAKANA": "japanese", "CJK": "han", "LATIN": "accented"}.get(
                word, word.lower())
    return "ascii"


def corpora() -> dict[str, list[str]]:
    """Texts by script from the test corpus, dictionary words, titles, queries and long passages."""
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

    prose = " ".join(path.read_text("utf-8") for path in sorted((ROOT / "docs").glob("*.md")))
    prose = "".join(ch for ch in prose if ch.isascii() and ch != "`").split()
    distinct = list(dict.fromkeys(word.lower() for word in prose if word.isalpha()))
    found["ascii-titles"] = [" ".join(prose[i:i + 4]).title() for i in range(0, 4 * 100, 4)]
    found["ascii-queries"] = [" ".join(distinct[i:i + 2]) for i in range(0, 2 * 100, 2)]
    found["ascii-words"] = distinct[:200]
    found["ascii-passage"] = [" ".join(prose)]
    found["japanese-words"] = keys("ja/words.tsv")
    found["japanese-names"] = keys("ja/names.tsv")
    found["chinese-words"] = keys("han/words.tsv")
    found["japanese-passage"] = ["".join(found["japanese-words"][:60])]
    found["chinese-passage"] = ["".join(found["chinese-words"][:60])]
    other = [found[script] for script in ("accented", "cyrillic", "japanese-names", "chinese-words")]
    found["mixed-titles"] = [f"{found['ascii-titles'][i]} {texts[i % len(texts)]}"
                             for i, texts in enumerate(other * 20)]
    return found


def build(tree: pathlib.Path, binary: pathlib.Path) -> None:
    """Compile a tree's library with this tree's driver."""
    with tempfile.TemporaryDirectory(dir=OUT) as directory:
        def compile_one(source: pathlib.Path) -> str:
            target = f"{directory}/{source.stem}.o"
            subprocess.run([*COMPILE, f"-I{tree}/include", f"-I{tree}/src", "-c", source, "-o", target], check=True)
            return target

        sources = [ROOT / "tools/bench.c", *sorted((tree / "src").glob("*.c"))]
        with concurrent.futures.ThreadPoolExecutor(4) as pool:
            objects = list(pool.map(compile_one, sources))
        subprocess.run([*COMPILE, *objects, "-o", binary], check=True)


def build_revision(revision: str) -> pathlib.Path:
    commit = subprocess.run(["git", "rev-parse", "--verify", f"{revision}^{{commit}}"], cwd=ROOT, check=True,
                            capture_output=True, text=True).stdout.strip()
    recipe = hashlib.sha256(repr(COMPILE).encode() + (ROOT / "tools/bench.c").read_bytes()).hexdigest()[:12]
    binary = OUT / f"bench-{commit[:12]}-{recipe}"
    if not binary.exists():
        with tempfile.TemporaryDirectory(dir=OUT) as tree:
            archive = subprocess.run(["git", "archive", commit, "include", "src"], cwd=ROOT, check=True,
                                     capture_output=True).stdout
            subprocess.run(["tar", "-x"], cwd=tree, input=archive, check=True)
            try:
                build(pathlib.Path(tree), binary)
            except subprocess.CalledProcessError:
                sys.exit(f"{revision} does not build with this tree's tools/bench.c")
    return binary


Times = dict[tuple[str, str], list[float]]


def run(binary: pathlib.Path, files: list[pathlib.Path], times: Times) -> None:
    for line in subprocess.run([binary, *files], check=True, capture_output=True, text=True).stdout.splitlines():
        path, operation, ns = line.rsplit(" ", 2)
        times[path, operation].append(float(ns))


def measure(binaries: list[pathlib.Path], files: list[pathlib.Path]) -> list[Times]:
    """Times of each (file, operation) for each binary, taken in turn and first in turn."""
    times: list[Times] = [collections.defaultdict(list) for _ in binaries]
    for pair in range(PAIRS):
        order = list(zip(binaries, times))
        for binary, found in order if pair % 2 == 0 else reversed(order):
            run(binary, files, found)
    return times


def ratios(new: Times, old: Times) -> dict[tuple[str, str], float]:
    return {key: statistics.median(a / b for a, b in zip(new[key], old[key])) for key in new}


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
    current = OUT / "bench"
    build(ROOT, current)
    if not args.against:
        for key, ns in measure([current], files)[0].items():
            print(f"{pathlib.Path(key[0]).stem:<16} {key[1]:<9} {min(ns):>11,.0f} ns")
        return

    binaries = [current, build_revision(args.against)]
    new, old = measure(binaries, files)
    change = ratios(new, old)
    slower = {key for key, ratio in change.items() if ratio > args.limit}
    for _ in range(CONFIRMATIONS):
        if slower:
            again = ratios(*measure(binaries, sorted({pathlib.Path(path) for path, _ in slower})))
            slower = {key for key in slower if again[key] > args.limit}
            change |= {key: again[key] for key in slower}
    for key, ratio in change.items():
        print(f"{pathlib.Path(key[0]).stem:<16} {key[1]:<9} {min(new[key]):>11,.0f} ns  {ratio:5.2f}x"
              f"{'  SLOWER' if key in slower else ''}")
    if slower:
        sys.exit(f"{len(slower)} operations take more than {args.limit} times as long as in {args.against}")


if __name__ == "__main__":
    main()

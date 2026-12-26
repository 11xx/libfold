"""Check Mandarin readings at dictionary boundaries against another fold-cli.

Given a baseline executable and a candidate, try the dictionary on either
side of frequent words. Also overlay two dictionary entries on a shared
letter and test each division independently. These are probes, not a corpus.
Inspect the readings before treating any difference as a regression.
"""

import argparse
from collections import Counter, defaultdict
from pathlib import Path
import subprocess
import sys


ROOT = Path(__file__).resolve().parent.parent
CONTEXT = (
    "的 了 说 和 我 在 有 从 到 对 是 还 跟 来 去 看 听 很 又 也 要 不 没 一 个 新 老 小 女 大 长 "
    "王 人 年 家 爱 喜欢 看到 中国 音乐 银行 电影 电视剧 传说 传奇 先生 老师 导演 主演 表演 作品 记者 今天 现在 一个 这个 他的"
)


def readings(cli, words):
    data = "".join(word + "\n" for word in words)
    out = subprocess.run([cli, "--conventions", "chinese-pinyin", "--segments"],
                         input=data, text=True, stdout=subprocess.PIPE, check=True)
    return [line.split("\x1f")[1:] for line in out.stdout.splitlines()]


def probes(words):
    starts = defaultdict(list)
    for word in words:
        starts[word[0]].append(word)
        for other in CONTEXT.split():
            yield "before", other, word
            yield "after", word, other
    for word in words:
        for other in starts[word[-1]]:
            yield "left", word, other[1:]
            yield "right", word[:-1], other


def check(args):
    with args.words.open(encoding="utf-8") as source:
        words = sorted({line.split("\t")[0] for line in source if line.strip() and not line.startswith("#")})
    pieces = sorted({s for _, a, b in probes(words) for s in (a, b) if s})
    parts = dict(zip(pieces, readings(args.base, pieces), strict=True))
    stats = defaultdict(Counter)
    batch = []

    def score():
        texts = [a + b for _, a, b in batch]
        comparisons = zip(batch, readings(args.base, texts), readings(args.candidate, texts), strict=True)
        for (kind, a, b), old, new in comparisons:
            if not parts[a] or not parts[b]:
                continue
            wanted = parts[a][0] + parts[b][0]
            counts = stats[kind]
            counts["total"] += 1
            counts["base"] += wanted in old
            counts["candidate"] += wanted in new
            counts["lost"] += wanted in old and wanted not in new
            counts["gained"] += wanted in new and wanted not in old
            if (wanted in old) != (wanted in new) or (args.misses and wanted not in new):
                print(kind, a, b, wanted, old[0] if old else "-", new[0] if new else "-",
                      "lost" if wanted in old else "gained" if wanted in new else "absent", sep="\t")
        batch.clear()

    for kind, a, b in probes(words):
        if a and b:
            batch.append((kind, a, b))
            if len(batch) == 4096:
                score()
    if batch:
        score()
    for kind, counts in stats.items():
        print(kind, dict(counts), file=sys.stderr)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("base", type=Path)
    parser.add_argument("candidate", type=Path)
    parser.add_argument("--words", type=Path, default=ROOT / "data/tables/han/words.tsv")
    parser.add_argument("--misses", action="store_true", help="also print boundaries missed by both readers")
    check(parser.parse_args())

"""Items, their division into parts, and the pairs to score. Everything follows from hashes of the item names."""

import hashlib
from collections.abc import Callable
from dataclasses import dataclass, field
from pathlib import Path

import numpy as np

from readings import words

SALT = "libfold match test 1"
# Development names fall into five folds. Links learned on four are scored on the fifth, so every name serves both ends.
FOLDS = tuple(f"fold{k}" for k in range(5))
PARTS = (*((fold, 16) for fold in FOLDS), ("blind", 20))
# These archives only ever serve the blind sample, so that half of it comes from places no part of the work has seen.
BLIND_SOURCES = {"iso-codes", "sword"}
# The dictionaries hold far more words than a test needs.
LIMITS = {"cc-cedict": 8000, "edict": 6000, "enamdict": 6000}


@dataclass
class Item:
    name: str
    kind: str
    source: str
    labels: dict[str, str] = field(default_factory=dict)
    group: str = ""
    part: str = ""


def draw(*values: object) -> int:
    return int.from_bytes(hashlib.sha256("\t".join(map(str, (SALT, *values))).encode()).digest()[:8], "big")


def load(path: Path) -> list[Item]:
    items: dict[str, Item] = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        name, kind, source, lang, text = line.split("\t")
        items.setdefault(name, Item(name, kind, source)).labels[lang] = text
    kept = [item for item in items.values() if item.source not in LIMITS]
    for source, limit in LIMITS.items():
        titles = [i for i in items.values() if i.source == source and i.kind == "title"]
        others = [i for i in items.values() if i.source == source and i.kind != "title"]
        kept += titles + sorted(others, key=lambda item: draw("limit", item.name))[:limit]
    for item in kept:
        if any("-Latn" in lang for lang in item.labels):
            item.kind = ("Chinese " if "zh" in item.labels else "Japanese ") + item.kind
    return sorted(kept, key=lambda item: item.name)


def divide(items: list[Item]) -> None:
    """Items that share a spelling in one language form a group, and a group is never divided."""
    parent = list(range(len(items)))

    def find(i: int) -> int:
        while parent[i] != i:
            parent[i] = parent[parent[i]]
            i = parent[i]
        return i

    first: dict[tuple[str, str], int] = {}
    place = {item.name: i for i, item in enumerate(items)}
    for i, item in enumerate(items):
        # A full name stays with its family name.
        if item.name.startswith("origin:") and (family := place.get("crater:" + item.name.split()[-1])) is not None:
            parent[max(find(i), find(family))] = min(find(i), find(family))
        for lang, text in item.labels.items():
            key = (lang, words(text) or text.casefold())
            j = find(first.setdefault(key, i))
            parent[max(j, find(i))] = min(j, find(i))
    members: dict[int, list[int]] = {}
    for i in range(len(items)):
        members.setdefault(find(i), []).append(i)
    for root, group in members.items():
        ticket = draw("part", items[root].name) % 100
        part = ""
        for part, share in PARTS:
            if ticket < share:
                break
            ticket -= share
        only_blind = all(items[i].source in BLIND_SOURCES for i in group)
        for i in group:
            items[i].group = items[root].name
            if items[i].source in BLIND_SOURCES:
                items[i].part = "blind" if only_blind or part == "blind" else "unused"
            else:
                items[i].part = part


@dataclass
class Pairs:
    """Pairs of label numbers. True pairs share an item, random pairs do not, and close pairs nearly do."""

    labels: list[tuple[str, str]]
    true: np.ndarray
    random: np.ndarray
    close: np.ndarray
    groups: np.ndarray  # Of each true pair
    owners: np.ndarray  # The group of each label


def spelled_apart(items: list[Item]) -> dict[tuple[str, str], list[Item]]:
    """Items by each pair of languages that spells them differently. A typed spelling only meets its own language."""
    found: dict[tuple[str, str], list[Item]] = {}
    for item in items:
        langs = sorted(item.labels)
        for x, a in enumerate(langs):
            for b in langs[x + 1 :]:
                if "-Latn" in a + b and a.split("-")[0] != b.split("-")[0]:
                    continue
                if item.labels[a].casefold() != item.labels[b].casefold():
                    found.setdefault((a, b), []).append(item)
    return found


def neighbours(items: list[Item]) -> dict[str, list[Item]]:
    """The other items whose English or typed spelling shares most letter pairs. No reading system has a say.

    An item without such a spelling in plain letters has none. The 60 that share the most pairs are ranked by the share
    of all pairs that they have in common, so a shorter spelling that is closer can be left out.
    """
    grams: dict[str, frozenset[str]] = {}
    index: dict[str, list[int]] = {}
    for i, item in enumerate(items):
        spelling = item.labels.get("en") or item.labels.get("ja-Latn") or item.labels.get("zh-Latn") or ""
        text = f"^{words(spelling)}$"
        if text == "^$":
            continue
        grams[item.name] = frozenset(text[k : k + 2] for k in range(len(text) - 1))
        for gram in sorted(grams[item.name]):
            index.setdefault(gram, []).append(i)
    found = {}
    for item in items:
        if item.name not in grams:
            found[item.name] = []
            continue
        shared = np.bincount(np.concatenate([index[gram] for gram in sorted(grams[item.name])]), minlength=len(items))
        likeness = shared / np.array([len(grams[item.name]) + 1])
        order = np.lexsort((np.arange(len(items)), -likeness))[:60]
        order = [i for i in order if shared[i] > 0]
        order = sorted(order, key=lambda i: (-shared[i] / len(grams[items[i].name] | grams[item.name]), i))
        found[item.name] = [items[i] for i in order if items[i].group != item.group]
    return found


def pairs(
    items: list[Item],
    per_pair: int,
    random_total: int,
    others: list[Item] | None = None,
    close: bool = True,
    even: bool = False,
    among: Callable[[str, str], bool] = lambda a, b: True,
) -> Pairs:
    """Pairs of these items. Random pairs may draw on others too, for a kind that has few items of its own.

    Each pair of languages gets random pairs in step with its true ones, or as many as any other if even. A new test should
    ask for even: found counts each pair of languages alike, and otherwise the cutoff doesn't.
    among says which pairs of languages to take.
    """
    others = others or items
    numbers: dict[tuple[str, str], int] = {}
    owners: list[int] = []

    def number(lang: str, item: Item) -> int:
        found = numbers.setdefault((lang, item.labels[lang]), len(numbers))
        if found == len(owners):
            owners.append(group_numbers[item.group])  # Items that share a spelling share a group too
        return found

    chosen = {
        key: sorted(group, key=lambda item: draw("true", *key, item.name))[:per_pair]
        for key, group in sorted(spelled_apart(items).items())
        if len(group) >= 5 and among(*key)
    }
    near = neighbours(items) if close else {}
    true, close_to, groups, rand = [], [], [], []
    group_numbers = {name: i for i, name in enumerate(sorted({item.group for item in [*items, *others]}))}
    pools = {}
    for lang in sorted({lang for key in chosen for lang in key}):
        members = [item for item in others if lang in item.labels]
        pools[lang] = (
            np.array([number(lang, item) for item in members]),
            np.array([group_numbers[item.group] for item in members]),
        )
    total = sum(map(len, chosen.values()))
    for (a, b), group in chosen.items():
        for item in group:
            true.append((number(a, item), number(b, item)))
            groups.append(group_numbers[item.group])
            other = next((o for o in near.get(item.name, []) if b in o.labels), None)
            close_to.append(number(b, other) if other else -1)
        wanted = random_total // len(chosen) if even else random_total * len(group) // total
        generator = np.random.Generator(np.random.PCG64(draw("random", a, b)))
        left = generator.integers(len(pools[a][0]), size=2 * wanted + 100)
        right = generator.integers(len(pools[b][0]), size=2 * wanted + 100)
        apart = pools[a][1][left] != pools[b][1][right]
        rand.append(np.column_stack((pools[a][0][left[apart]], pools[b][0][right[apart]]))[:wanted])
    true_pairs = np.array(true, np.int32)
    return Pairs(
        list(numbers),
        true_pairs,
        np.concatenate(rand).astype(np.int32),
        np.column_stack((true_pairs[:, 0], np.array(close_to, np.int32))),
        np.array(groups, np.int32),
        np.array(owners, np.int32),
    )

#!/usr/bin/env python3
"""Measure the search recipe on names and titles from Unicode CLDR.

usage: measure.py DIRECTORY [--links FILE] [--part dev|reserved] [--sample N] [--cities] [--speed]

DIRECTORY holds cldr-dates-full-49.1.0.tgz and cldr-annotations-full-49.1.0.tgz, the npm packages. Their names are
under the Unicode license, so they are read from there and never copied into this repository.

Cities: the title is a city in one language and the query is the same city in another. Titles: the title is the name of
an emoji, and the query is that name, or two words from inside it, typed another way. Each index also holds the other
cities and emoji names of its language.

With a links file the cities are also searched by sound: in those indexes, with an emoji name after each city, and after
the cities asked for are taken out, when every name offered is wrong. Strangers does the same in one list that holds
nothing but the cities, in all the languages, without any spelling of the city asked for.

One third of the items, picked by hash, is for development. The rest is reserved. Score it once: the results change the
numbers and the misses in README.md, and not the recipe.
"""

from __future__ import annotations

import argparse
import base64
import collections
import concurrent.futures
import copy
import functools
import hashlib
import json
import pathlib
import random
import re
import sys
import tarfile
import time
import unicodedata
from typing import Iterable

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

import search  # noqa: E402

PACKAGES = {
    "cldr-dates-full-49.1.0.tgz":
        "VfalrULQofx8lI88s9KpUk9ADG+XrwsHwXjRpmz5p4MSqE5pjQ/Hkrr0lKiPRWj6rcwPGWU2ZgDPnAtqNHHLGg==",
    "cldr-annotations-full-49.1.0.tgz":
        "2y5gDFjPB7zcOTe2s7Fj2vQI5kR6KuItO77k8xUE56KXYBqZblcb1LcMWypP86gWYknjQZZKY5lldpK2/iWe/A==",
}
LANGUAGES = "ar bg bn cs de el en es fa fi fr he hi hu hy ja ka ko pl pt ru sr sv ta te th tr uk vi zh".split()
SEED = "libfold search recipe 1"
FIRST = 10


@functools.cache
def package(directory: pathlib.Path, name: str) -> dict[str, dict]:
    data = (directory / name).read_bytes()
    if base64.b64encode(hashlib.sha512(data).digest()).decode() != PACKAGES[name]:
        raise SystemExit(f"{name} is not the pinned package")
    found = {}
    with tarfile.open(directory / name) as archive:
        for member in archive:
            match = re.fullmatch(r"package/(?:main|annotations)/([\w-]+)/(?:timeZoneNames|annotations)\.json", member.name)
            if match:
                found[match[1]] = json.load(archive.extractfile(member))
    return found


def cities(directory: pathlib.Path) -> dict[str, dict[str, str]]:
    found: dict[str, dict[str, str]] = {}

    def visit(node: dict, path: str, into: dict[str, str]) -> None:
        for key, value in node.items():
            if key == "exemplarCity":
                into[path] = value
            elif isinstance(value, dict):
                visit(value, f"{path}/{key}", into)

    for language in LANGUAGES:
        into = found[language] = {}
        visit(package(directory, "cldr-dates-full-49.1.0.tgz")[language]["main"][language]["dates"]["timeZoneNames"]["zone"],
              "", into)
    return found


def emoji(directory: pathlib.Path, language: str) -> dict[str, str]:
    rows = package(directory, "cldr-annotations-full-49.1.0.tgz")[language]["annotations"].get("annotations", {})
    names: dict[str, str] = {}
    for key, row in rows.items():
        if row.get("tts") and row["tts"][0] not in names.values():
            names[key] = row["tts"][0]
    return names


def number(*parts: str) -> int:
    return int.from_bytes(hashlib.sha256("\x1f".join((SEED, *parts)).encode()).digest()[:8], "big")


def in_part(item: str, part: str) -> bool:
    return (number("part", item) % 3 == 0) == (part == "dev")


def plain_letters(text: str) -> str:
    return "".join(ch for ch in unicodedata.normalize("NFD", text) if not unicodedata.combining(ch))


def typed_ways(title: str, item: str) -> dict[str, str]:
    """A title typed in the ways a person might, each made by rule."""
    pick = random.Random(number("way", item, title))
    words = title.lower().split()
    ways = {"as written": title}
    if plain_letters(title) != title and all("LATIN" in unicodedata.name(ch, "") for ch in title if ch.isalpha()):
        ways["without accents"] = plain_letters(title)
    if len(words) > 1:
        gap = pick.randrange(1, len(words))
        ways["one space left out"] = " ".join(words[:gap]) + " ".join(words[gap:])
    split = one_space_more(words, pick)
    if split:
        ways["one space too many"] = split
    if len(words[-1]) >= 5:
        ways["last word unfinished"] = " ".join([*words[:-1], words[-1][:max(3, len(words[-1]) // 2)]])
    return ways


def one_space_more(words: list[str], pick: random.Random) -> str:
    long = [i for i, word in enumerate(words) if len(word) >= 6 and word.isalpha()]
    if not long:
        return ""
    i = pick.choice(long)
    cut = pick.randrange(3, len(words[i]) - 2)
    return " ".join([*words[:i], words[i][:cut], words[i][cut:], *words[i + 1:]])


def part_ways(title: str, item: str) -> tuple[tuple[str, str], dict[str, str]]:
    """Two neighbouring words from inside a title of four or more, and how a person might type them."""
    pick = random.Random(number("part", item, title))
    words = search.written(title).split()
    if len(words) < 4:
        return ("", ""), {}
    at = pick.randrange(1, len(words) - 2)
    first, second = words[at:at + 2]
    ways = {"as written": f"{first} {second}", "other order": f"{second} {first}", "one space left out": first + second}
    split = one_space_more([first, second], pick)
    if split:
        ways["one space too many"] = split
    return (first, second), ways


class Plain:
    """SQLite alone: unicode61 without accents, every word required, the last one unfinished if nothing else matches."""

    def __init__(self, records: list[tuple[int, str, list[str]]]) -> None:
        self.db = search.sqlite3.connect(":memory:")
        self.db.execute("CREATE VIRTUAL TABLE words USING fts5(title, supplied, tokenize='unicode61 remove_diacritics 2')")
        self.db.executemany("INSERT INTO words (rowid, title, supplied) VALUES (?, ?, ?)",
                            [(id_, title, " ".join(supplied)) for id_, title, supplied in records])

    def ids(self, text: str) -> list[int]:
        words = re.findall(r"\w+", text)
        return self.run(" AND ".join(f'"{word}"' for word in words))

    def run(self, words: str) -> list[int]:
        found: dict[int, None] = {}
        for match in (words, words + " *") if words else ():
            for id_, in self.db.execute("SELECT rowid FROM words WHERE words MATCH ? ORDER BY length(title), rowid LIMIT ?",
                                        (match, FIRST)):
                found[id_] = None
        return list(found)[:FIRST]


class Listed(Plain):
    """What docs/search.md shows for SQLite: a flat list of fold_tokens, queried with the words of the primary fold."""

    def __init__(self, records: list[tuple[int, str, list[str]]], fold: search.Fold) -> None:
        self.fold = fold
        self.db = search.sqlite3.connect(":memory:")
        self.db.execute("CREATE VIRTUAL TABLE words USING fts5(tokens, title UNINDEXED, tokenize='ascii')")
        self.db.executemany("INSERT INTO words (rowid, tokens, title) VALUES (?, ?, ?)", [
            (id_, " ".join(word for text in (title, *supplied) for word, _ in fold.spell(text).tokens), title)
            for id_, title, supplied in records])

    def ids(self, text: str) -> list[int]:
        paths = self.fold.spell(text).paths
        return self.run(" AND ".join(f'"{word.text}"' for word in paths[0]) if paths else "")


class Recipe:
    def __init__(self, index: search.Index, without: str = "") -> None:
        self.index, self.without = index, without

    def ids(self, text: str) -> list[int]:
        kept = search.groupings, search.WHOLE, search.BEGINS, search.WORDS, self.index.fold
        if self.without == "typed words joined":
            search.groupings = lambda path: [[word.text for word in path]]
        elif self.without == "title words joined":
            search.WORDS = search.WORDS.replace("words MATCH ?", "words MATCH '{title readings supplied} : (' || ? || ')'")
        elif self.without == "whole titles first":
            search.WHOLE, search.BEGINS = (sql.replace("WHERE", "WHERE 0 AND (").replace(" GROUP BY", ") GROUP BY").replace(
                " ORDER BY size", ") ORDER BY size") for sql in (search.WHOLE, search.BEGINS))
        elif self.without == "usual keyboard spelling":
            self.index.fold = FirstPath(self.index.fold)
        try:
            return [hit.id for hit in self.index.search(text, FIRST).hits]
        finally:
            search.groupings, search.WHOLE, search.BEGINS, search.WORDS, self.index.fold = kept


class FirstPath:
    def __init__(self, fold: search.Fold) -> None:
        self.fold = fold

    def spell(self, text: str) -> search.Spelled:
        spelled = self.fold.spell(text)
        return spelled._replace(paths=spelled.paths[:1])


ABLATIONS = ("whole titles first", "typed words joined", "title words joined", "usual keyboard spelling")


def holds(title: str, pair: tuple[str, str]) -> bool:
    words = search.written(title).split()
    return pair in zip(words, words[1:])


def indexes(records: Iterable[tuple[int, str, list[str]]], fold: search.Fold,
            links: pathlib.Path | None) -> tuple[search.Index, search.Index | None]:
    """An index, and the same one searched by sound too."""
    linked = search.Index(fold=fold, links=search.Links(fold, links) if links else None)
    linked.add(records)
    plain = copy.copy(linked)
    plain.links = None
    return plain, linked if links else None


def offers(index: search.Index, text: str) -> int:
    """Records offered for the sound of a text."""
    return sum(hit.how == "sounds like" for hit in index.search(text, FIRST).hits)


Job = tuple[pathlib.Path, str, str, int, pathlib.Path | None, bool]


def measure(job: Job) -> tuple[collections.Counter, list[tuple]]:
    """Score one title language. Counts are by task, method and outcome."""
    directory, part, language, sample, links, only = job
    towns = cities(directory)
    names = emoji(directory, language)
    items = [*towns[language].items(), *names.items()]
    ids = {item: i for i, (item, _) in enumerate(items, start=1)}
    records = [(ids[item], title, []) for item, title in items]
    english = [(id_, title, [towns["en"][item]] if item in towns["en"] and language != "en" else [])
               for (id_, title, _), (item, _) in zip(records, items)]
    fold = search.Fold()
    index, linked = indexes(records, fold, links)
    helped, helped_linked = indexes(english, fold, links)
    methods = {"SQLite alone": Plain(records), "flat list": Listed(records, fold), "recipe": Recipe(index),
               **{f"without {name}": Recipe(index, name) for name in ABLATIONS}}
    supplied = {"SQLite alone": Plain(english), "flat list": Listed(english, fold), "recipe": Recipe(helped)}
    longer = {}
    if linked:
        methods["with links"], supplied["with links"] = Recipe(linked), Recipe(helped_linked)
        pick = random.Random(number("longer", language))
        more = list(names.values())
        first, second = indexes([(ids[item], f"{title} {pick.choice(more)}" if item in towns[language] else title, [])
                                 for item, title in items], fold, links)
        longer = {"recipe": Recipe(first), "with links": Recipe(second)}
    written = collections.defaultdict(set)
    for item, title in items:
        written[search.written(title)].add(ids[item])

    queries = []
    for other in LANGUAGES:
        for item, title in towns[language].items():
            if other != language and in_part(item, part) and item in towns[other]:
                kind = ("English to other" if other == "en" else "other to English" if language == "en" else "other to other")
                queries.append((number("city", language, other, item), f"city, {kind}", written[search.written(title)], title,
                                towns[other][item]))
    for item, title in names.items():
        if in_part(item, part) and not only:
            for way, text in typed_ways(title, item).items():
                queries.append((number("title", language, way, item), f"title, {way}", written[search.written(title)], title,
                                text))
            pair, ways = part_ways(title, item)
            for way, text in ways.items():
                right = {ids[key] for key, name in items if holds(name, pair)}
                queries.append((number("part", language, way, item), f"two words of a title, {way}", right, title, text))
    by_task = collections.defaultdict(list)
    for _, task, *query in sorted(queries, key=lambda query: query[0]):
        by_task[task].append(query)

    counts: collections.Counter = collections.Counter()
    misses = []
    for task, chosen in by_task.items():
        # Only one index has English titles, so it answers more of the queries that need one.
        for right, title, text in chosen[:sample * (10 if task == "city, other to English" else 1)]:
            runs = [(task, methods)]
            if task.startswith("city") and "en" not in (language,):
                runs.append((task + ", English supplied", supplied))
            if task.startswith("city") and longer:
                runs.append((task + ", in a longer title", longer))
            for label, tried in runs:
                for method, finder in tried.items():
                    found = finder.ids(text)
                    place = next((i for i, id_ in enumerate(found) if id_ in right), None)
                    counts[label, method, "queries"] += 1
                    counts[label, method, "first"] += place == 0
                    counts[label, method, "three"] += place is not None and place < 3
                    counts[label, method, "listed"] += place is not None
                    counts[label, method, "wrong"] += place != 0 and bool(found)
                    if method == ("with links" if links else "recipe") and place is None:
                        misses.append((label, language, title, text))
    if linked:
        for item in towns[language]:
            if in_part(item, part):
                linked.remove(ids[item])
        for task, chosen in by_task.items():
            if task.startswith("city"):
                for _, _, text in chosen[:sample]:
                    offered = offers(linked, text)
                    counts["absent"] += 1
                    counts["absent, offers"] += offered
                    counts["absent, searches with an offer"] += offered > 0
    return counts, misses


def strangers(directory: pathlib.Path, part: str, links: pathlib.Path, count: int = 500) -> None:
    """Wrong names offered in a list of nothing but names, most of which could be spelled like the typed one."""
    towns = cities(directory)
    items: dict[str, set[str]] = collections.defaultdict(set)
    for names in towns.values():
        for item, title in names.items():
            items[title].add(item)
    titles = sorted(items, key=lambda title: number("strangers", title))
    _, index = indexes([(i, title, []) for i, title in enumerate(titles)], search.Fold(), links)
    held = collections.defaultdict(set)
    for i, title in enumerate(titles):
        for item in items[title]:
            held[item].add(i)
    typed = [title for title in titles if all(in_part(item, part) for item in items[title])][:count]
    offered = []
    for title in typed:
        own = [(i, titles[i], []) for i in sorted(set().union(*(held[item] for item in items[title])))]
        for i, _, _ in own:
            index.remove(i)
        offered.append(offers(index, title))
        index.add(own)
    print(f"{len(titles)} city names in one list, {len(typed)} searches: "
          f"{100 * sum(map(bool, offered)) / len(typed):.1f}% offer another city, "
          f"{sum(offered) / len(typed):.2f} offers a search")


def speed(directory: pathlib.Path, links: pathlib.Path | None, count: int) -> None:
    rows = [(language, title) for language in package(directory, "cldr-annotations-full-49.1.0.tgz")
            for title in emoji(directory, language).values()]
    rows = sorted(rows, key=lambda row: number("speed", *row))[:count]
    begin = time.process_time()
    index, linked = indexes([(i, title, []) for i, (_, title) in enumerate(rows, start=1)], search.Fold(), links)
    built = time.process_time() - begin
    pages, size = (index.db.execute(f"PRAGMA {name}").fetchone()[0] for name in ("page_count", "page_size"))
    letters = sum(len(title.encode()) for _, title in rows)
    print(f"{len(rows)} titles, {letters / 1e6:.1f} MB of text: index {pages * size / 1e6:.0f} MB, "
          f"built in {built:.0f} s. All times are processor time.")
    towns = [title for names in cities(directory).values() for title in names.values()]
    towns = sorted(set(towns), key=lambda title: number("speed", title))[:100]
    for name, texts in (("whole titles", [title for _, title in rows[:100]]),
                        ("first 1 letter", [title[:1] for _, title in rows[:100]]),
                        ("first 3 letters", [title[:3] for _, title in rows[:100]]), ("cities", towns)):
        for label, tried in (("", index), (", with links", linked)) if linked else (("", index),):
            times = []
            for text in texts:
                begin = time.process_time()
                tried.search(text)
                times.append((time.process_time() - begin) * 1000)
            times.sort()
            print(f"  {name + label}: median {times[len(times) // 2]:.1f} ms, "
                  f"95% within {times[len(times) * 95 // 100]:.1f} ms, slowest {times[-1]:.0f} ms")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("directory", type=pathlib.Path)
    parser.add_argument("--part", choices=("dev", "reserved"), default="dev")
    parser.add_argument("--sample", type=int, default=100, help="queries for each task and title language")
    parser.add_argument("--misses", type=pathlib.Path, help="write what was missed to this file")
    parser.add_argument("--links", type=pathlib.Path, help="search by sound too, with this links file")
    parser.add_argument("--cities", action="store_true", help="leave out the titles typed another way")
    parser.add_argument("--speed", type=int, nargs="*", metavar="TITLES", help="time lists of these sizes")
    parser.add_argument("--jobs", type=int, default=4)
    args = parser.parse_args()
    if args.speed is not None:
        for count in args.speed or (4_000, 100_000):
            speed(args.directory, args.links, count)
        return
    total: collections.Counter = collections.Counter()
    misses = []
    jobs = [(args.directory, args.part, language, args.sample, args.links, args.cities) for language in LANGUAGES]
    with concurrent.futures.ProcessPoolExecutor(args.jobs) as pool:
        for counts, missed in pool.map(measure, jobs):
            total.update(counts)
            misses += missed
    print(f"{args.part} items, percent of queries. First: the right title came first. Three: it was in the first "
          f"three. Listed: it was in the first {FIRST}. Wrong: another title came first.")
    scored = [key for key in total if isinstance(key, tuple)]
    print(f"{'':77} {'queries':>6}  first  three listed  wrong")
    for label in sorted({key[0] for key in scored}):
        for method in dict.fromkeys(key[1] for key in scored if key[0] == label):
            queries = total[label, method, "queries"]
            shares = [100 * total[label, method, name] / queries for name in ("first", "three", "listed", "wrong")]
            print(f"{label:50} {method:26} {queries:6} " + " ".join(f"{share:6.1f}" for share in shares))
    if args.links:
        absent = total["absent"]
        print(f"{absent} searches for a city that is not there: "
              f"{100 * total['absent, searches with an offer'] / absent:.1f}% offer another title by its sound, "
              f"{total['absent, offers'] / absent:.2f} offers a search")
        strangers(args.directory, args.part, args.links)
    if args.misses:
        args.misses.write_text("".join("\t".join(miss) + "\n" for miss in misses), "utf-8")


if __name__ == "__main__":
    main()

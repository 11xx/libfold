#!/usr/bin/env python3
"""Draw a sealed sample from Wikidata, or fetch one again from its list of item revisions.

--draw NAME writes blind/NAME.items: the kind, item and revision of everything drawn, and the hash of the spellings.
run.py --blind NAME fetches those revisions and refuses spellings with another hash. Wikidata's labels are CC0.
"""

import argparse
import gzip
import hashlib
import json
import re
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
from collections.abc import Iterator
from pathlib import Path
from typing import NamedTuple

import numpy as np

import collect
import readings
import sample

HERE = Path(__file__).resolve().parent
DUMP = "https://dumps.wikimedia.org/wikidatawiki/20261201/wikidatawiki-20261201-wb_items_per_site.sql.gz"
DUMP_SHA1 = "fa7613921ef625fe72da0465119753c0982c425f"
API = "https://www.wikidata.org/w/api.php"
QUERY = "https://query.wikidata.org/sparql"
AGENT = {"User-Agent": "matchbench/1.0", "Accept-Encoding": "gzip"}

WIKIS = sorted(f"{lang}wiki" for lang in collect.SCRIPTS if "-" not in lang)
# An item needs a page in this many of those wikis, or too few languages have a spelling of it.
PAGES = 10
# A hash puts every item in one of two halves. Samples of different halves never share an item.
HALVES = {"2026-12-wikidata": 0}
# An item is of the first kind that has one of its classes.
CLASSES = {
    "person": ["Q5"],
    "title": ["Q11424", "Q7725634", "Q2188189", "Q7889", "Q15416"],  # film, literary, musical, video game, television
    "place": ["Q486972", "Q15284"],  # human settlement, municipality
}
WANTED = {"person": 2000, "place": 2000, "title": 1000, "word": 1000, "Japanese person": 800}
# Where a language keeps its label, best first
LABELS = {"zh": ["zh", "zh-hans", "zh-cn"], "sr": ["sr", "sr-ec"], "pt": ["pt", "pt-br"]}
CODES = {code for lang in collect.SCRIPTS for code in LABELS.get(lang, [lang])}

Entity = tuple[dict[str, str], list[str]]  # Labels by language code, and names in kana


class Row(NamedTuple):
    kind: str
    item: int
    revision: int


def ask(url: str, **fields: str) -> bytes:
    """One request at a time. Wikidata takes a few in a minute and says how long to wait for the next."""
    data = urllib.parse.urlencode(fields).encode()
    for _ in range(60):
        wait = 10
        try:
            with urllib.request.urlopen(urllib.request.Request(url, data, AGENT), timeout=120) as response:
                body = response.read()
                return gzip.decompress(body) if response.headers.get("Content-Encoding") == "gzip" else body
        except urllib.error.HTTPError as error:
            if error.code not in (429, 500, 502, 503, 504):
                raise
            wait = max(wait, int(error.headers.get("Retry-After") or 0) + 1)
        except OSError:
            pass
        time.sleep(wait)
    sys.exit(f"{url} did not answer")


def batches(values: list, size: int) -> Iterator[list]:
    for start in range(0, len(values), size):
        yield values[start : start + size]


def frame(cache: Path) -> list[int]:
    """The items with enough pages, in the order of a hash."""
    path = cache / DUMP.rsplit("/", 1)[1]
    with path.open("rb") as handle:
        if hashlib.file_digest(handle, "sha1").hexdigest() != DUMP_SHA1:
            sys.exit(f"{path} is not the pinned dump {DUMP}")
    wikis = "|".join(code.removesuffix("wiki") for code in WIKIS)
    row = re.compile(rb"\n\(\d+,(\d+),'(?:" + wikis.encode() + rb")wiki','")
    pages = np.zeros(200_000_000, np.uint8)
    rest = b""
    with gzip.open(path) as dump:
        while chunk := dump.read(1 << 24):
            block = rest + chunk
            end = block.rfind(b"\n")
            rest = block[end:]
            np.add.at(pages, np.array(row.findall(block, 0, end), dtype="S10").astype(np.int64), 1)
    return sorted(np.flatnonzero(pages >= PAGES).tolist(), key=lambda item: sample.draw("wikidata", item))


def half(item: int) -> int:
    return sample.draw("wikidata half", item) % 2


def select(text: str) -> list[dict[str, str]]:
    rows = json.loads(ask(QUERY, query=text, format="json"))["results"]["bindings"]
    return [{name: cell["value"].rsplit("/entity/", 1)[-1] for name, cell in row.items()} for row in rows]


def subclasses(roots: list[str]) -> set[str]:
    values = " ".join(f"wd:{root}" for root in roots)
    rows = select(f"SELECT DISTINCT ?c WHERE {{ VALUES ?r {{ {values} }} ?c wdt:P279* ?r }}")
    return {row["c"] for row in rows}


def facts(items: list[int]) -> dict[int, dict[str, set[str]]]:
    """Classes, parent classes, names in kana and the English label of each item."""
    values = " ".join(f"wd:Q{item}" for item in items)
    rows = select(f"""SELECT ?i ?p ?v WHERE {{ VALUES ?i {{ {values} }}
        {{ ?i wdt:P31 ?v BIND("class" AS ?p) }} UNION {{ ?i wdt:P279 ?v BIND("parent" AS ?p) }}
        UNION {{ ?i wdt:P1814 ?v BIND("kana" AS ?p) }}
        UNION {{ ?i rdfs:label ?v FILTER(LANG(?v) = "en") BIND("en" AS ?p) }} }}""")
    found: dict[int, dict[str, set[str]]] = {item: {} for item in items}
    for row in rows:
        found[int(row["i"][1:])].setdefault(row["p"], set()).add(row["v"])
    return found


def kinds(known: dict[str, set[str]], classes: dict[str, set[str]]) -> list[str]:
    english = min(known.get("en", {""}))
    kind = next((kind for kind, members in classes.items() if members & known.get("class", set())), "")
    if kind == "place" and (not english or collect.GENERIC.search(english) or english.count(" ") > 1):
        return []  # The rule for places from the archives
    if not kind and "parent" in known and re.fullmatch("[a-z]{3,}", english):
        return ["word"]  # A class with a common noun for a name
    return [kind, "Japanese person"] if kind == "person" and "kana" in known else [kind] if kind else []


def draw(name: str, cache: Path, used: set[int]) -> list[tuple[str, int]]:
    """Walk the hashed order until every kind has enough items."""
    classes = {kind: subclasses(roots) for kind, roots in CLASSES.items()}
    order = [item for item in frame(cache) if half(item) == HALVES[name] and item not in used]
    print(f"{len(order)} items to draw from", file=sys.stderr)
    found: dict[str, list[int]] = {kind: [] for kind in WANTED}
    seen = 0
    for batch in batches(order, 400):
        known = facts(batch)
        seen += len(batch)
        for item in batch:
            for kind in kinds(known[item], classes):
                if len(found[kind]) < WANTED[kind]:
                    found[kind].append(item)
        if all(len(found[kind]) == count for kind, count in WANTED.items()):
            break
    print(f"{seen} looked at: " + ", ".join(f"{len(v)} {kind}" for kind, v in found.items()), file=sys.stderr)
    return [(kind, item) for kind, items in found.items() for item in sorted(items)]


def named(entity: dict) -> Entity:
    """The labels and the names in kana. An empty list stands for no labels or claims in some answers."""
    claims = (entity.get("claims") or {}).get("P1814", [])
    best = "preferred" if any(claim["rank"] == "preferred" for claim in claims) else "normal"
    snaks = [claim["mainsnak"] for claim in claims if claim["rank"] == best]
    kana = [snak["datavalue"]["value"] for snak in snaks if "datavalue" in snak]
    return {code: label["value"] for code, label in (entity.get("labels") or {}).items() if code in CODES}, kana


def newest(items: list[int]) -> dict[int, tuple[int, Entity]]:
    """The newest revision of each item. One that was merged or deleted since the dump has none.

    The query service would be faster, but it mixes up labels that differ only in an invisible letter.
    """
    ids = "|".join(f"Q{item}" for item in items)
    answer = json.loads(ask(API, action="wbgetentities", ids=ids, props="info|labels|claims", format="json"))
    entities = [answer["entities"].get(f"Q{item}", {}) for item in items]
    return {
        item: (entity["lastrevid"], named(entity))
        for item, entity in zip(items, entities, strict=True)
        if entity.get("id") == f"Q{item}" and "lastrevid" in entity
    }


def at_revisions(numbers: list[int]) -> dict[int, Entity]:
    """Items as they were at these revisions. An answer over the size limit comes in parts."""
    fields = {"action": "query", "prop": "revisions", "rvprop": "ids|content", "rvslots": "main", "format": "json"}
    fields |= {"formatversion": "2", "revids": "|".join(map(str, numbers))}
    found: dict[int, Entity] = {}
    more: dict[str, str] = {}
    while True:
        answer = json.loads(ask(API, **fields, **more))
        for page in answer["query"].get("pages", []):
            for revision in page.get("revisions", []):
                found[revision["revid"]] = named(json.loads(revision["slots"]["main"]["content"]))
        if "continue" not in answer:
            return found
        more = answer["continue"]


def spellings(kind: str, entity: Entity) -> dict[str, str]:
    """What the item is called in each language, after the clean-up that the archives get."""
    labels, kana = entity
    out = {}
    for lang in collect.SCRIPTS:
        text = next((labels[code] for code in LABELS.get(lang, [lang]) if code in labels), "")
        # A comma adds a region or turns a name round.
        if text and not re.search("[,\u060c\u3001\uff0c]", text) and (text := collect.clean(lang, text)):
            out[lang] = text
    if kind != "Japanese person":
        return out
    parts = [collect.romaji(part) for part in min(kana, default="").split()]
    return {"ja": out["ja"], "ja-Latn": " ".join(parts)} if parts and all(parts) and "ja" in out else {}


def fetch(listed: list[Row], cache: Path) -> dict[str, tuple[str, str, dict[str, str]]]:
    """The spellings of listed items at their revisions, kept in the cache."""
    known = dict(read_cache(cache).values())
    for numbers in batches(sorted({row.revision for row in listed} - set(known)), 20):
        found = at_revisions(numbers)
        known |= found
        add_to_cache(cache, {row.item: (row.revision, found[row.revision]) for row in listed if row.revision in found})
    return spelled(listed, known)


def read_cache(cache: Path) -> dict[int, tuple[int, Entity]]:
    path = cache / "wikidata-items.jsonl"
    lines = path.read_text(encoding="utf-8").splitlines() if path.exists() else []
    return {item: (revision, entity) for item, revision, entity in map(json.loads, lines)}


def add_to_cache(cache: Path, found: dict[int, tuple[int, Entity]]) -> None:
    with (cache / "wikidata-items.jsonl").open("a", encoding="utf-8") as out:
        for item, (revision, entity) in found.items():
            print(json.dumps([item, revision, entity], ensure_ascii=False), file=out)


def spelled(listed: list[Row], known: dict[int, Entity]) -> dict[str, tuple[str, str, dict[str, str]]]:
    items = {}
    for kind, item, revision in listed:
        if len(labels := spellings(kind, known[revision])) > 1:
            name = f"wikidata:Q{item}" + (":typed" if kind == "Japanese person" else "")
            items[name] = (kind.removeprefix("Japanese "), "wikidata", labels)
    return items


def read_list(path: Path) -> tuple[str, list[Row]]:
    first, *lines = path.read_text(encoding="utf-8").splitlines()
    rows = (line.split("\t") for line in lines)
    return first.split()[-1], [Row(kind, int(item[1:]), int(revision)) for kind, item, revision in rows]


def sealed(path: Path, cache: Path, archives: list[sample.Item]) -> list[sample.Item]:
    """The items of a list that share no whole spelling, and people no family name, with anything in the archives."""
    digest, listed = read_list(path)
    written = cache / f"{path.stem}.tsv"
    collect.write(fetch(listed, cache), written)
    if (found := hashlib.sha256(written.read_bytes()).hexdigest()) != digest:
        sys.exit(f"the spellings have the hash {found}, not the one in {path}")
    fresh = sample.load(written)
    old = [sample.Item(item.name, item.kind, item.source, item.labels) for item in archives]
    sample.divide(both := [*old, *fresh])
    taken = {item.group for item in old}
    families = {last_word(item) for item in archives if item.kind == "person"}
    kept = [i for i in both if i.source == "wikidata" and i.group not in taken]
    return [i for i in kept if i.kind != "person" or not last_word(i) or last_word(i) not in families]


def last_word(item: sample.Item) -> str:
    return (readings.words(item.labels.get("en", "")).split() or [""])[-1]


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--draw", metavar="NAME", required=True, choices=sorted(HALVES))
    parser.add_argument("--cache", type=Path, required=True, help="directory that holds the pinned dump")
    parser.add_argument("--used", type=Path, help="file of items to leave out, because someone has worked with them")
    args = parser.parse_args()
    path = HERE / "blind" / f"{args.draw}.items"
    if path.exists():
        sys.exit(f"{path} exists: a sample is drawn once")
    used = {int(item) for item in re.findall(r"\bQ(\d+)\b", args.used.read_text())} if args.used else set()
    drawn = draw(args.draw, args.cache, used)
    known = read_cache(args.cache)
    for batch in batches(sorted({item for _, item in drawn} - set(known)), 50):
        found = newest(batch)
        known |= found
        add_to_cache(args.cache, found)
        print(f"{len(known)} items read", file=sys.stderr, flush=True)
    listed = [Row(kind, item, known[item][0]) for kind, item in drawn if item in known]
    written = args.cache / f"{args.draw}.tsv"
    collect.write(spelled(listed, dict(known.values())), written)
    lines = [f"kind, item and revision; sha256 of the spellings: {hashlib.sha256(written.read_bytes()).hexdigest()}"]
    lines += [f"{row.kind}\tQ{row.item}\t{row.revision}" for row in listed]
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""Draw names from Wikidata, or fetch them again from their list of item revisions.

--draw NAME writes NAME.items: the kind, item and revision of everything drawn, and the hash of the spellings. Sealed
samples go to blind/ and names to learn from to training/.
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
# An item is of the first kind that has one of its classes.
CLASSES = {
    "person": ["Q5"],
    "title": ["Q11424", "Q7725634", "Q2188189", "Q7889", "Q15416"],  # film, literary, musical, video game, television
    "place": ["Q486972", "Q15284"],  # human settlement, municipality
}


# The languages that both the links and the match test have
LINKED = "ar bn de el en fa fr he hi hy ja ka ko lt pl ru ta te th tr uk vi zh".split()


class Draw(NamedTuple):
    folder: str
    half: int
    wanted: dict[str, int]
    quick: bool = False  # Whether the query service gives the labels, see quick()
    floor: dict[str, int] = {}  # How many of each kind every language of LINKED needs, see extend()


# A hash puts every item in one of two halves, so names to learn from never meet the gate. Within a half, a list leaves
# out the items of the lists before it.
DRAWS = {
    "2026-12-wikidata": Draw(
        "blind", 0, {"person": 2000, "place": 2000, "title": 1000, "word": 1000, "Japanese person": 800}
    ),
    "2026-12-links-gate": Draw("blind", 1, {"person": 8000, "place": 3000}, True, {"person": 500, "place": 300}),
    "2026-12-links": Draw("training", 0, {"person": 12000, "place": 12000}, quick=True),
}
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
    wanted = DRAWS[name].wanted
    classes = {kind: subclasses(roots) for kind, roots in CLASSES.items()}
    order = [item for item in frame(cache) if half(item) == DRAWS[name].half and item not in used]
    print(f"{len(order)} items to draw from", file=sys.stderr)
    found: dict[str, list[int]] = {kind: [] for kind in wanted}
    seen = 0
    for batch in batches(order, 400):
        known = facts(batch)
        seen += len(batch)
        for item in batch:
            for kind in kinds(known[item], classes):
                if len(found.get(kind, ())) < wanted.get(kind, 0):
                    found[kind].append(item)
        if all(len(found[kind]) == count for kind, count in wanted.items()):
            break
    print(f"{seen} looked at: " + ", ".join(f"{len(v)} {kind}" for kind, v in found.items()), file=sys.stderr)
    return [(kind, item) for kind, items in found.items() for item in sorted(items)]


def extend(name: str, cache: Path, used: set[int]) -> list[Row]:
    """The rows of a list, and after them further ones that have a spelling in a language below the floor.

    Each kind goes on in the hashed order where its draw stopped. Nothing but the number of spellings is looked at.
    """
    floor = DRAWS[name].floor
    classes = {kind: subclasses(CLASSES[kind]) for kind in floor}
    rows = read_list(listed_in(name))[1]
    labels = dict(read_cache(cache, "quick").values())
    order = [item for item in frame(cache) if half(item) == DRAWS[name].half and item not in used]
    place = {item: i for i, item in enumerate(order)}
    last = {kind: max(place[row.item] for row in rows if row.kind == kind) for kind in floor}
    have = {(kind, lang): 0 for kind in floor for lang in LINKED}

    def count(row: Row, entity: Entity) -> bool:
        """Whether a language below the floor has a spelling. If so, or if the row is listed, it counts."""
        found = [(row.kind, lang) for lang in spellings(row.kind, entity) if lang in LINKED]
        wanted = row.revision in labels or any(have[key] < floor[row.kind] for key in found)
        for key in found if wanted else ():
            have[key] += 1
        return wanted

    for row in rows:
        count(row, labels[row.revision])
    for batch in batches(order[min(last.values()) + 1 :], 400):
        if all(have[kind, lang] >= floor[kind] for kind, lang in have):
            break
        known = facts(batch)
        fresh = {}
        for item in batch:
            kind = next((k for k in kinds(known[item], classes) if k in floor), "")
            if kind and place[item] > last[kind] and any(have[kind, lang] < floor[kind] for lang in LINKED):
                fresh[item] = kind
        found = quick(list(fresh)) if fresh else {}
        kept = {}
        for item, kind in fresh.items():
            if item in found and count(row := Row(kind, item, found[item][0]), found[item][1]):
                rows.append(row)
                kept[item] = found[item]
        add_to_cache(cache, kept, "quick")
    short = {f"{kind} {lang}": number for (kind, lang), number in have.items() if number < floor[kind]}
    print(f"{len(rows)} rows, below the floor: {short}", file=sys.stderr)
    return rows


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


def quick(items: list[int]) -> dict[int, tuple[int, Entity]]:
    """The same from the query service, hundreds of times faster and without names in kana.

    Of 8,900 spellings in 400 items, 6 differed from those at the same revisions, by a letter that can't be seen.
    """
    values = " ".join(f"wd:Q{item}" for item in items)
    codes = ", ".join(f'"{code}"' for code in sorted(CODES))
    rows = select(f"""SELECT ?i ?r (LANG(?l) AS ?c) ?l WHERE {{ VALUES ?i {{ {values} }}
        ?i schema:version ?r ; rdfs:label ?l FILTER(LANG(?l) IN ({codes})) }}""")
    labels: dict[int, dict[str, str]] = {}
    for row in rows:
        labels.setdefault(int(row["i"][1:]), {})[row["c"]] = row["l"]
    revisions = {int(row["i"][1:]): int(row["r"]) for row in rows}
    return {item: (revisions[item], (found, [])) for item, found in labels.items()}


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
                if "content" in (slot := revision.get("slots", {}).get("main", {})):  # A hidden revision has none.
                    found[revision["revid"]] = named(json.loads(slot["content"]))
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
    """The spellings of listed items at their revisions, kept in the cache. One that is gone by now is left out."""
    known = dict(read_cache(cache).values())
    for numbers in batches(sorted({row.revision for row in listed} - set(known)), 20):
        found = at_revisions(numbers)
        known |= found
        add_to_cache(cache, {row.item: (row.revision, found[row.revision]) for row in listed if row.revision in found})
    return spelled([row for row in listed if row.revision in known], known)


def read_cache(cache: Path, source: str = "items") -> dict[int, tuple[int, Entity]]:
    path = cache / f"wikidata-{source}.jsonl"
    lines = path.read_text(encoding="utf-8").splitlines() if path.exists() else []
    return {item: (revision, entity) for item, revision, entity in map(json.loads, lines)}


def add_to_cache(cache: Path, found: dict[int, tuple[int, Entity]], source: str = "items") -> None:
    with (cache / f"wikidata-{source}.jsonl").open("a", encoding="utf-8") as out:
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


def listed_in(name: str) -> Path:
    return HERE / DRAWS[name].folder / f"{name}.items"


def known(path: Path, cache: Path) -> list[sample.Item]:
    """The items of a list, with the spellings that its hash stands for.

    Spellings from the query service can't be fetched again, so without the cache they come from the revisions and a few
    letters that can't be seen differ. A gate needs a hash of what the revisions hold in its own plan.
    """
    digest, listed = read_list(path)
    written = cache / f"{path.stem}.tsv"
    near = dict(read_cache(cache, "quick").values()) if path.stem in DRAWS and DRAWS[path.stem].quick else {}
    exact = not near or any(row.revision not in near for row in listed)
    collect.write(fetch(listed, cache) if exact else spelled(listed, near), written)
    if (found := hashlib.sha256(written.read_bytes()).hexdigest()) != digest:
        if not (path.stem in DRAWS and DRAWS[path.stem].quick and exact):
            sys.exit(f"the spellings have the hash {found}, not the one in {path}")
        print(f"{path.name} was fetched again from its revisions, so its hash differs", file=sys.stderr)
    return sample.load(written)


def exact(name: str, cache: Path) -> tuple[Path, str]:
    """A file with the spellings of a list as its revisions hold them, never as the query service does, and its hash."""
    listed = read_list(listed_in(name))[1]
    written = cache / f"{name}.exact.tsv"
    collect.write(fetch(listed, cache), written)
    held = set(dict(read_cache(cache).values()))
    print(f"{sum(row.revision not in held for row in listed)} revisions are gone", file=sys.stderr)
    return written, hashlib.sha256(written.read_bytes()).hexdigest()


def sealed(path: Path, cache: Path, archives: list[sample.Item]) -> list[sample.Item]:
    """The items of a list that share no whole spelling, and people no family name, with anything in the archives."""
    old = [sample.Item(item.name, item.kind, item.source, item.labels) for item in archives]
    sample.divide(both := [*old, *known(path, cache)])
    taken = {item.group for item in old}
    families = {last_word(item) for item in archives if item.kind == "person"}
    kept = [i for i in both if i.source == "wikidata" and i.group not in taken]
    return [i for i in kept if i.kind != "person" or not last_word(i) or last_word(i) not in families]


def last_word(item: sample.Item) -> str:
    return (readings.words(item.labels.get("en", "")).split() or [""])[-1]


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    todo = parser.add_mutually_exclusive_group(required=True)
    todo.add_argument("--draw", metavar="NAME", choices=list(DRAWS))
    todo.add_argument("--extend", metavar="NAME", choices=[name for name in DRAWS if DRAWS[name].floor])
    parser.add_argument("--cache", type=Path, required=True, help="directory that holds the pinned dump")
    parser.add_argument("--used", type=Path, help="file of items to leave out, because someone has worked with them")
    args = parser.parse_args()
    name = args.draw or args.extend
    path = listed_in(name)
    if args.draw and path.exists():
        sys.exit(f"{path} exists: a list is drawn once")
    used = {int(item) for item in re.findall(r"\bQ(\d+)\b", args.used.read_text())} if args.used else set()
    for earlier in list(DRAWS)[: list(DRAWS).index(name)]:
        if DRAWS[earlier].half == DRAWS[name].half:
            used |= {row.item for row in read_list(listed_in(earlier))[1]}
    source, ask_for, size = ("quick", quick, 400) if DRAWS[name].quick else ("items", newest, 50)
    if args.extend:
        listed = extend(name, args.cache, used)
        known = read_cache(args.cache, source)
    else:
        drawn = draw(name, args.cache, used)
        known = read_cache(args.cache, source)
        for batch in batches(sorted({item for _, item in drawn} - set(known)), size):
            found = ask_for(batch)
            known |= found
            add_to_cache(args.cache, found, source)
            print(f"{len(known)} items read", file=sys.stderr, flush=True)
        listed = [Row(kind, item, known[item][0]) for kind, item in drawn if item in known]
    written = args.cache / f"{name}.tsv"
    collect.write(spelled(listed, dict(known.values())), written)
    lines = [f"kind, item and revision; sha256 of the spellings: {hashlib.sha256(written.read_bytes()).hexdigest()}"]
    lines += [f"{row.kind}\tQ{row.item}\t{row.revision}" for row in listed]
    path.parent.mkdir(exist_ok=True)
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()

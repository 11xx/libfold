"""Build links.c, train link tables on true pairs, and score pairs with them."""

import ctypes
import hashlib
import subprocess
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
LETTERS, CLASSES = 26, 30
GROUPS = 1 + LETTERS + LETTERS * LETTERS
UNIT = 16


class CTexts(ctypes.Structure):
    _fields_ = [
        (name, ctypes.c_void_p)
        for name in ("letters", "reading_start", "text_start", "text_language", "reading_cost")
    ]


class Policy(ctypes.Structure):
    _fields_ = [(name, ctypes.c_int32) for name in ("shared_background", "reading_cost", "words", "max_readings")]


# Each reading against its own background, words also paired in any order, and every reading compared
POLICY = Policy(0, 0, 1, 128)


def library(build: Path) -> ctypes.CDLL:
    source = HERE / "links.c"
    out = build / f"links-{hashlib.sha256(source.read_bytes()).hexdigest()[:12]}.so"
    if not out.exists():
        build.mkdir(parents=True, exist_ok=True)
        flags = ["-std=gnu11", "-O3", "-march=native", "-ffp-contract=off", "-fopenmp", "-shared", "-fPIC"]
        subprocess.run(["cc", *flags, source, "-o", out, "-lm"], check=True)
    lib = ctypes.CDLL(str(out))
    lib.count_links.restype = ctypes.c_double
    return lib


def pointer(array: np.ndarray) -> ctypes.c_void_p:
    if not array.flags.c_contiguous:
        raise ValueError("array is not contiguous")
    return ctypes.c_void_p(array.ctypes.data)


class Texts:
    """Readings of numbered labels in the layout links.c expects."""

    def __init__(self, labels: list[tuple[str, str]], readings: list[list[str]], languages: list[str]):
        code = bytes.maketrans(b"abcdefghijklmnopqrstuvwxyz ", bytes(range(LETTERS + 1)))
        flat = [reading.encode() for group in readings for reading in group]
        self.letters = np.frombuffer(b"".join(flat).translate(code) + b"\0", np.uint8)
        self.reading_start = np.cumsum([0, *map(len, flat)]).astype(np.int32)
        self.text_start = np.cumsum([0, *map(len, readings)]).astype(np.int32)
        self.language = np.array([languages.index(lang) for lang, _ in labels], np.int32)
        self.cost = np.zeros(len(flat) + 1, np.int32)
        arrays = (self.letters, self.reading_start, self.text_start, self.language, self.cost)
        self.c = CTexts(*map(pointer, arrays))


class Links:
    """One table for each language. Languages without training data use the general one."""

    def __init__(self, languages: list[str]):
        self.languages = languages
        self.general = first_guess()
        self.prior = np.full(CLASSES, 1.0 / CLASSES)
        self.tables = np.repeat(self.general[None], len(languages), axis=0)
        self.background = np.zeros((len(languages), GROUPS), np.int16)
        self.ranks: np.ndarray | None = None

    def digest(self) -> str:
        rounded = np.rint(np.log2(self.tables) * UNIT).astype(np.int16)
        ranks = b"" if self.ranks is None else np.rint(self.ranks * 1000).astype(np.int16).tobytes()
        return hashlib.sha256(rounded.tobytes() + self.background.tobytes() + ranks).hexdigest()[:16]


def first_guess() -> np.ndarray:
    """A class for each letter, and four more for vowels and silence. Training moves all of them."""
    table = np.full((GROUPS, CLASSES), 1e-4)
    for c in range(LETTERS):
        table[1 + c, c] = 1.0
        table[1 + LETTERS + c * LETTERS : 1 + LETTERS + (c + 1) * LETTERS, c] = 0.003
        table[1 + LETTERS + c :: LETTERS, c] += 0.003
        table[0, c] = 0.05
    for c, letters in enumerate(("aeiou", "hwy", "nmrl", "stk"), start=LETTERS):
        for letter in letters:
            table[1 + ord(letter) - ord("a"), c] = 0.3
        table[0, c] = 0.5
    return table / table.sum(axis=0)


def learn_background(lib: ctypes.CDLL, texts: Texts, chosen: np.ndarray, count: int, rounds: int = 6) -> np.ndarray:
    general = np.r_[0.0, np.full(LETTERS, 0.5 / LETTERS), np.full(LETTERS**2, 0.5 / LETTERS**2)]
    tables = np.repeat(general[None], count, axis=0)
    order = np.ascontiguousarray(chosen, np.int32)
    for _ in range(rounds):
        counts = np.zeros_like(tables)
        lib.count_background(ctypes.byref(texts.c), len(order), pointer(order), pointer(tables), pointer(counts))
        flat = np.r_[0.0, np.full(LETTERS, 0.5 / LETTERS), np.full(LETTERS**2, 0.5 / LETTERS**2)]
        general = (counts.sum(axis=0) + 50 * flat) / (counts.sum() + 50)
        tables = (counts + 200 * general) / (counts.sum(axis=1, keepdims=True) + 200)
    with np.errstate(divide="ignore"):
        return np.rint(np.maximum(np.log2(tables), -1000) * UNIT).astype(np.int16)


def by_language_pair(texts: Texts, pairs: np.ndarray) -> np.ndarray:
    return np.lexsort((texts.language[pairs[:, 1]], texts.language[pairs[:, 0]]))


def score(
    lib: ctypes.CDLL, texts: Texts, pairs: np.ndarray, links: Links, policy: Policy = POLICY,
    chosen: np.ndarray | None = None,
) -> np.ndarray:  # fmt: skip
    order = by_language_pair(texts, pairs)
    ordered = np.ascontiguousarray(pairs[order], np.int32)
    prior = np.log2(links.prior).astype(np.float32)
    tables = np.ascontiguousarray(np.log2(links.tables).transpose(0, 2, 1), np.float32)
    out = np.zeros(len(pairs), np.int32)
    picks = np.zeros((len(pairs), 2), np.int32)
    lib.score_pairs(
        ctypes.byref(texts.c), len(texts.language), len(ordered), pointer(ordered), pointer(prior), pointer(tables),
        pointer(links.background), ctypes.byref(policy), pointer(out), pointer(picks),
    )  # fmt: skip
    scores = np.empty_like(out)
    scores[order] = out
    if chosen is not None:
        chosen[order] = picks
    return scores


def score_plain(lib: ctypes.CDLL, texts: Texts, pairs: np.ndarray, change_cost: int = 3) -> np.ndarray:
    ordered = np.ascontiguousarray(pairs, np.int32)
    out = np.zeros(len(pairs), np.int32)
    lib.score_plain(ctypes.byref(texts.c), len(ordered), pointer(ordered), 128, change_cost, pointer(out))
    return out


def train(
    lib: ctypes.CDLL, texts: Texts, pairs: np.ndarray, languages: list[str], policy: Policy = POLICY,
    rounds: int = 12, own: float = 30.0,
) -> Links:  # fmt: skip
    """Expectation maximisation. own is how many uses of a class a language needs to outweigh the general table."""
    links = Links(languages)
    links.background = learn_background(lib, texts, np.unique(pairs), len(languages))
    readable = np.diff(texts.text_start) > 0
    ordered = np.ascontiguousarray(pairs[readable[pairs].all(axis=1)], np.int32)
    chosen = np.zeros_like(ordered)
    several = bool((np.diff(texts.text_start) > 1).any())
    for turn in range(rounds):
        if several and turn >= 2 and turn % 2 == 0:
            score(lib, texts, ordered, links, policy, chosen)
        counts = np.zeros_like(links.tables)
        prior = np.zeros(CLASSES)
        lib.count_links(
            ctypes.byref(texts.c), len(ordered), pointer(ordered), pointer(chosen), len(languages),
            pointer(links.prior), pointer(np.ascontiguousarray(links.tables)), pointer(counts), pointer(prior),
        )  # fmt: skip
        pooled = counts.sum(axis=0)
        links.general = (pooled + 1e-3) / (pooled + 1e-3).sum(axis=0)
        links.tables = (counts + own * links.general) / (counts.sum(axis=1, keepdims=True) + own)
        links.prior = (prior + 1.0) / (prior + 1.0).sum()
    return links


RANKS = 12


def learn_ranks(lib: ctypes.CDLL, texts: Texts, pairs: np.ndarray, links: Links) -> np.ndarray:
    """How often the first, second and later readings of each language are the ones that match a true pair."""
    readable = np.diff(texts.text_start) > 0
    known = np.ascontiguousarray(pairs[readable[pairs].all(axis=1)], np.int32)
    chosen = np.zeros_like(known)
    score(lib, texts, known, links, chosen=chosen)
    count = np.diff(texts.text_start)
    used = np.zeros((len(links.languages), RANKS))
    seen = np.zeros_like(used)
    for side in range(2):
        text = known[:, side]
        several = count[text] > 1
        lang, rank = texts.language[text[several]], np.minimum(chosen[several, side], RANKS - 1)
        np.add.at(used, (lang, rank), 1)
        for r in range(RANKS):
            np.add.at(seen, (lang[count[text[several]] > r], r), 1)
    pooled = (used.sum(axis=0) + 1) / (seen.sum(axis=0) + 2)
    return (used + 20 * pooled) / (seen + 20)


def set_costs(texts: Texts, ranks: np.ndarray) -> None:
    """Charge each reading for how seldom its rank is right, in proportion to the other readings of the text."""
    count = np.diff(texts.text_start)
    for text in np.flatnonzero(count > 1):
        rank = np.minimum(np.arange(count[text]), RANKS - 1)
        share = ranks[texts.language[text], rank]
        start = texts.text_start[text]
        texts.cost[start : start + count[text]] = np.rint(-np.log2(share / share.sum()) * UNIT)

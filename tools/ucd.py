"""Unicode properties read from the Unicode Character Database in data/ucd/.

The generated tables depend on these files, never on the Unicode version of the
Python that runs the tools. The one directory in data/ucd/ is named after its
Unicode version; replacing that directory adopts another version.

Function names and results match the standard `unicodedata` module, except that
`name` also covers Tangut ideographs, which that module leaves unnamed. `lower` is
the full lowercase mapping without context rules, so capital sigma always maps
to U+03C3.
"""

import functools
import pathlib
import re

UCD_ROOT = pathlib.Path(__file__).resolve().parent.parent / "data" / "ucd"

# Hangul syllables compose and decompose by arithmetic (Unicode section 3.12).
S_BASE, L_BASE, V_BASE, T_BASE = 0xAC00, 0x1100, 0x1161, 0x11A7
L_COUNT, V_COUNT, T_COUNT = 19, 21, 28
S_COUNT = L_COUNT * V_COUNT * T_COUNT


def _version_directory() -> pathlib.Path:
    found = sorted(path for path in UCD_ROOT.iterdir() if path.is_dir())
    if len(found) != 1:
        raise SystemExit(f"{UCD_ROOT}: expected one version directory, found {[p.name for p in found]}")
    for stem in ("CompositionExclusions", "SpecialCasing"):
        first_line = (found[0] / f"{stem}.txt").read_text(encoding="utf-8").partition("\n")[0]
        if first_line.strip() != f"# {stem}-{found[0].name}.txt":
            raise SystemExit(f"{found[0]}: {stem}.txt is for another version: {first_line!r}")
    return found[0]


UCD_DIRECTORY = _version_directory()
unidata_version = UCD_DIRECTORY.name


def _rows(filename: str):
    with open(UCD_DIRECTORY / filename, encoding="utf-8") as lines:
        for line in lines:
            data = line.partition("#")[0].strip()
            if data:
                yield [field.strip() for field in data.split(";")]


_name: dict[int, str] = {}
_category: dict[int, str] = {}
_combining: dict[int, int] = {}
_decomposition: dict[int, str] = {}
_decimal: dict[int, int] = {}
_lower: dict[int, str] = {}
_ranges: list[tuple[int, int, str]] = []


def _load() -> None:
    range_first = 0
    for row in _rows("UnicodeData.txt"):
        cp, label, category_code = int(row[0], 16), row[1], row[2]
        if label.endswith(", First>"):
            range_first = cp
            continue
        if label.endswith(", Last>"):
            _ranges.append((range_first, cp, label[1:-len(", Last>")]))
            _category.update(dict.fromkeys(range(range_first, cp + 1), category_code))
            continue
        _category[cp] = category_code
        if not label.startswith("<"):
            _name[cp] = label
        if row[3] != "0":
            _combining[cp] = int(row[3])
        if row[5]:
            _decomposition[cp] = row[5]
        if row[6]:
            _decimal[cp] = int(row[6])
        if row[13]:
            _lower[cp] = chr(int(row[13], 16))
    for row in _rows("SpecialCasing.txt"):
        # A fifth field holds a context or language condition.
        if len(row) < 6 or not row[4]:
            _lower[int(row[0], 16)] = "".join(chr(int(cp, 16)) for cp in row[1].split())


_load()


def category(ch: str) -> str:
    return _category.get(ord(ch), "Cn")


def name(ch: str, default: str) -> str:
    cp = ord(ch)
    if cp in _name:
        return _name[cp]
    label = next((label for first, last, label in _ranges if first <= cp <= last), "")
    if label == "Hangul Syllable":
        return "HANGUL SYLLABLE " + "".join(map(_jamo_short_name, _hangul_parts(cp)))
    for ideographs, prefix in (("CJK Ideograph", "CJK UNIFIED"), ("Tangut Ideograph", "TANGUT")):
        if label.startswith(ideographs):
            return f"{prefix} IDEOGRAPH-{cp:04X}"
    return default


def combining(ch: str) -> int:
    return _combining.get(ord(ch), 0)


def decomposition(ch: str) -> str:
    cp = ord(ch)
    if S_BASE <= cp < S_BASE + S_COUNT:
        return " ".join(f"{part:04X}" for part in _hangul_parts(cp))
    return _decomposition.get(cp, "")


def decomposition_pair(ch: str) -> tuple[str, str] | None:
    """Return the two characters of a two-part canonical decomposition mapping."""
    parts = decomposition(ch).split()
    if len(parts) != 2 or parts[0].startswith("<"):
        return None
    return chr(int(parts[0], 16)), chr(int(parts[1], 16))


def decimal(ch: str, default):
    return _decimal.get(ord(ch), default)


def lower(text: str) -> str:
    return "".join(_lower.get(ord(ch), ch) for ch in text)


def _hangul_parts(cp: int) -> list[int]:
    index = cp - S_BASE
    parts = [
        L_BASE + index // (V_COUNT * T_COUNT),
        V_BASE + index % (V_COUNT * T_COUNT) // T_COUNT,
    ]
    if index % T_COUNT:
        parts.append(T_BASE + index % T_COUNT)
    return parts


# Jamo.txt gives these short names; they are fixed by the Hangul name rule.
_JAMO_SHORT = (
    "G GG N D DD R M B BB S SS - J JJ C K T P H".split(),
    "A AE YA YAE EO E YEO YE O WA WAE OE YO U WEO WE WI YU EU YI I".split(),
    "G GG GS N NJ NH D L LG LM LB LS LT LP LH M B BS S SS NG J C K T P H".split(),
)


def _jamo_short_name(cp: int) -> str:
    if cp > T_BASE:
        return _JAMO_SHORT[2][cp - T_BASE - 1]
    if cp >= V_BASE:
        return _JAMO_SHORT[1][cp - V_BASE]
    return _JAMO_SHORT[0][cp - L_BASE].replace("-", "")


@functools.cache
def _decompose(cp: int, compatibility: bool) -> str:
    if S_BASE <= cp < S_BASE + S_COUNT:
        return "".join(map(chr, _hangul_parts(cp)))
    mapping = _decomposition.get(cp)
    if not mapping or (mapping.startswith("<") and not compatibility):
        return chr(cp)
    return "".join(_decompose(int(part, 16), compatibility) for part in mapping.split() if part[0] != "<")


def _composition_pairs() -> dict[tuple[str, str], str]:
    excluded = {int(row[0], 16) for row in _rows("CompositionExclusions.txt")}
    pairs = {}
    for cp, mapping in _decomposition.items():
        parts = mapping.split()
        if len(parts) != 2 or parts[0][0] == "<" or cp in excluded:
            continue
        first, second = (chr(int(part, 16)) for part in parts)
        if not combining(chr(cp)) and not combining(first):
            pairs[first, second] = chr(cp)
    return pairs


_pairs = _composition_pairs()


def _compose_pair(first: str, second: str) -> str:
    left, right = ord(first), ord(second)
    if L_BASE <= left < L_BASE + L_COUNT and V_BASE <= right < V_BASE + V_COUNT:
        return chr(S_BASE + ((left - L_BASE) * V_COUNT + right - V_BASE) * T_COUNT)
    is_open_syllable = S_BASE <= left < S_BASE + S_COUNT and (left - S_BASE) % T_COUNT == 0
    if is_open_syllable and T_BASE < right < T_BASE + T_COUNT:
        return chr(left + right - T_BASE)
    return _pairs.get((first, second), "")


def _compose(text: str) -> str:
    output: list[str] = []
    starter = -1
    last_class = 0
    for ch in text:
        mark_class = combining(ch)
        is_adjacent = starter == len(output) - 1
        if starter >= 0 and (is_adjacent or (last_class != 0 and last_class < mark_class)):
            composed = _compose_pair(output[starter], ch)
            if composed:
                output[starter] = composed
                continue
        if mark_class == 0:
            starter = len(output)
        last_class = mark_class
        output.append(ch)
    return "".join(output)


def normalize(form: str, text: str) -> str:
    if form not in ("NFC", "NFD", "NFKC", "NFKD"):
        raise ValueError(f"unknown normalization form {form!r}")
    if all(ch not in _normalizable for ch in text):
        return text
    decomposed = "".join(_decompose(ord(ch), "K" in form) for ch in text)
    if len(decomposed) > 1:
        # A stable sort by class within each run of marks is the canonical order.
        decomposed = re.sub(
            _MARK_RUN, lambda run: "".join(sorted(run.group(), key=combining)), decomposed
        )
    return _compose(decomposed) if form.endswith("C") else decomposed


# Text holding none of these is already in every normalization form.
_normalizable = frozenset(
    [chr(cp) for cp in (*_decomposition, *_combining)]
    + [second for _, second in _pairs]
    + [chr(cp) for cp in (*range(L_BASE, T_BASE + T_COUNT), *range(S_BASE, S_BASE + S_COUNT))]
)
_MARK_RUN = re.compile("[" + "".join(map(chr, sorted(_combining))) + "]{2,}")

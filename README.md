# libfold

Standalone Unlicense freestanding C11 universal text-folding, transliteration,
and tokenization library.

## Overview

`libfold` maps arbitrary UTF-8 Unicode text into deterministic, compositional
primary folds, multi-reading cross-script alternate segments, and FTS5-ready
word, syllable, and unspaced-script tokens. It compiles as ISO C11 (`-std=c11`)
with zero OS syscalls and zero external Unicode libraries (no ICU, no Qt, no
`libutf8proc`), targeting both native platforms (`libfold.a`, `libfold.so`,
`fold.pc`) and freestanding `wasm32` (`-msimd128`).

See [HISTORY.md](HISTORY.md) for the full origin timeline and
[data/FORMAT.md](data/FORMAT.md) for the `MZFT` v4 binary table layout. To fix a
reading or adopt a Unicode version, see [docs/editing.md](docs/editing.md).

## Public API (`include/fold.h`)

- `fold_primary()`: primary fold with Unicode scalar `src_index` highlight map.
- `fold_text()`: primary fold without index map (query-side hot path).
- `fold_segments()`: primary fold followed by distinct alternates joined by
  `FOLD_SEGMENT_SEPARATOR` (`U+001F`). At most 128 readings are returned, so
  long ambiguous text gets a selection of its combinations.
- `fold_all()`: the same readings, each with a scalar `src_index` map.
- `fold_fts_tokens()`: space-delimited word, syllable, and grapheme-clustered
  unspaced-script tokens for SQLite FTS5, plus `FOLD_FTS_SURFACE_ONLY`
  (diacritic-preserving), `FOLD_FTS_FOLDED_ONLY`, and `FOLD_FTS_NO_ALTERNATES`.
  Each token appears once: the output answers whether a word occurs, not how
  often or next to what, so quoted phrases and term frequency need the
  original text. `FOLD_FTS_SURFACE_ONLY` differs: it keeps every occurrence,
  and its queries need an index built the same way. A default index answers
  default and `FOLD_FTS_FOLDED_ONLY` queries, with or without
  `FOLD_FTS_NO_ALTERNATES`.
- `fold_census()`: Han polyphone position counts, product, variants, and cap
  status.
- `fold_normalize_nfc()`: freestanding UAX #15 NFC using the exact Unicode
  database compiled into the fold tables.
- `fold_tables_default()` and `fold_tables_from_memory()`: use compiled
  `.rodata` tables or validate a borrowed `MZFT` v4 buffer in memory.
- `fold_arena_allocator()`: freestanding bump allocator over caller storage for
  zero-libc targets.
- `fold_cache_signature()`: changes whenever any function can return different
  bytes for the same input, including query tokens. Store it beside saved
  output. `fold_version()` covers the engine alone, not the tables or profile.

## License Profiles

- `FOLD_DATA_PROFILE=full` (default): includes the Unlicense core engine,
  essential Han tables, pure-Unlicense/CC0 Japanese tables (`kanji.tsv`,
  `okurigana.tsv`, `variants.tsv`, `counters.tsv`, `words.tsv`, `names.tsv`),
  all Unicode 16.0.0 phonetic script tables, and the attributed rare-Han and
  Unihan tiers (installed with `UNLICENSE`, `NOTICE`, `UNICODE-LICENSE.txt`,
  and `licenses/`).
- `FOLD_DATA_PROFILE=unlicense-core`: excludes the attributed Unihan, CNS
  11643, OpenCC, and rare-Han tiers (including the 1,236-character `tgh.tsv`
  tier). Because built-in UAX #15 normalization and character-class tables
  derive from Unicode 16.0.0 UCD data, this profile installs `UNLICENSE` and
  `UNICODE-LICENSE.txt`.

## Build and Verification

```sh
make                                       # libfold.a, libfold.so, fold.pc, fold-cli (needs only a C compiler)
make FOLD_DATA_PROFILE=unlicense-core      # build core profile without rare-Han/Unihan tiers
make wasm                                  # freestanding wasm32 libfold.a under build/wasm32/
make tables                                # regenerate the committed MZFT v4 tables after editing data/
make check                                 # style, table freshness, Python, GCC, Clang, C++26, ASan/UBSan, wasm32, install
make fuzz FUZZ_SECONDS=60                  # libFuzzer targets for the text API and the table loader
python3 tools/fold-ja-data.py check        # verify Japanese tables (cached EDRDG in $XDG_CACHE_HOME/fold-tools)
python3 tools/fold-han-data.py check --blind  # verify Han tables against pinned references
```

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
[data/FORMAT.md](data/FORMAT.md) for the `MZFT` v2 binary table layout.

## Public API (`include/fold.h`)

- `fold_primary()`: primary fold with Unicode scalar `src_index` highlight map.
- `fold_text()`: primary fold without index map (query-side hot path).
- `fold_segments()`: primary fold followed by distinct alternates joined by
  `FOLD_SEGMENT_SEPARATOR` (`U+001F`).
- `fold_all()`: every distinct fold with scalar `src_index` maps.
- `fold_fts_tokens()`: space-delimited word, syllable, and grapheme-clustered
  unspaced-script tokens for SQLite FTS5, plus `FOLD_FTS_SURFACE_ONLY`
  (diacritic-preserving), `FOLD_FTS_FOLDED_ONLY`, and `FOLD_FTS_NO_ALTERNATES`.
- `fold_census()`: Han polyphone position counts, product, variants, and cap
  status.
- `fold_normalize_nfc()`: freestanding UAX #15 NFC using the exact Unicode
  database compiled into the fold tables.
- `fold_tables_default()` and `fold_tables_from_memory()`: use compiled
  `.rodata` tables or validate a borrowed `MZFT` v2 buffer in memory.
- `fold_arena_allocator()`: freestanding bump allocator over caller storage for
  zero-libc targets.
- `fold_version()` and `fold_cache_signature()`: deterministic cache
  invalidation signatures.

## License Profiles

- `FOLD_DATA_PROFILE=full` (default): includes the Unlicense core engine,
  essential Han tables, pure-Unlicense/CC0 3-layer Japanese tables
  (`kanji.tsv`, `okurigana.tsv`, `words.tsv`, `names.tsv`), and the attributed
  rare-Han and Unihan tiers (installed with `NOTICE` and `licenses/`).
- `FOLD_DATA_PROFILE=unlicense-core`: 100% public-domain Unlicense build with
  zero third-party-licensed data tiers (installs only `UNLICENSE`).

## Build and Verification

```sh
make                                       # build libfold.a, libfold.so, fold.pc, fold-cli
make FOLD_DATA_PROFILE=unlicense-core      # build 100% Unlicense profile
make tables                                # regenerate MZFT v2 tables from data/
make check                                 # style, Python, GCC, Clang, C++26, ASan/UBSan, wasm32, install
python3 tools/fold-ja-data.py check        # verify Japanese tables (cached EDRDG in $XDG_CACHE_HOME/fold-tools)
python3 tools/fold-han-data.py check       # verify Han tables against pinned references
```

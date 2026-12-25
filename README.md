# libfold

Standalone Unlicense freestanding C11 universal text-folding, transliteration,
and tokenization library.

## Overview

`libfold` maps arbitrary UTF-8 Unicode text into deterministic, compositional
primary folds, multi-reading cross-script alternate segments, and FTS5-ready
word and syllable tokens. It compiles with zero OS syscalls and zero external
Unicode libraries (no ICU, no Qt, no `libutf8proc`), targeting both native
platforms (`libfold.a`, `libfold.so`, `fold.pc`) and freestanding `wasm32`.

See [HISTORY.md](HISTORY.md) for the full origin timeline of the engine,
script handlers, Han data ownership, and binary table format.

## License Profiles

- `FOLD_DATA_PROFILE=full` (default): includes the Unlicense core engine,
  essential Han tables, Japanese public-domain/CC0 tables, and the attributed
  rare-Han and Unihan tiers (with scoped `NOTICE` and `licenses/`).
- `FOLD_DATA_PROFILE=unlicense-core`: 100% public-domain Unlicense build with
  zero third-party-licensed data tiers.

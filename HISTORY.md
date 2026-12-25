# History and Origin of libfold

`libfold` is a standalone, Unlicense, freestanding C11 universal text-folding,
transliteration, and tokenization library. It unifies and supersedes months of
independent text-folding development across multiple projects, languages, and
platforms into one shared, zero-dependency engine.

## Timeline of Origins

### 1. Early Transliteration Ancestors (April to June 2026)

The earliest direct ancestor of `libfold`'s transliteration tables began in
April 2026 in `org-stable-ids`, an Emacs Lisp slugifier that paired NFD
combining-mark stripping with a 77-entry lookup table covering 19 Latin special
letters and ligatures, 25 lowercase Greek letters, and 33 lowercase Cyrillic
letters.

In June 2026, `muzaiten` built its initial `Search::Fold` engine in C++ around
that same Latin, Greek, and Cyrillic foundation, adding Hepburn kana
romanization (with yoon digraphs and sokuon gemination), a seed kanji
dictionary, a highlight source-index projection map (`srcIndex`), and `kVersion = 1`
for disk-cache invalidation. Weeks later, `picard-foldinitial` ported that
early engine to Python so MusicBrainz Picard directory-bucketing scripts could
match library search folding.

### 2. Shared Tables, NFKC, and the Conformance Corpus (July to September 2026)

Design analysis in late July 2026 established the core architectural boundary
that still defines `libfold`: deterministic, compositional primary folding
(where any substring of native text folds to a substring of the folded haystack)
is strictly separated from one-to-many phonetic reading resolution (emitted as
alternate segments on the index side).

In early September 2026, `kVersion = 2` introduced per-unit NFKC normalization
(handling half-width katakana with voiced marks as one unit), Japanese
iteration-mark expansion (`々`, `ゝ`, `ヽ`, `ゞ`, `ヾ`), externalized JSON
tables, and the golden conformance corpus (`fold_cases.tsv`).

### 3. Compiled All-Scripts Engine and Multi-Reading Alternates (September 2026)

In late September 2026, `kVersion = 3` added `U+001F` segment separation so
anchored and fuzzy queries evaluate each folded reading independently. Immediately
afterward, `kVersion = 4` replaced runtime normalization pipelines with a
build-time compiled table architecture driven by `foldgen.py`:

- Thirteen hand-authored per-script JSON tables (`latin`, `punctuation`,
  `greek`, `cyrillic`, `armenian`, `georgian`, `kana`, `han`, `hangul`, `thai`,
  `brahmic`, `abjad`, `other`) combined with Unicode character data and
  name-derived syllabaries (Ethiopic, Cherokee, Canadian syllabics, Bopomofo,
  Mongolian, NKo, Lisu, Tifinagh, Hentaigana, Runic).
- Full script handlers for Greek (letter-by-letter, ELOT 743 modern, phonetic),
  Cyrillic (with Ukrainian, Belarusian, and Serbian variants), Armenian (Eastern
  and Western), German digraphs and `ü -> i`, Hangul (written, spoken boundary
  assimilation, McCune-Reischauer), Thai and Lao syllable parsing, Brahmic
  (North Indian schwa deletion, Bengali, South Indian, Sinhala, Myanmar, Khmer),
  Abjads (Arabic, Persian, Urdu, Hebrew, Yiddish, Syriac, Thaana), and Tibetan
  Wylie.
- Verified across 300,000 raw/NFC/NFD canonical-equivalence triples and
  independent multi-round review.

### 4. Clean-Room Han Data Ownership and ICU Retirement (September to October 2026)

Because Han character readings are inherently table-driven, `muzaiten` retired
ICU and `uconv` in favor of an owned, auditable dataset designed from the outset
to be extracted into an embeddable library:

- **Essential Han tier (Unlicense):** 10,563 hand-authored ideographs covering
  GB2312, Big5 Level 1, JIS X 0208, and KS X 1001, produced through clean-room
  multi-model authoring and cross-model adjudication, mechanically checked
  against Unihan.
- **Chinese word table and polyphones (`kVersion = 5` to `v7`):** Conventional
  Korean name spellings (`v5`), a 3,500+ entry Chinese compound word table
  (`words.tsv`) with bidirectional maximum matching and function-word tie-breaks,
  folded simplified word keys (`v6`), and per-position Chinese polyphone
  enumeration (`v7`) with lockstep run caps (64 pinyin variants, 128 total
  segments).
- **Regression tooling:** `fold-sweep.py` (comparing base vs candidate across
  CC-CEDICT, phrase fixtures, and corpora) and `fold-han-data.py` checks
  (`edge-particle`, `opencc`, `joined-key`, `duplicate`, `family-target`,
  `variant-guard`).
- **Cross-script policy and Thai short-o (`kVersion = 8`):** Settled broad
  cross-script recall with no language selector, fixed Thai `็อ` short-o before
  finals (`ล็อก` -> `lok`), and preserved distinct native Thai marks.
- **Unihan 18.0.0, provenance, and capped uniform choices (`kVersion = 9`):**
  Upgraded the rare-Han reference pin to Unihan 18.0.0, established deterministic
  provenance sidecars (`fold-han-provenance/1`), pinned Taiwan CNS 11643 under
  `OGDL-Taiwan-1.0` with the `cns-mou3/1` quality rule, authored 1,266 partial
  rare-tier rows (including 1,233 General Standard `tgh` entries), and ensured
  capped repeated-character Han strings retain every uniform k-th reading.

### 5. Binary MZFT Format and WebAssembly Port in `mahaf` (October 2026)

In mid-October 2026, `mahaf` needed the exact same folding behavior inside both
native Haskell and `wasm32-wasi` (desktop browser and mobile WAMR AOT) without
Qt, ICU, or a C++ runtime:

- Created the language-neutral little-endian binary table format (`MZFT` v1),
  compiled into a read-only C byte array with zero runtime file I/O.
- Added four canonical normalization sections (`CCCR`, `CDEC`, `CDCP`, `CCMP`)
  plus arithmetic Hangul composition so a freestanding runtime performs full
  UAX #15 NFC normalization from the exact same Unicode version as the fold
  tables.
- Ported `kVersion = 9` rule for rule into Haskell (`mahaf:search`), verified by
  differential testing across 373,121 fold inputs, 60,300 fuzzy inputs, and
  8,000 queries, and paired with SIMD (`__SSE2__` / `__wasm_simd128__`) exact
  matching.

### 6. Three-Way Drift and Convergence on `libfold` (November to December 2026)

By late December 2026, three separate folding implementations had drifted apart:

1. `muzaiten` advanced to `kVersion = 10` (fixing Hangul `ㅀ`/`ㄶ` coda
   assimilation after silent `ㅎ` drops and adding two-pass tied bidirectional
   Chinese word segmentation so competing splits like `音樂觀` retain both
   `yinleguan` and `yinyueguan`), then stripped Qt6 completely in favor of
   standard C++ and `libutf8proc` (which introduced a Unicode 18.0 vs Python
   16.0 NFC drift).
2. `mahaf` remained pinned at `kVersion = 9` in Haskell, missing the v10 Hangul
   and tied-Chinese fixes and lacking source-index mapping (`srcIndex`).
3. `picard-foldinitial` remained frozen at the June 2026 Python subset.

At the same time, real-world multilingual retrieval testing in `karst` revealed
that standard SQLite FTS5 `porter unicode61` indexing missed 61% of a
multilingual world-music corpus written in unspaced scripts (Han, Kana, Hangul,
Thai) and degraded Portuguese diacritics through English stemming. Because
substring-oriented `foldSegments()` concatenates syllables without spaces, FTS5
also needed space-delimited word and syllable tokenization (`fold_fts_tokens`).

## Architectural Synthesis: `libfold`

`libfold` resolves this history into one permanent, shared foundation:

- **Freestanding ISO C11 (`-std=c11`):** Zero OS syscalls, zero Qt, zero ICU,
  zero `libutf8proc`, zero C++ runtime. Compiles natively (`libfold.a`,
  `libfold.so`, `fold.pc`) and for `wasm32` (`-msimd128`-friendly).
- **Single-version built-in NFC:** Incorporates `mahaf`'s table-driven UAX #15
  canonical normalization directly into the C11 core, guaranteeing runtime NFC
  and compiled tables always match the exact same Unicode database.
- **UTF-8 public API with UTF-32 internals:** Eliminates legacy UTF-16
  surrogate-pair bugs on astral CJK keys, provides Unicode scalar `srcIndex`
  highlight maps, and stores static strings in a compact UTF-8 pool with
  12-byte word records.
- **Unified v10+ engine and `fold_fts_tokens`:** Carries all v10 Hangul and
  tied-Chinese improvements, optional freestanding `fold_tables_from_memory()`
  loading alongside compiled `.rodata` tables, and FTS5-ready word/syllable +
  per-scalar unspaced-script tokenization.
- **Japanese Kanji and Okurigana:** Coalesces `(Han | Kana)` runs during the
  Japanese alternate pass over 3-layer public-domain/CC0 tables (`kanji.tsv`,
  `okurigana.tsv`, `words.tsv`, `names.tsv`) verified offline against
  unshipped reference dictionaries.
- **Strict license hygiene:** Ships clean `FOLD_DATA_PROFILE=full` (with
  scoped `NOTICE`, `UNICODE-LICENSE.txt`, and `licenses/` for attributed rare
  Han and Unihan tiers) and `FOLD_DATA_PROFILE=unlicense-core` (Unlicense core
  plus Unicode 16.0.0 UCD normalization under `UNICODE-LICENSE.txt`, excluding
  Unihan, CNS, OpenCC, and rare-Han tiers), with zero CC BY-SA data ever
  included.

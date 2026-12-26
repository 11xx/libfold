# Binary Fold Tables, Format 6 (MZFT)

`tools/foldgen.py` compiles the script JSON tables, authored Han tables,
Japanese kanji/okurigana/variant/counter/word/name tables, optional Unihan
tables, and canonical normalization and cluster data from `data/ucd/`
into one little-endian binary blob (`MZFT`). Both the compiled-in `.rodata`
tables and runtime `fold_tables_from_memory()` read the exact same binary
layout with zero parsing and zero OS syscalls.

## Header and Directory

| Offset | Type | Field |
| --- | --- | --- |
| 0 | 4 bytes | magic, `MZFT` |
| 4 | u32 | format version, `6`; other versions are refused |
| 8 | u32 | data digest: first 32 bits of SHA-256 over all compiled tables |
| 12 | u32 | section count `n` |
| 16 | 16 * `n` bytes | directory entries |

Each directory entry is a 4-byte ASCII tag followed by three little-endian `u32`
fields: `offset` from file start, `count` of records, and `rec_size` in bytes.
All sections start on a 4-byte boundary. Readers validate `offset + count * rec_size`
in 64-bit arithmetic before dereferencing any section.

`fold_tables_from_memory()` accepts a buffer only if folding with it stays in
bounds and terminates: every offset, count and string reference is in range,
Hangul and kana entries carry kind `Script` and a payload their handler can
index, and no `Expand` or `DCMP` string holds a scalar of kind `Expand`.
Rule lists must carry the numbering this build was compiled with.
Sort order, enumeration values and spellings are the generator's
responsibility: wrong ones give wrong readings, never an invalid access.

## Packed UTF-8 String References (`fold_str`)

The `POOL` section stores deduplicated UTF-8 byte sequences. A `fold_str` is a
single `u32` packed as `(byte_offset << 8) | byte_length`:

- `byte_offset`: 24-bit offset into `POOL` (up to 16 MiB)
- `byte_length`: 8-bit UTF-8 byte length (0 to 255 bytes)
- `0` represents the empty string.

Strings referenced directly by 32-bit `BMP ` / `ASTR` entry payloads (17-bit
offset, 6-bit length) are emitted first in `POOL`, guaranteeing their offsets
stay below `131072` regardless of total dictionary size.

Word records (`CWRD`, `JWRD`, `JNAM`, `JCNT`, `THWD`, `HGIV`, `ABJW`, `CYRW`)
hold three `fold_str` fields (`key`, `value`, `alternate`), occupying exactly
12 bytes per record, sorted in lexicographical UTF-8 byte order (identical to
Unicode scalar order).

## Code Point Entries (`BMP `, `ASTR`)

Each 32-bit entry packs:

| Bits | Field |
| --- | --- |
| 0..2 | `kind`: 0 Keep, 1 Char, 2 Pool, 3 Drop, 4 Script, 5 Expand |
| 3..7 | `script`: 0 None .. 21 Hangul, 22 ArabicFa (Persian/Urdu letters), 23 LatinVi (Vietnamese letters), 24 LatinViAlt (Vietnamese letters that a convention of another language respells) |
| 8 | `decomp`: 1 if script handlers read `DCMP` for this code point |
| 9..14 | `length`: UTF-8 byte length in `POOL` (Pool, Expand) |
| 15..31 | `payload`: BMP scalar (Char), pool offset (Pool, Expand), or handler id (Script) |

An astral code point absent from `ASTR` is `Keep` with script `Han` inside an
`AHAN` range, and `Keep` with script `None` elsewhere.

## Sections

| Tag | Record Size | Fields |
| --- | --- | --- |
| `POOL` | 1 | UTF-8 string pool bytes |
| `META` | 68 (17 x u32) | `chinese_longest`, `ja_word_longest`, `ja_name_longest`, `ja_oku_stem_longest`, `thai_longest`, `armenian_eastern` (2), `armenian_western` (2), `latin_styles` (2 x 2), `profile_flags`, `ja_counter_longest`, `abjad_word_longest`, `rule_names_digest` |
| `BMP ` | 4 (u32) | 65,536 entries for U+0000..U+FFFF |
| `ASTR` | 8 (2 x u32) | `cp`, `entry`, sorted by `cp` |
| `AHAN` | 8 (2 x u32) | `first`, `last` astral Han ranges |
| `DCMP` | 8 (2 x u32) | `cp`, `fold_str` handler decomposition, sorted by `cp` |
| `KANA` | 36 (9 x u32) | `kind`, `wapuro`, `hepburn`, `consonant`, `combine`, `vowel`, `voiced`, `semivoiced`, `hira` |
| `HANG` | 268 (67 x u32) | Revised Romanization (row 0), McCune-Reischauer (row 1): 19 initial, 19 voiced initial, 21 vowel, 7 coda, 1 lateral |
| `HSUR` | 12 (3 x u32) | `key`, `syl0`, `syl1`, sorted by UTF-8 `key` |
| `HGIV` | 12 (3 x u32) | `key`, `value`, `alternate`, sorted by UTF-8 `key` |
| `HPYB` | 2 (u16) | default pinyin id for U+3400..U+9FFF (0 = none) |
| `HPYA` | 8 (2 x u32) | `cp`, `pinyin_id`, sorted by `cp` |
| `HRDL` | 12 (3 x u32) | `cp`, `offset`, `count` into `HRDI`, sorted by `cp` |
| `HRDI` | 2 (u16) | pinyin ids for multi-reading Han ideographs |
| `PINY` | 4 (fold_str) | pinyin syllable strings by id (id 0 is empty) |
| `JWRD` | 12 (3 x u32) | Japanese words (`key`, `value`, `alternate`), sorted by UTF-8 `key` |
| `JNAM` | 12 (3 x u32) | Japanese names (`key`, `value`, `alternate`), sorted by UTF-8 `key` |
| `JOKU` | 20 (5 x u32) | Japanese okurigana (`stem`, `okurigana`, `reading`, `alternate`, `verb_class`: 0 raw .. 12 v5k-s), sorted by `(stem, okurigana)` UTF-8 |
| `JKAN` | 16 (4 x u32) | Japanese single-kanji readings (`cp`, `reading`, `alternate`, `on_reading`); bit 31 of `cp` (`0x80000000`) marks standalone pure-Han matching, sorted by `cp & 0x7FFFFFFF` |
| `JVAR` | 8 (2 x u32) | Japanese Kyujitai/variant to modern lookup map (`variant_cp`, `modern_cp`), sorted by `variant_cp` |
| `JCNT` | 12 (3 x u32) | Japanese numeral and counter readings (`key`, `value`, `alternate`), sorted by UTF-8 `key` |
| `CWRD` | 12 (3 x u32) | Chinese words under simplified UTF-8 keys (`key`, `value`, `alternate`), sorted by UTF-8 `key` |
| `GRKS` | 112 (28 x u32) | 25 letter `fold_str`, `pair_first`, `pair_count`, `front_gamma` |
| `GRKP` | 20 (5 x u32) | `first`, `second`, `a`, `b`, `kind` |
| `CMPB` | 4 (u32) | 2,048-word bitset over BMP code points that NFC can change or that can join what precedes them |
| `CMPA` | 4 (u32) | astral code points of the same kind, sorted |
| `TIBT` | 8 (2 x u32) | `role`, `roman` for U+0F00..U+0FFF |
| `ABJB` | 12 (3 x u32) | `first`, `last`, `offset` into `ABJC`, sorted by `first` |
| `ABJC` | 24 (6 x u32) | `role`, `value[3]`, `soft`, `geresh` |
| `ABJK` | 56 (14 x u32) | Arabic article/waw/yeh/marbuta (3 each), Hebrew final he (2) |
| `ABJW` | 12 (3 x u32) | Arabic, Persian, Urdu and Hebrew words written without vowels (`key` as in the primary fold or, for a word its letters distinguish, as written; `value` formal reading, `alternate` common reading), sorted by UTF-8 `key` |
| `BRHB` | 16 (4 x u32) | `first`, `last`, `offset`, `reading | (script_id << 8)`, sorted by `first` |
| `BRHC` | 20 (5 x u32) | `role` (0 None .. 11 Geminate, 12 Silencer, 13 Shifter, 14 PreSign), `inherent`, `roman`, `alt`, `nukta` |
| `BRHM` | 12 (3 x u32) | `first`, `second`, `roman` two-part vowel merges (NFD sign pairs and table overrides), sorted by `(first, second)` |
| `BRHK` | 12 (3 x u32) | `first`, `second`, `roman` conjunct clusters |
| `THAI` | 28 (7 x u32) | `role`, `vowel`, `thai`, `initial[2]`, `final[2]` for U+0E00..U+0E7F |
| `LAOC` | 28 (7 x u32) | same for U+0E80..U+0EFF |
| `THWD` | 12 (3 x u32) | Thai words (`key`, `value`, `alternate`), sorted by UTF-8 `key` |
| `THVW` | 8 (2 x u32) | Thai vowel pairs (`style0`, `style1`) |
| `ALPH` | 16 (4 x u32) | `first`, `second`, `initial`, `medial`, sorted per range. In the `latin_styles` ranges `second` is the id of the convention that spells the letter so |
| `CYRS` | 32 (8 x u32) | `map`, `uk`, `be`, `sr` alpha ranges (2 x u32 each) |
| `CYRW` | 12 (3 x u32) | Ukrainian marker words (`key`, `value`, `alternate`), sorted by UTF-8 `key` |
| `CCCR` | 12 (3 x u32) | `first`, `last`, `cls` nonzero canonical combining class runs |
| `CDEC` | 12 (3 x u32) | `cp`, `first`, `count` canonical decomposition slices into `CDCP` |
| `CDCP` | 4 (u32) | decomposed Unicode scalars |
| `CCMP` | 12 (3 x u32) | `first`, `second`, `composite` canonical composition pairs, sorted |
| `UNSP` | 8 (2 x u32) | `first`, `last` sorted disjoint unspaced-script ranges for FTS5, none in ASCII |
| `CEXT` | 12 (3 x u32) | `first`, `last`, `kind` (1 extend, 2 conjunct linker) sorted disjoint cluster-extension ranges for FTS5 |
| `RDIR` | 8 (2 x u32) | `begin`, `count` of each named rule list in `RULE`, numbered as in `src/fold_rule_names.h` |
| `RULE` | 8 (2 x u32) | rule records, see below |
| `CONV` | 28 (7 x u32) | `id`, `script`, `reading`, `kind` (1 transliteration, 2 expansion), and `fold_str` `name`, `languages`, `summary`, sorted by `id` |

## Rule Lists (`RDIR`, `RULE`)

The `rules` of a script file name the letter lists its handler consults. The
directory holds the sets, then the pairs, letters, sequences and spellings, so
the kind of a list follows from its number.

| Kind | Record | Order |
| --- | --- | --- |
| set | letter, 0 | by letter |
| pairs | first letter, letter that may follow | by both |
| letters | letter, the letter read in its place | by letter |
| sequences | `fold_str` text, 0 | as written: the first match wins |
| spellings | letter, `fold_str` text | by letter |

`rule_names_digest` covers the kind and name of each list in directory order. A
library refuses tables that differ in any of these from the ones it was
compiled with.

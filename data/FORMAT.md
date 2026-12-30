# Binary Fold Tables, Format 7 (MZFT)

`tools/foldgen.py` compiles the [language data](../docs/editing.md),
optional Unihan tables and Unicode normalization and cluster data into
one little-endian buffer (`MZFT`). The built-in tables use offsets resolved
at build time. `fold_tables_from_memory()` parses the directory and checks
the references before returning a view of the caller's buffer. Keep both
the buffer and the storage for the view alive and unchanged while in use.

## Header and Directory

| Offset | Type | Field |
| --- | --- | --- |
| 0 | 4 bytes | magic, `MZFT` |
| 4 | u32 | format version, must be `7` |
| 8 | u32 | data digest, the first 32 bits of SHA-256 over the sections |
| 12 | u32 | section count `n` |
| 16 | 16 * `n` bytes | directory entries |

Each directory entry starts with a 4-byte ASCII tag. Three little-endian
`u32` fields follow in order. They give the byte `offset` from the file
start, the record `count` and the record size in bytes (`rec_size`).
All sections start on a 4-byte boundary. The loader checks section bounds
in 64-bit arithmetic.

For the digest, the generator hashes each section's tag, count, record
size and payload in directory order. It skips offsets and alignment
padding. The loader reads the stored digest without recomputing it.

An accepted buffer is safe: every call stays within the buffer and its own
storage, and comes to an end. For that, the loader checks string references,
script IDs, Japanese verb classes, word lengths of at most 63 letters and
the order of script block ranges. Only Armenian, kana, Han and Hangul
entries may have kind `Script`. Kana and Hangul entries must have it, with
a payload their handler can index. An entry with a decomposition must have
a `DCMP` row that is not empty. No `Expand` or `DCMP` string may hold a
scalar of kind `Expand`. Rule list numbers must agree with the compiled
reader, and a list may be empty.

An accepted buffer can still be damaged. A changed letter or a dictionary
out of order loads and gives wrong readings, and the stored digest does not
reveal it. Where a file could be damaged, compare a checksum of all of it
before loading. The generator is responsible for dictionary order and the
meaning of each spelling.

## Packed UTF-8 String References (`fold_str`)

The `POOL` section stores deduplicated UTF-8 byte sequences. A `fold_str` is a
single `u32` packed as `(byte_offset << 8) | byte_length`.

- `byte_offset` is a 24-bit offset into `POOL` (up to 16 MiB).
- `byte_length` is an 8-bit UTF-8 byte count (0 to 255).
- `0` represents the empty string.

Strings referenced directly by 32-bit `BMP ` / `ASTR` entry payloads (17-bit
offset, 6-bit length) are emitted first in `POOL`, guaranteeing their offsets
stay below `131072` regardless of total dictionary size.

Word records (`CWRD`, `JWRD`, `JNAM`, `JCNT`, `THWD`, `HGIV`, `ABJW`, `CYRW`)
hold three `fold_str` fields (`key`, `value`, `alternate`), occupying exactly
12 bytes per record, sorted in lexicographical UTF-8 byte order (identical to
Unicode scalar order).

## Code Point Entries (`BMP `, `ASTR`)

Each entry occupies 32 bits.

| Bits | Field |
| --- | --- |
| 0..2 | `kind` (0 Keep, 1 Char, 2 Pool, 3 Drop, 4 Script, 5 Expand) |
| 3..7 | `script` (0 None .. 21 Hangul, 22 ArabicFa for Persian/Urdu letters, 23 LatinVi for Vietnamese letters, 24 LatinViAlt for Vietnamese letters that another language respells) |
| 8 | `decomp` is 1 if script handlers read `DCMP` for this code point |
| 9..14 | `length` in UTF-8 bytes in `POOL` (Pool, Expand) |
| 15..31 | `payload` holds a BMP scalar (Char), pool offset (Pool, Expand), or handler id (Script) |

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
| `HANG` | 268 (67 x u32) | 19 initial, 19 voiced initial, 21 vowel, 7 coda, 1 lateral. Row 0 uses Revised Romanization and row 1 uses McCune-Reischauer. |
| `HSUR` | 12 (3 x u32) | `key`, `syl0`, `syl1`, sorted by UTF-8 `key` |
| `HGIV` | 12 (3 x u32) | `key`, `value`, `alternate`, sorted by UTF-8 `key` |
| `HPYB` | 2 (u16) | default pinyin id for U+3400..U+9FFF (0 = none) |
| `HPYA` | 8 (2 x u32) | `cp`, `pinyin_id`, sorted by `cp` |
| `HRDL` | 12 (3 x u32) | `cp`, `offset`, `count` into `HRDI`, sorted by `cp` |
| `HRDI` | 2 (u16) | pinyin ids for multi-reading Han ideographs |
| `PINY` | 4 (fold_str) | pinyin syllable strings by id (id 0 is empty) |
| `JWRD` | 12 (3 x u32) | Japanese words (`key`, `value`, `alternate`), sorted by UTF-8 `key` |
| `JNAM` | 12 (3 x u32) | Japanese names (`key`, `value`, `alternate`), sorted by UTF-8 `key` |
| `JOKU` | 20 (5 x u32) | Japanese okurigana (`stem`, `okurigana`, `reading`, `alternate`, `verb_class` from 0 raw to 12 v5k-s), sorted by `(stem, okurigana)` UTF-8 |
| `JKAN` | 16 (4 x u32) | Japanese single-kanji readings (`cp`, `reading`, `alternate`, `on_reading`), sorted by `cp & 0x7FFFFFFF`. Bit 31 of `cp` marks a standalone noun reading to retain in name contexts. All rows allow independent readings and compound synthesis. |
| `JVAR` | 8 (2 x u32) | Japanese Kyujitai/variant to modern lookup map (`variant_cp`, `modern_cp`), sorted by `variant_cp` |
| `JCNT` | 12 (3 x u32) | Japanese numeral and counter readings (`key`, `value`, `alternate`), sorted by UTF-8 `key` |
| `CWRD` | 12 (3 x u32) | Chinese words under simplified UTF-8 keys (`key`, `value`, `alternate`), sorted by UTF-8 `key` |
| `GRKS` | 112 (28 x u32) | 25 letter `fold_str`, `pair_first`, `pair_count`, `front_gamma` |
| `GRKP` | 20 (5 x u32) | `first`, `second`, `a`, `b`, `kind` |
| `TIBT` | 8 (2 x u32) | `role`, `roman` for U+0F00..U+0FFF |
| `ABJB` | 12 (3 x u32) | `first`, `last`, `offset` into `ABJC`, sorted by `first` |
| `ABJC` | 24 (6 x u32) | `role`, `value[3]` (including Thaana mark spellings by style), `soft`, `geresh` |
| `ABJK` | 56 (14 x u32) | Arabic article/waw/yeh/marbuta (3 each), Hebrew final he (2) |
| `ABJW` | 12 (3 x u32) | Arabic-script, Hebrew and Syriac words (`key`, `value`, `alternate`), sorted by UTF-8 `key` |
| `BRHB` | 16 (4 x u32) | `first`, `last`, `offset` into `BRHC`, a word with `reading` in the low byte and `script_id` in the higher bits, sorted by `first` |
| `BRHC` | 20 (5 x u32) | `role` (0 None .. 11 Geminate, 12 Silencer, 13 Shifter, 14 PreSign), `inherent`, `roman`, `alt`, `nukta` |
| `BRHM` | 12 (3 x u32) | `first`, `second`, `roman` two-part vowel merges (NFD sign pairs and table overrides), sorted by `(first, second)` |
| `BRHK` | 12 (3 x u32) | `first`, `second`, `roman` conjunct clusters |
| `THAI` | 28 (7 x u32) | `role`, `vowel`, `thai`, `initial[2]`, `final[2]` for U+0E00..U+0E7F |
| `LAOC` | 28 (7 x u32) | same for U+0E80..U+0EFF |
| `THWD` | 12 (3 x u32) | Thai and Lao words (`key`, `value`, `alternate`), sorted by UTF-8 `key` |
| `THVW` | 8 (2 x u32) | Thai vowel pairs (`style0`, `style1`) |
| `ALPH` | 16 (4 x u32) | `first`, `second`, `initial`, `medial`, sorted per range. In the `latin_styles` ranges `second` is the ID of the convention that supplies the spelling. |
| `CYRS` | 32 (8 x u32) | `map`, `uk`, `be`, `sr` alpha ranges (2 x u32 each) |
| `CYRW` | 12 (3 x u32) | Cyrillic language clues (`key`, `value`, `alternate`), sorted by UTF-8 `key` |
| `NFCI` | 1 | 8,704 page numbers, indexed by code point divided by 128 |
| `NFCQ` | 2 (u16) | Pages of 128 records. Bits 0 through 7 give the canonical combining class. Bit 8 marks a scalar that NFC can change or that can join what precedes it. |
| `CDEC` | 12 (3 x u32) | `cp`, `first`, `count` canonical decomposition slices into `CDCP` |
| `CDCP` | 4 (u32) | decomposed Unicode scalars |
| `CCMP` | 12 (3 x u32) | `first`, `second`, `composite` canonical composition pairs, sorted |
| `RDIR` | 8 (2 x u32) | `begin`, `count` of each named rule list in `RULE`, numbered as in `src/fold_rule_names.h` |
| `RULE` | 8 (2 x u32) | rule records, see below |
| `CONV` | 28 (7 x u32) | `id`, `script`, `reading`, `kind` (1 transliteration, 2 expansion, OR with 4 for opt-in), and `fold_str` `name`, `languages`, `summary`, sorted by `id` |

The scalar property lookup uses record `128 * NFCI[cp / 128] + cp % 128` of `NFCQ`.
Identical pages share a page number. The loader requires 1 to 256 complete
pages and checks every page number. Below U+0300 the class and flag are
both zero, so the NFC reader skips the lookup. Bit 9 marks a letter of
an unspaced script and must be zero for ASCII. Bits 10 and 11 hold the
cluster extension kind (0 none, 1 extend, 2 conjunct linker). The
remaining bits must be zero.

Every row in `conventions.json` requires a boolean `default`. The only
valid `CONV` kinds are 1 and 2 for defaults and 5 and 6 for opt-in rows.
A token style field holds eight bits, including the primary fold. The
generator checks that a reading fits the field and its script handler.
Han readings from 4 onward share one bit in the script field. A second
byte selects the additional spelling, independently of the Taiwan choice.
Han spelling sequences in `RULE` use UTF-8 byte order on `key=value` strings.
The Wade-Giles keys and values are unmarked Latin syllables.
Cantonese uses separate character maps for Jyutping and customary spelling.
Each compound key has two or more simplified Han characters, and each
value has one lowercase Latin syllable per character, separated by spaces.
The generator derives the pairs that can begin a compound from the keys.
The Hokkien place list has the same encoding. Its character map supplies
only suffixes after a listed name. A sequence built from multiple word
files requires unique keys across all files after simplification. Local names
share the Hong Kong word data with the customary Cantonese convention.

## Word encodings

- **Chinese (`CWRD`).** Readings use space-separated toneless pinyin.
  The prefix `place:` on `value` marks a place. The prefix `tw:` on
  `alternate` links that reading to the other Taiwan choices in the text.
  A single-character Taiwan row also supplies the corresponding syllable
  of a longer word with the same ordinary reading at that position.
- **Japanese (`JWRD`, `JNAM`).** A leading digit on `value` counts source
  scalars in the first part. A vertical bar divides parts and a dot
  separates vowels. For example, 坂本龍一 has `2さかもと|りゅういち`.
  A component marked `family` has a key prefixed with `F` and, for
  two or more kanji, a plain key. One marked `given` has only the key
  prefixed with `G`. The rows of `family-parts.tsv` and `given-parts.tsv`
  have keys prefixed with `f` and `g`. If one component is missing,
  positional spelling rules can compose a two-kanji family or a two- or
  three-kanji given name. Name sounds stay inside one component span. The
  `native_initials` and `native_finals` mappings in `ja/rules.json`
  give an unlisted two-kanji compound a second reading in one span.
- **Arabic script, Hebrew and Syriac (`ABJW`).** The key is the primary fold
  unless an `exact` row in `abjad/*.tsv` preserves the original spelling. Reading 2
  uses `value` in all three scripts. An Arabic `article` row prefixes al
  to `value` and keeps the bare spelling in `alternate`. The generator also emits a key retaining
  a final `word_letters` character beside the folded one. An `exact` row has
  only the original key, so a folded he cannot supply the reading of a ta
  marbuta. A `regional` row ends its key with `+`. It directly follows
  the plain key when there is one, and only a text with an ArabicFa letter
  reads it. Arabic-script reading 3 and Hebrew reading 4 use `alternate`
  when present and fall back to `value`. A Hebrew row that repeats its
  reading gets a derived `alternate` when it spells het or a soft kaf. Arabic-script reading 4 and
  Hebrew reading 3 derive catalogue forms from reading 2, including
  words composed from a known stem and affixes.
- **Thai and Lao (`THWD`).** The `value` field holds space-separated
  columns for the standard, common, name and phrase readings. An empty
  column uses the standard spelling. An empty standard column makes the
  word visible only in the specified readings. A second common spelling
  goes in `alternate`.
- **Cyrillic (`CYRW`).** The key is a lower-case word in NFC. The language
  code goes in `value`. A Ukrainian clue that applies only to the national
  reading has an empty `value` and the code `uk` in `alternate`.
  The `uk_local` and `be_local` sequences and their same-named final pairs
  enable map readings without providing a language vote. The `ky_words`
  sequence holds whole words whose first letter belongs to `ky_initials`.

Latin keyboard readings use ordinary rule lists, separate from the two
`latin_styles` ranges. Their spelling keys mark the letters that select
the Latin alternate handler. The Telex and numbered pinyin tone lists
supply the key written after the syllable.

## Rule Lists (`RDIR`, `RULE`)

The position of an entry in `RDIR` gives the list number. The lists are
grouped by kind in the order below.

| Kind | Record | Order |
| --- | --- | --- |
| set | letter, 0 | by letter |
| pairs | first letter, letter that may follow | by both |
| letters | letter, the letter read in its place | by letter |
| sequences | `fold_str` text, 0 | source order, with the exceptions below |
| spellings | letter, `fold_str` text | by letter |

Brahmic `name_endings` lists suffixes in matching order, with their
last letters in `name_final`. The Brahmic `scholarly_scripts` set stores each representative letter
as the first code point of its aligned 128-character block.

The following groups of sequences use a different order.

- Abjad affixes store space-separated `letters=reading/common` entries,
  with the second spelling optional. A leading `!` on the first spelling
  restricts the affix to texts without Persian or Urdu letters, or for the
  catalogue reading to such words. Suffix
  letters run in reverse order. The edge code point modulo the record
  count selects a bucket. Longer affixes come first within the bucket.
- Abjad patterns store space-separated `shape=reading/common` entries.
  For a shape of length n, record 2n contains literal initials and 2n+1
  contains consonant placeholders as initials. Each preserves source order.
- Korean compounds sort by the two syllables at the join, followed by the
  spelling with the slash. The stored string for `서울/역` is `울역서울/역`.
- Lao vowels use sound, French, geographic and phrase spellings in Thai vowel table order.
- Tibetan spoken forms sort by key and store `key=reading`.
- Indic, Tamil part, Khmer and Burmese word spellings store one NFC key per `word=reading` record,
  sorted by the first two characters, then longest first, then by key.
- Burmese rhymes sort by the first two characters and keep source order
  within each group. Individual signs in `burmese_local_sign` apply only
  to the customary reading when no longer rhyme matches.
- Sound classes in `sound.json` use 26 strings in order of initial letter
  from `a` through `z`. Each string holds space-separated `spelling=classes`
  rules in source order. An optional leading `^` requires token start.
  Spellings have one to three lower-case ASCII letters. The right side
  is `-` for silence or up to one class per letter, an upper-case consonant
  or a vowel group (`a`, `i`, `u`). The `long` letter list maps consonant
  classes for words with at least four consonants.

`rule_names_digest` covers the kind and name of each list in directory
order. The loader requires the same digest as the compiled reader.
The digest does not cover how a list encodes its strings. Use a new
format version if existing readers cannot read the encoding.

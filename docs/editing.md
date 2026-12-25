# Editing the language data

Work from the repository root. Edit the UTF-8 files under `data/tables/`.
The library reads compiled tables, so editing a source file alone won't
change the output of the command-line tool.

Regeneration needs Python 3. The full check also uses GNU Make, GCC and
Clang with C++26 support, the Clang WebAssembly toolchain, Node.js and
pkg-config. Use Python with SQLite FTS5 support to run the search tests.

## Change a rule

Take two examples, one that should change and one that should stay the same.
In Greek, the pair ευ reads `ef` before χ in ευχή and `ev` before γ in
ευγενής. To see what controls that choice, try removing χ from the rule
in a clean copy, then put it back.

### Find the rule

```sh
make
tools/explain.py ευχή
printf '%s\n' ευχή ευγενής | build/fold-cli --explain
```

The readings come from the built library. The Python tool also looks for
matching keys in the source tables. Treat those rows as leads. A matching
key can belong to a different reading, and the tool can miss a rule that
depends on a nearby letter.

In [greek.json](../data/tables/greek.json), the `u_diphthongs` entry for ευ
gives the choices `["ev", "ef"]`. The file's `_doc` explains when each applies.
The following letter matters, so look for the list of voiceless letters.

```sh
grep -n 'voiceless' data/tables/greek.json
grep -n 'FOLD_SET_GREEK_VOICELESS' src/*.c
```

The first command finds `rules.sets.voiceless`. The second finds the code
that consults it. For another rule, look up its generated name in
[src/fold_rule_names.h](../src/fold_rule_names.h).

### Check the effect

Remove χ from the `voiceless` string, leaving the letters on either side
in place. Rebuild the tables, then the library and tool.

```sh
make tables
make
printf '%s\n' ευχή ευγενής | build/fold-cli --explain
```

The alternate readings of ευχή should change from `efchi` and `efhi` to
`evchi` and `evhi`. The primary fold `eyche` and the readings of ευγενής
should stay the same. Restore χ between φ and ψ before continuing.

### Test the intended readings

Look for existing cases in [tests/fold_cases.tsv](../tests/fold_cases.tsv).
Add missing examples, using a literal tab between fields.

```text
ευχή	eyche	efchi	efhi
ευγενής	eygenes	evgenis	evyenis
```

The first field is the input. The second tests the primary fold. If you
include any alternates, list the full set of distinct readings after the
input, primary first, in output order. Check the expected spellings against
the rule before accepting changes to existing cases.

```sh
make tables
make
printf '%s\n' ευχή ευγενής | build/fold-cli --explain
make -j4 check
```

Check that the output agrees with the test rows. The suite regenerates
both data profiles and compares them with the files in `src/`. If the
comparison fails, rerun `make tables` and inspect the differences.

For the exercise, remove the test rows you added. For a real fix, commit
the source, tests and changed generated files together. The generator writes
`src/fold_tables_*.inc` and `src/fold_rule_names.h`. Leave those files to it.

## Find the right table

For a single word, start with `tools/explain.py 三線`. The row for 三線 in
`ja/words.tsv` supplies the Japanese reading `さんしん` (`sanshin`). A change
to the row for 三 alone could affect other words. Use the same test and
rebuild steps as for a rule.

| Text | File under `data/tables/` |
| --- | --- |
| Japanese words and names | `ja/words.tsv`, `ja/names.tsv` |
| Single kanji and older forms | `ja/kanji.tsv`, `ja/variants.tsv` |
| Inflected Japanese words and counters | `ja/okurigana.tsv`, `ja/counters.tsv` |
| Chinese words | `han/words.tsv` (simplified keys, tone-marked pinyin) |
| Chinese characters | The table in `han/` that lists the character, or the Unihan data below |
| Thai and Lao | `thai.json` |
| Arabic, Persian, Urdu, Hebrew, Yiddish, Syriac and Thaana | `abjad.json` |
| Indic and other Brahmic scripts | `brahmic.json` |
| Hangul, kana, Tibetan, Greek, Cyrillic, Armenian, Georgian and Latin | The JSON file named for the script |
| Other letter mappings | `other.json`, `classical.json` |
| Punctuation | `punctuation.json` |

Some spellings come from Unicode character names. If there is no explicit
entry, see `syllable_by_name` in [foldgen.py](../tools/foldgen.py) for
scripts such as Cherokee and Ethiopic.

## Rule lists

Look under `rules` in the script's JSON file. Chinese and Japanese have
separate files, `han/rules.json` and `ja/rules.json`.

- `sets` list letters. `pairs` map a first letter to possible followers.
- `letters` replace one letter with another. `spellings` map a letter to text.
- `sequences` are tried in order. Put a longer sequence before its prefix
  or the generator will reject it.

The C reader decides when to use a list. Adding a list or changing its kind
requires a matching reader. The [rule tests](../tests/test_fold_rules.py)
check for the generated name in the C sources.

## Add or change a convention

[conventions.json](../data/tables/conventions.json) gives alternate spellings
names callers can select. Keep existing IDs stable. Give a new convention an
unused ID and put removed IDs in `retired` so saved settings keep their meaning.

- `name` is the selection key. `languages` lists lower-case ISO 639 codes.
  Describe the spelling in `summary`.
- `script` and `reading` select a spelling the C reader can produce. See
  `SCRIPT_READINGS` in `tools/foldgen.py` for the accepted pairs.
- Use `transliteration` for a conventional spelling and `expansion` for an
  extra search spelling, such as `miller` for Müller.

Latin conventions can share a reading. Add a matching key under `alternates`
in [latin.json](../data/tables/latin.json) for each `LatinAlt` convention.
Map lower-case letters to spellings. Conventions sharing a reading must
agree on any letter they have in common.

Rebuild and test as above. Check `build/fold-cli --list-conventions` and
try the example with `--conventions` by name and by language.

## Unicode and Unihan data

The generator reads the Unicode Character Database from the single version
directory in `data/ucd/`. A release consists of `UnicodeData.txt`,
`CompositionExclusions.txt`, `SpecialCasing.txt`, `NormalizationTest.txt`
and `ReadMe.txt` from the same release. The directory name is the version
number. Check `UNIFIED_HAN_RANGES` and `UNSPACED_SCRIPT_RANGES` in
`tools/foldgen.py` for blocks that need adding when changing versions.

The Unihan archive has its own version and checksum in
[fold-han-data.py](../tools/fold-han-data.py). To override a generated
character, supply its readings and any simplified form in `data/tables/han/`.
For rare characters, follow the [provenance rules](../tools/fold-han-rare.md).

After changing Unicode versions or which characters the hand-edited tables
cover, regenerate the TSV files in `data/unihan/` before running `make tables`.

```sh
tools/fold-han-data.py generate --allow-unassigned
```

The tool downloads the pinned archive if absent from its cache. It skips
unassigned entries and warns if it finds any. Review the changes and run
the same rebuild and tests as for a rule.

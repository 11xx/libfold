# Editing the language data

The readings live in plain tables under `data/`. The C engine and the
generated files (`src/fold_tables_*.inc`) are never edited to fix a reading.

## Fix one reading

1. See what the library does today:

   ```sh
   make
   tools/explain.py 三線
   ```

   It prints every reading with the convention it follows and the
   characters it changed, then the file and line of each table row behind it.

2. Edit that row, or add one to the table that owns the text. Each file starts
   with its column layout.

   | Text | Table |
   | --- | --- |
   | Japanese word | `data/tables/ja/words.tsv` |
   | Japanese person or band | `data/tables/ja/names.tsv` |
   | Japanese single kanji | `data/tables/ja/kanji.tsv` |
   | Japanese verb or adjective with kana ending | `data/tables/ja/okurigana.tsv` |
   | Japanese counter or number form | `data/tables/ja/counters.tsv` |
   | Old kanji form to modern form | `data/tables/ja/variants.tsv` |
   | Chinese word | `data/tables/han/words.tsv` |
   | Chinese single character | the file in `data/tables/han/` that already lists it |
   | Thai or Lao | `data/tables/thai.json` |
   | Arabic, Persian, Urdu, Hebrew, Yiddish, Syriac, Thaana | `data/tables/abjad.json` |
   | Indic and Southeast Asian scripts | `data/tables/brahmic.json` |
   | Tibetan | `data/tables/tibetan.json` |
   | Hangul, kana, Greek, Cyrillic, Armenian, Georgian, Latin | the file in `data/tables/` with that name |
   | Ethiopic, Cherokee, Yi, Vai, Canadian syllabics, Bopomofo, Mongolian, NKo, Lisu, Tifinagh | the character's Unicode name, read by `syllable_by_name` in `tools/foldgen.py` |
   | Any other living script | `data/tables/other.json` |
   | Ancient and scholarly scripts | `data/tables/classical.json` |

   Files in `data/unihan/` are generated from the pinned Unihan archive by
   `tools/fold-han-data.py generate --allow-unassigned`. To override one of
   their characters, add it to a table in `data/tables/han/` and generate again.
   The rare tables (`uro`, `extb`, `extc`, `tgh`, `big5-2`, `core`) carry a
   provenance record for every reading; `tools/fold-han-rare.md` describes it.

3. Add the text and its expected readings to `tests/fold_cases.tsv`. If the
   text is already used as an example, `grep -rn <text> tests` shows every
   expectation to update.

4. Rebuild the tables and check everything:

   ```sh
   make tables
   make -j4 check
   ```

   Commit the table row, the test row and the regenerated files together.

Changing any table changes `fold_cache_signature()`, so applications that store
folded text know to rebuild it.

## Change a rule

Some readings follow from a list of letters or endings instead of a word: which
particles end a Chinese word, which kana may follow a verb stem, which letters
a silent Tibetan prefix stands before. Those lists are named under `rules` in
the script's file, in `data/tables/han/rules.json` for Chinese and in
`data/tables/ja/rules.json` for Japanese. Edit the list and continue with
step 3 above.

- `sets`, `pairs`, `letters` and `spellings` have no order. `sequences` are tried as written, and the
  generator refuses one that an earlier shorter one would always hide.
- A new list needs a handler that reads it. `make tables` gives it a constant in
  `src/fold_rule_names.h`, and a test fails while no handler uses that constant.
- The kind is part of the constant's name and type. A list moved to another kind
  does not compile until its handler reads it as that kind.

What stays in C is the order of steps: how syllables are divided, how sounds
meet at a boundary, how competing words are compared.

## Add or change a convention

Every alternate reading follows a named convention in
`data/tables/conventions.json`: `japanese-hepburn`, `greek-elot`,
`latin-german`. Callers choose among them by name or by language.

- `id` identifies the convention in saved settings. Never change one, and use
  the next free number for a new convention. When you remove a convention, add
  its id to `retired`.
- `script` and `reading` say which spelling column of the script's table it
  names. A reading of a script has one convention.
- `kind` is `transliteration` when the spelling follows the letters and
  `expansion` when people type it although it does not, such as miller for
  Müller.
- `languages` are the ISO 639 codes that select it.

Latin conventions can share a reading: `latin-german` and `latin-hungarian`
are both reading 1. Their letters are under `alternates` in
`data/tables/latin.json`. To give a language its own spelling of accented
letters, add an entry to both files. Two conventions that share a reading must
spell a letter alike; the generator refuses them otherwise.

A third reading of a script needs a handler that writes it, and `styles` for
the script in `src/fold_core.c`.

## Adopt a Unicode version

The generator reads Unicode properties from the single directory in
`data/ucd/`. The Unicode version of the installed Python does not matter.

1. Replace the version directory with one named after the new version, holding
   `UnicodeData.txt`, `CompositionExclusions.txt`, `SpecialCasing.txt`,
   `NormalizationTest.txt` and `ReadMe.txt` from `https://www.unicode.org/Public/<version>/ucd/`.
2. If the version adds a CJK extension, add its block to `UNIFIED_HAN_RANGES`
   in `tools/foldgen.py`. If it adds a script written without spaces, add its
   block to `UNSPACED_SCRIPT_RANGES`.
3. Run `tools/fold-han-data.py generate --allow-unassigned`. It prints how many
   Unihan entries the new version still leaves unassigned.
4. Run `make tables` and `make -j4 check`, and read the difference in test
   results before committing.

The Unihan release is pinned separately, by `UNIHAN_VERSION` and
`UNIHAN_SHA256` in `tools/fold-han-data.py`.

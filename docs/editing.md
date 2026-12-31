# Editing the language data

## Find your word

Work from the repository root. Build the command-line tool, then ask how
it reads your word. This example checks the Japanese reading of 三線.

```sh
make
tools/explain.py 三線
```

The tool shows the readings from the built library, then looks up matching
keys in the source files. The row for 三線 in [ja/words.tsv](../data/tables/ja/words.tsv)
gives `さんしん` (`sanshin`). Edit that row to correct this word. Changing
三 alone could affect many other words.

Look for your word in [tests/fold_cases.tsv](../tests/fold_cases.tsv) too.
Pick a second example that should keep its reading. After editing the
UTF-8 source under `data/tables/`, [rebuild and test both](#check-a-correction).
The library reads compiled tables, so a source edit alone won't change
the readings you see.

### Chinese

Look up the whole word in [han/words.tsv](../data/tables/han/words.tsv).
Try the simplified spelling from the primary fold. Each row gives the
word, its reading in tone-marked pinyin and an optional second reading.
Use one syllable per character. Separate fields with tabs and syllables
with spaces.

Check the nearest section heading above the row. Put ordinary words
under `# [words]`, where each word can take its second reading independently.
Under `# [taiwan]`, the second readings go together across the text.
For example, in 一骑当千 下颏, `yijidangqian` goes with `xiahai`.
A single character here supplies the regional spelling everywhere its
ordinary syllable occurs on that character, including inside longer words.
Keep only the ordinary reading on those words under `# [words]` unless
other syllables also vary. A conflicting alternate fails generation.

Use `# [places]` for place names that can overlap a title. In 宁波市长春路,
长 starts 长春 after 市. In 市长春运前, 长 ends the title 市长. Check
[han/rules.json](../data/tables/han/rules.json) if the surrounding
letters change which word wins.

For a single character, find its row in `han/`. Both profiles use
`gb2312.tsv`, `big5.tsv`, `jis.tsv` and `ksx.tsv`. If the reading comes
from [Unihan](#unicode-and-unihan-data), add a row in `han/` and
regenerate the Unihan files before running `make tables`.

The opt-in `chinese-wade-giles` convention uses the first Mandarin reading.
Edit [wade-giles.tsv](../data/tables/han/romanization/wade-giles.tsv) for
syllables whose unmarked spelling differs. Use plain lowercase letters
and separate the pinyin key and its spelling with a tab. Syllables absent
from the table keep their pinyin.

The two opt-in Cantonese conventions share [cantonese.tsv](../data/tables/han/romanization/cantonese.tsv).
Give a character, its toneless Jyutping and its customary Hong Kong spelling
in three tab-separated columns. An explicit character wins over a simplified
alias. Put exceptions such as 音樂 in the corresponding `jyutping-words.tsv`
or `hong-kong-words.tsv`, with one space-separated syllable per character.
The longest word wins. Unknown characters keep their primary form.

The opt-in `hokkien-places` list uses the same word format in
[hokkien-places.tsv](../data/tables/han/romanization/hokkien-places.tsv).
Use Taiwanese Romanization without tones or hyphens. The single-character
`hokkien_suffixes` in `han/rules.json` apply directly after a listed place.

The default `chinese-local-names` convention accepts listed places and
full personal names in [taiwan-names.tsv](../data/tables/han/romanization/taiwan-names.tsv)
and [hong-kong-names.tsv](../data/tables/han/romanization/hong-kong-names.tsv).
Use the compound format above. The Hong Kong list also covers Macau and
feeds the opt-in customary spelling. A name must fill its Han run, apart
from one following place designator. This keeps 黎明 out of 黎明之前.
Keep surname spellings in the opt-in conventions. Pinyin takes precedence.

### Japanese

Look for a word in `ja/words.tsv` or a full name in
[ja/names.tsv](../data/tables/ja/names.tsv). The columns are the spelling,
hiragana reading, optional alternate and optional role or reading parts.
Leave the third field empty if you only need the fourth.

For a name like 佐藤太郎, look up both parts. The fourth field marks 佐藤
as `family` and 太郎 as `given`. A family name of two or more kanji can stand
alone. One-kanji family names need a given name of at least two kanji.
A given name marked this way needs a family name before it.

If just one component is listed, the `given_initials`, `given_medials`,
`given_finals`, `family_initials` and `family_finals` spellings in
`ja/rules.json` give a character its sound in that position. The
corresponding alternate spellings add a second choice. A full entry
takes precedence over this composition.

Rarer names are in `ja/family-parts.tsv` and `ja/given-parts.tsv`. They
count only when a family and a given name fill a whole stretch of kanji,
or two to four kanji and a given name in kana, as in 志方あきこ. A listed
word keeps its reading beside them. In a name of four kanji or more, one
of them is enough, and the `part_` lists in `ja/rules.json` then give the
sounds of kanji that the lists above lack. To correct such a name, add it
to `ja/names.tsv` and take its row out of the parts.

[japanese_names.py](../tools/matchbench/japanese_names.py) counts these
lists over people on Wikidata, whose data is public domain (CC0). A part
needs three people who share it, and a family name of one kanji needs 20.
A reading that the kanji do not explain needs three people too.

Write the repeat mark in names, as in 佐々木. The generator also reads
佐佐木 that way. Ordinary words take no part, because two equal kanji can
belong to different words, as in 米国国会. A given name before a given name
in kana, as in 春奈るな, reads as a family name if it isn't listed as one.
If it is also a word, as in 希望のぞみ, the reading of the word stays too.
A given name of は and a letter in `final_particles` is read as particles
unless a listed family name stands before it. So 私はな gives `watashiwana`.

ウ after an o has two readings in katakana that marks a long vowel with a
bar: `showindo` and `showindou` for ショーウィンドウ, `tokyotawa` and
`toukyoutawa` for トウキョウタワー. A text with too many choices keeps the
first alone.

A full entry can show where to split the reading. The fourth field for
坂本龍一 is `坂本:さかもと|龍一:りゅういち`. A dot keeps adjacent vowels
apart, as in `女王:じょ.おう`. Check `ja/okurigana.tsv` for inflected
words, `ja/counters.tsv` for counters, `ja/kanji.tsv` for a single kanji
and `ja/variants.tsv` for older forms.

With Han alone, Chinese readings precede Japanese readings. If no
dictionary path covers the run, each remaining character must have a
Japanese row or variant. Column two of `kanji.tsv` gives the independent
reading and column five the compound reading. The fourth column marks
a noun whose reading can also stand beside a personal name. The
`p_after_n` and `b_after_n` sets in `ja/rules.json` select the sound of an
initial h after a moraic n. For an unlisted pair of kanji, `native_initials`
and `native_finals` provide an alternate compound reading when both
letters have entries. Write the second sound with any voicing it needs.
In mixed text a two-kanji surname with a
`spatial_endings` character can also be a noun before a particle in
`noun_particles`, as in 山上の歌.

### Korean

In [hangul.json](../data/tables/hangul.json), look up the surname in
`names.surnames` and the given-name syllables in `names.given`.
To keep the written spelling first and add a second spelling, use
`rules.spellings.name_variants`. This applies to a two-syllable given
name after a recognized surname. For 박근혜, 근 gives `parkgeunhye`
and then `parkkeunhye`.

`family_variants` and `family_others` give a second and a third spelling
of a surname before a listed given name, such as `eom` and `uhm` for 엄
(`um`). A third one belongs there if at least 5 percent of the people
with that surname use it and no other reading has it. The present ones
are counted over Korean people on Wikidata (CC0), for surnames with 20
people or more. A surname in `open_families` has its second spelling before
any given name, as 육 does (`yuk`, `yook`). In a text with more choices than
the limit, the third spellings and these are left out first.

For a compound, search with a slash at the join. The rule for 서울역
is listed as `서울/역` under `rules.sequences.n_compounds`, so searching
for the unbroken word can miss it. Check `neutral_compounds` for changes
to a final consonant before a vowel, `nasal_liquid` for a following ㄹ
read as ㄴ and `mr_tense` for McCune-Reischauer spellings.

### Cyrillic

If one word gets the wrong language, search [cyrillic.json](../data/tables/cyrillic.json)
for its lower-case spelling under `language_words`. The language code
tells the reader which national spelling to use.
For Ukrainian, `language_words.uk` keeps the common spelling available.
Use `uk_words` when the clue should also affect the common spelling.

Try the word alone and beside a word from another language. Then select
one national convention to override the language clues.

```sh
printf '%s\n' годинник 'годинник София' | build/fold-cli --explain
printf '%s\n' 'годинник София' | build/fold-cli --conventions cyrillic-ukrainian --explain
```

The first command gives `hodynnyk sofia` for the pair. The second uses
Ukrainian for both words and gives `hodynnyk sofyia`.

If many words share the same problem, check `rules.spellings.clues` for
letters and `rules.sequences` for endings. The reader checks the last
two letters against `rules.pairs.ending_candidates` before trying an ending.
The Ukrainian and Belarusian `_local` lists have their own matching pair gates.
These weaker endings allow a map spelling without assigning a language to neighbouring words.

An ending belongs in `uk_endings` only if other languages don't have it.
`чний` and `ання` are safe, but `ди` is as common in Russian and Bulgarian.
A word such as Калина is the same in Ukrainian and Russian. If you know that
a text is Ukrainian, select `cyrillic-ukrainian` to get `kalyna`.

The opt-in `cyrillic-western` convention spells Russian names as Western
languages know them, as in Alexey, Natalia, Vasiliev and Scriabin. Its
letters are in the `western` lists. It applies to words without clues to
another language. The older Bulgarian or the Central Asian spelling, if
selected too, takes the words that show its language, as in Търново.
A text that mixes Bulgarian, Central Asian and Russian words gets all three
only if you select `cyrillic-russian` as well.

### Other scripts

| Text | Where to look under `data/tables/` |
| --- | --- |
| Thai and Lao | `words` and `lao.words` in `thai.json`. Use `names` and `phrases` beside `words` for readings specific to those conventions. Write Lao ໝ and ໜ as ຫມ and ຫນ in keys. The generator derives prefixes from all three lists. The opt-in `thai-written` reading takes each consonant's first spelling and needs no words. |
| Arabic, Persian, Urdu and Hebrew | Word files in `abjad/` and rules in `abjad.json`. |
| Yiddish, Syriac and Thaana | The Hebrew, Syriac and Thaana tables in `abjad.json` |
| Indic and other Brahmic scripts | `brahmic.json`, including `rules.sequences.burmese_rhymes` for Burmese |
| Tibetan | For a spoken reading, look up the Wylie spelling without apostrophes in `tibetan.json` under `rules.sequences.spoken_syllables`. The `spoken_map_` and `spoken_central_` lists override whole syllables, onsets and rhymes for those conventions. |
| Kana, Greek, Armenian, Georgian and Latin | The JSON file named for the script |
| Other letter mappings | `other.json`, `classical.json` |
| Punctuation | `punctuation.json` |

Some spellings come from Unicode character names. If there is no explicit
entry, see `syllable_by_name` in [foldgen.py](../tools/foldgen.py) for
scripts such as Cherokee and Ethiopic.

### Sound keys

Edit [sound.json](../data/tables/sound.json) to group Latin spellings
for approximate search. In `rules.sequences.classes`, put longer spellings
before their prefixes and all single letters last. The first match wins.
For example, `sch=S` reads three letters as one class. A caret in `^y=Y`
restricts the rule to the start of a token. The plain `y=i` then covers
the other positions. A hyphen in `h=-` skips the letter.

Use upper-case consonants and lower-case vowel groups (`a`, `i`, `u`).
For keys with four or more consonants, `rules.letters.long` combines
additional classes. Check both a name that should match and a nearby
one that should stay distinct in [the token tests](../tests/test_tokens.c).
These rules apply to all languages. Check short names in particular.

## Check a correction

In [tests/fold_cases.tsv](../tests/fold_cases.tsv), add missing cases
or correct the expected readings. The first field is the input. The second
tests the primary fold. To check alternates, list all distinct readings
after the input, primary first, in output order. Use a literal tab between
fields. The row for 三線 includes both the Japanese and Chinese readings.

```text
三線	三线	sanxian	sanshin
```

Regeneration needs Python 3.10 or later. The full check also uses Git,
GNU Make, GCC and Clang with C++26 support, the Clang WebAssembly toolchain,
Node.js and pkg-config. Use Python with SQLite FTS5 support for the search tests.

```sh
make tables
make
tools/explain.py 三線
make -j4 check
```

Substitute your word and check your second example too. Compare the
readings with what you expect before accepting changes to existing cases.
The suite regenerates both data profiles and compares them with the files
in `src/`. Commit the source, tests and changed generated files together.
Leave `src/fold_tables_*.inc` and `src/fold_rule_names.h` to the generator.

## When the reading depends on nearby letters

A key found by `tools/explain.py` can belong to another reading. A rule
can also depend on a letter outside that key. Look under `rules` in the
script's JSON file. For Chinese and Japanese the lists are at the top
level of `han/rules.json` and `ja/rules.json`.

- `sets` list letters. `pairs` map a first letter to possible followers.
- `letters` replace one letter with another. `spellings` map a letter to text.
- Ordinary `sequences` are tried in order. Put longer strings before their
  prefixes. Korean compounds, Lao vowels, Tibetan spoken forms, Burmese
  rhymes and sound classes have [their own ordering](../data/FORMAT.md#rule-lists-rdir-rule).

The C reader decides when to use a list. To find the reader, look up the
list in [fold_rule_names.h](../src/fold_rule_names.h) and search the C
files for its generated name. Adding a list or changing its kind needs a
matching reader. The [rule tests](../tests/test_fold_rules.py) check that
the name appears in the C sources.

The files `abjad/arabic.tsv`, `abjad/persian.tsv`, `abjad/urdu.tsv`,
`abjad/hebrew.tsv` and `abjad/syriac.tsv` are sorted by the native word
in Unicode order. Write two lowercase Latin readings after the word,
separated by tabs. Repeat a single reading. Put shared spellings in
one file only. Add a fourth field `exact` when original letters
distinguish a word from another with the same primary fold.

Arabic, Persian and Urdu often share a spelling and read it differently.
Put the Arabic reading in the ordinary row, with a common Persian or Urdu
one second. Then add a row in `persian.tsv` or `urdu.tsv` with the flag
`regional`, the Urdu reading first and the Persian one second. It applies
when the text contains a letter marked as Persian or Urdu. The catalogue
convention checks only the word itself. For example, the formal reading of
`محمود` changes from `mahmud` to `mehmood` beside `کریمی`. The common reading
stays `mahmoud` and the catalogue reading stays `mahmud`.
Without an ordinary row, Arabic text keeps the reading of its shapes.

Write words without vowel marks. A superscript alef, or fathatan beside
a final alef when the first reading ends in n, still finds the entry.
Any other mark spells out the word instead.

For Arabic names commonly written with or without the article in Latin
letters, enter the full native name, the two stem readings and the flag
`article`. The generator adds al to the first spelling and leaves the
second alone. For example, `المنيل` with `manial` twice yields `almanial`
and `manial`.

In `abjad.json`, an unpointed word can match a shape in a language’s
`*_patterns` list after word lookup. In `["CاCC", "1a3i4", "1a3e4"]`,
each C matches a consonant and the digits copy letters by position,
counting from one. Put the more specific shape first. The optional last
spelling is for the common Arabic-script reading or the Hebrew variant.
For Hebrew homographs put the second vocalization in the last column
of the word row. Repeat the first spelling for an unambiguous word.
The generator then adds the other usual spelling of het, h or ch, and
of a soft kaf, ch or kh. A row with two different readings stays as written.
For a word ending in ة, the generator keeps both the original ending and
its folded form ه. An ordinary row for مكتبة therefore also covers مكتبه.
To give the two spellings different readings, mark the row ending in ة
`exact` and add a separate row ending in ه, as for مدرسة and مدرسه.
Use `shared_patterns` for a fallback shared by Arabic, Persian and Urdu.
The article ال is set aside when the rest of the word has a shape, so
الناجح follows the shape of ناجح. Shapes do not combine with other
prefixes: a word needs its own row before و or ب can stand in front.
A four-letter word ending in ين or ون, such as رزين, and a five-letter
one shaped like فاصله are not split into a stem and a suffix.

Affixes in `abjad.json` use `letters=reading` or `letters=reading/common`.
Use `!` after the equals sign for an Arabic clitic that cannot attach
in a text with Persian or Urdu letters. For example `ف=!fa` can match
فكتاب but cannot split فریماه. Apart from the article, a prefix of two
letters needs a stem of at least three, so ناشر is not split after نا.
In Hebrew, `ב=be/ba` covers the prefix with and without the article.
A five-letter word such as לשמור keeps its own shape when the stem after
ל or מ would be a participle read with u.
A final tilde in an Arabic prefix copies a sun consonant and otherwise
writes l. After a suffix it asks for the first reading of the stem. A whole word wins over a prefix or suffix and the remaining
stem must have its own entry. Longer affixes are tried first. Use
`short_prefix` and `short_suffix` for single letters allowed on a
three-letter stem. The Persian ezafe needs a written link, such as
the kasra in کتابِ or the joined yeh in خانه‌ی.

Syriac word entries supply the optional unpointed reading. A vowel
point on waw or yudh in `syriac_carriers` uses the letter as the
vowel carrier. The shared dot takes its sound from `syriac_dotted`.

Thaana vowel marks and consonants can have two spellings. Give the
Malé spelling first and the single-vowel spelling second.
A single string supplies both.

The opt-in Arabic and Hebrew catalogue readings simplify a formal
reading when the source contains the matching letter in `catalogue`.
For example ش lets the reader fold sh to s as in a Latin š without
its accent. The Arabic catalogue puts a space after the article al.
Use `catalogue_he` for the Persian final eh to a change.

The opt-in `arabic-long-vowels` convention respells the formal reading. A
written و that reads as u gives `ou` and a ي that reads as i gives `ee`, as in
عروس (`arous`) and نبيل (`nabeel`). The diphthong ay gives `ei`, as in سيف
(`seif`). Each sound is matched to its letter, so the first i of إبراهيم
(`ibraheem`) stays short. Two vowels in a row are one sound unless an ain or
a hamza divides them, as in سعيد (`saeed`). A final i stays, and so do short
vowels. It needs no list of its own.

Under `rules.sequences.indic_words` in `brahmic.json`, write a complete
word, an equals sign and its everyday spelling. Separate native spellings
that share a reading with spaces, as in `প্ৰদীপ প্রদীপ=pradeep`. The
common convention offers this spelling alongside its regular reading.
For compounds add a suffix to `name_endings` and its last letter to
`name_final`. A suffix that is also a word in `indic_words` keeps that
spelling, as in గావ్ (`gaon`). For a contextual spelling add the triggering
letter to `name_clues`. The two parts of a compound lose their schwas
independently. `name_vowel` gives a vowel sign its spelling in names, and
`name_glide` lists the letters for y that are silent between i and a.

In `khmer_words` and `burmese_words`, give the everyday spelling of a word or a name part.
The longest match inside a run wins. An attached vowel or a subscript
belongs to its base. Unknown parts use Khmer series and coda rules or
Burmese onsets and rhymes. A Burmese consonant before a killer or a
stacking sign closes the syllable to its left.

For the South Asian scripts in `indic-scholarly`, list one independent vowel per Unicode block in
`scholarly_scripts` in `brahmic.json`. Add exceptions to ordinary letters
under `spellings.scholarly`. Catalogue keys keep conjunct letters, as in
ज्ञान (`jnana`), and omit length and accent marks. For northern letters in
`catalogue_short`, both final schwa spellings are available. The default selection includes catalogue spellings. Choose
`--conventions indic-scholarly` to test that reading alone. The
opt-in `indic-long` convention writes an internal long a as `aa`, as in
காதல் (`kaadhal`). A final long a stays single, as in மாலா (`maala`). Listed
Tamil parts keep their spelling, as in குமார் (`kumar`).

Tamil letters leave voicing open, so each convention takes a different
customary set. `indic-spoken` voices single stops (`spoken_medial`),
`indic-written` is the map style with initial ch and dental d
(`written_medial`), and `indic-common` has th and long vowels
(`common_medial`). Doubled stops and nasals before a stop are in `clusters`,
with `tamil_common_cluster` for the common spelling. The optional name
spelling uses `tamil_name_cluster`, reads a closing ய as i and drops the
i written after an initial ப before ர. In `tamil_parts`, give stems and
endings such as `குமார்=kumar`. They match from the start of a word and
once at its end, where a doubled stop at the join is written once
(முத்துக்குமார், `muthukumar`). Put a word that must stand alone, such as a
borrowed title word, in `indic_words`. For Khmer, `khmer_letter` accompanies
doubled long vowels. The Khmer `indic-written` reading follows
official maps, as in phumkaohthum. It takes the word boundaries
from `khmer_words` and the vowels from the `khmer_map` spelling lists. Add a
word to `khmer_map_words` only when those rules miss its map spelling. For Burmese, edit `burmese_letter` and the paired
vowel signs in `burmese_vowel`. Use `burmese_local_sign` for a vowel spelling
confined to the customary reading, such as `ar` for an open long a.
A longer rhyme takes precedence.

### Try a Greek rule

In a clean copy, compare ευχή and ευγενής. The pair ευ reads `ef` before
χ and `ev` before γ. In [greek.json](../data/tables/greek.json), the
`u_diphthongs` entry gives both choices. Find the letters that select
the voiceless form and the code that checks them.

```sh
make
printf '%s\n' ευχή ευγενής | build/fold-cli --explain
grep -n 'voiceless' data/tables/greek.json
grep -n 'FOLD_SET_GREEK_VOICELESS' src/*.c
```

Remove χ from `rules.sets.voiceless`, then rebuild.

```sh
make tables
make
printf '%s\n' ευχή ευγενής | build/fold-cli --explain
```

The alternate readings of ευχή should change from `efchi` and `efhi` to
`evchi` and `evhi`. The primary fold `eyche` and the readings of ευγενής
should stay the same. Restore χ between φ and ψ, run `make tables` and
`make` again, and check the original readings against these test rows.

```text
ευχή	eyche	efchi	efhi
ευγενής	eygenes	evgenis	evyenis
```

## Add or change a convention

[conventions.json](../data/tables/conventions.json) names the spellings
callers can select. If another language uses the same spelling, add its
code to `languages`. For a new convention, choose an unused ID from 0 to
255. Keep existing IDs stable and put removed IDs in `retired` so saved
settings keep their meaning.

- Set `default` to a boolean on every row. A default convention needs at
  least one language. A convention introduced in a
  patch version uses `false`. Test each alone and with the defaults
  using `--conventions default,NAME`. Use `--conventions all` to include
  every opt-in spelling.
- `name` is the selection key. `languages` lists lower-case ISO 639 codes.
  Each code selects the convention too, and [the matcher](matching.md) reads a name by all that its language
  selects. The included links did not learn from `arabic-long-vowels` and
  `cyrillic-western`, so those two list no language and have to be named.
  Describe the spelling in `summary`.
- `script` and `reading` select a spelling the C reader can produce. See
  `SCRIPT_READINGS` in `tools/foldgen.py` for the accepted pairs.
- Use `transliteration` for a conventional spelling and `expansion` for an
  extra search spelling, such as `miller` for Müller.

For a Latin keyboard convention (readings 3 through 6), use `rules.spellings`
for shapes and `rules.letters` for tone keys in the Latin table. Tone keys follow a Vietnamese word or a marked pinyin
syllable. Test these opt-in readings with native text and an ASCII query.

For a Latin letter expansion, add a matching key under `alternates` in
[latin.json](../data/tables/latin.json) and map lower-case letters to
spellings. Latin conventions can share a reading. Cyrillic uses reading 3
for its national conventions. Cyrillic reading 7 serves older
Bulgarian, Central Asian and Western spellings. When the first two are
selected by name, a letter that only one of `bg_legacy` and `central` spells picks the map of
its word. The `ky_words` list, gated by
`ky_initials`, activates a Central Asian spelling without voting for Kazakh. A new spelling rule needs
a reader that implements it.

Rebuild and test as above. Run `build/fold-cli --list-conventions` and
try the convention by name and by language. Both commands below should
give `mueller` alongside `muller`.

```sh
printf '%s\n' Müller | build/fold-cli --conventions latin-german --explain
printf '%s\n' Müller | build/fold-cli --conventions de --explain
```

## Unicode and Unihan data

The generator derives NFC quick checks and combining classes from
Unicode data. The same lookup holds unspaced and cluster flags. It packs
identical groups of 128 code points into shared pages in both profiles.
Regenerate both with `make tables`.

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

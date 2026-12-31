# Links File, Version 3 (MZFK)

A links file holds what `fold_match_prepare()` needs to compare names
between languages. Each language says how it spells 30 private classes
with nothing, one letter or two letters of a reading. Any two languages
meet through those classes, so the file has no tables for pairs of
languages. `fold_links_from_memory()` returns a view of the caller's buffer.

## The files

[links](links) holds two, with 23 languages each and
[a general row](#languages-that-a-file-lacks) for the rest. `make install` copies them
to `share/libfold`, and [Matching names](../docs/matching.md) shows how to use
them.

| File | Bytes | SHA-256 |
| --- | ---: | --- |
| `links.full` | 764,744 | `54902514748ba054965eb3ab39e7632ea359d128a7c6999e3d2d6dd0e6db5084` |
| `links.small` | 127,298 | `57956841d8c6341fa828a4ae77618410b94cabd583e78cde98e76c0e875bb838` |

`links.small` drops most of what sets a language apart from the others. Names
prepared with one file can't be compared with names prepared with the other.

**Source:** 16,814 people and places from Wikidata, as spelled in the
languages above. [The list](../tools/matchbench/training/2026-12-links.items)
names the items they were taken from, and
[learn_files.py](../tools/matchbench/learn_files.py) makes the files from them
with `--general`. It gives these bytes with the readings of commit 32ead0d: build
`fold-cli` there and name it with `--fold-cli`.
Later repairs of readings change 15 of the 260,712 different spellings that
the items on the list have in the 23 languages.

**Terms:** Wikidata puts its labels under
[CC0](https://creativecommons.org/publicdomain/zero/1.0/). libfold's own work
on the files is under the [Unlicense](../UNLICENSE), like the code, so they can
be used for anything without attribution. A file holds costs that sum up all
those names. It has no name in it and no reading of a character. The names
were read with the tables of the default build, and the cutoffs, four numbers
in each file, were also fitted on names from
[archives with terms of their own](../tools/matchbench/sources.json).

**Test:** both files were scored once on 11,394 names from Wikidata that nobody
had read, under [rules written before](../tools/matchbench/blind/2026-12-links-gate.md).
That was before the general row was added. It moves some costs of the 23 languages by
one or two in the last place. After rounding none of the 25.6 million costs
between two of the languages differs in either file, so their scores are the ones that were tested.
The items on the list of the test have 131,408 different spellings in the 23 languages. 9 of them have been read
differently since, 6 Japanese ones and 3 Korean.

## Where the numbers come from

`tools/learn_links.c` learns them from names that are spelled in several
languages, in six rounds. Each round weighs every way to line up two
spellings of one item by how likely it is, and counts which letters met
in which class. A pair that hardly lines up at all is taken for a
translation and left out. The first round starts from a guess: one class
for each of 30 common sounds. Later rounds move away from it, so a class
has no name afterwards.

`SHRINK` pulls every language toward the table of all languages together,
as if it had been seen that many times more. `DIFFERENCE` drops what is
left of a language's own when it is smaller than that. 300 and 0 give
`links.full`, 300 and 0.01 `links.small`.

Its folder holds `strings.READER`, with an item, a field that nobody reads,
a language and the readings between bars on each line, and `vocab.READER`,
with a language, a spelling, the sound it is first taken for and how often
it occurs. It writes the weights there as `fit.PROFILE`, and the whole
costs that they give. `tools/make_links.c` packs the weights and stops
unless the library reads back every cost.

A language with few names, up to 256 or so, needs help in `vocab.READER`: every spelling that any
language has, with 0 for the ones that its own names don't show. It then starts from the table of
all languages. A language with no names at all, listed in the same way, stays there. The one called `und` is
[the row for languages that the file lacks](#languages-that-a-file-lacks).

`tools/matchbench/learn_files.py` runs both on names from Wikidata. The
same spellings give the same files with any number of threads. Another
C library may round a logarithm otherwise and change a last digit.

`make match-reference REFERENCE=<folder>` checks the code instead. It builds two
files from the learned weights of another implementation and compares every
cost and score with the ones stored beside them. The stored scores know no
charge for several readings, so the check adds it back.

## Costs

A penalty is a cost in sixteenths of a natural-log unit, with 15 more
bits for the fraction. A lower penalty means a likelier spelling. The
weight of the class itself is split evenly between the two sides.

To link two spellings, add their penalties in each class and take the
least sum. Round it to whole sixteenths, halves up, and cap it at 332.
All of this is integer arithmetic, so every machine gets the same score.

Each spelling also has a background cost: what it costs to write it by
itself, without the other name. A letter that the language never showed
costs 221 there and cannot be linked.

A file can charge for several readings, because a name with many of them
has as many chances to look like a stranger. Its charge times the binary
logarithm of the number of readings, in whole 256ths, comes off the score
for each of the two names. The result is rounded to whole 32nds of a
natural-log unit.

## Languages that a file lacks

A file can hold a language called `und`, which stands for no language in
particular. It has every spelling of the file and the table that all
languages share. For a language that the file lacks,
`fold_match_prepare_text()` takes `und` and still reads the name by the
conventions of that language. Without `und` in the file it refuses the name.

Both files here have it. `learn_files.py --general` adds it, which makes
`links.full` 7 percent larger and `links.small` 4.

How much it finds depends on the language. The trial withheld groups of languages from the links, or took languages that they never
learned, and gave 64 names of each back. This is the share found at 1 wrong in 10,000 random pairs, in percent, with the
other name in a language of the file:

| Languages | People: `und` | 64 names | All names | Places: `und` | 64 names | All names |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Japanese, Korean, Chinese | 71 | 86 | 88 | 59 | 81 | 83 |
| Bengali, Hindi, Tamil, Telugu | 88 | 89 | 89 | 86 | 88 | 88 |
| Greek | 90 | 91 | 92 | 85 | 89 | 91 |
| Thai | 83 | 83 | 83 | 78 | 83 | 85 |
| Ukrainian | 93 | 93 | 94 | 89 | 90 | 92 |
| Vietnamese | 82 | 83 | 84 | 84 | 84 | 86 |
| 13 others in Latin or Cyrillic letters, such as Swedish and Serbian | 89 | 89 | 89 | 85 | 86 | 88 |

With 64 names, Greek, Thai, Ukrainian and Vietnamese are shown to come within 5 points of all names in every test. For the other
three groups the average is within 5 points too, but the range reaches further where neither name is in a language that the links learned well: up to
7 points behind. Single languages can be further behind than their group. Every name comes from Wikidata, so other names and other languages can
need more. [The trial](../tools/matchbench/trials/2026-12-new-languages.md) has the rest.

## Layout

All numbers are little-endian. The sections follow the header without
padding, in this order. The counts give their offsets.

| Section | Record | Count |
| --- | --- | --- |
| magic `MZFK`, version, digest | 3 * 4 bytes | 1 |
| languages, spellings, rows, own penalties | 4 * u32 | 1 |
| number of classes, plus 256 * fraction bits | u32 | 1 |
| kinds of name | u32 | 1 |
| charge for each doubling of the readings of a name, in 32nds of a natural-log unit | u32 | 1 |
| language: code padded with zeros, first row, first own penalty | 3 * 4 bytes | languages |
| code of each spelling, ascending | u16 | spellings |
| spellings each language has, lowest bit first | whole bytes | languages |
| shift of each class in each language | u32 | languages * 30 |
| shared penalties | u24 | spellings * 30 |
| classes with a penalty of their own | u32 | rows |
| first own penalty, counted from the language's first | u16 | rows |
| background cost in sixteenths | u8 | rows |
| own penalties | u24 | own penalties |
| cutoffs: name padded with zeros, score for review, score for a match | 8 bytes, 2 * i32 | kinds |

The code of a spelling is `37 * first + second`, with 1 to 26 for a to z,
27 to 36 for 0 to 9 and 0 for no letter. The first spelling is the empty
one, and every language has it. A language has one row for each of its
spellings, in the same order.

The penalty of a row in a class is its own where the row has one.
Otherwise it is the shared penalty of the spelling plus the shift of the
class in that language. Penalties count as at most `333 << 15`.

The cutoffs count in 32nds of a natural-log unit, as scores do. A score
has to exceed them. In the names they are fitted on, at most 1 in 10,000
random pairs pass the one for review and 1 in 1,000 look-alikes the one
for a match. [The page on the fit](../tools/matchbench/trials/2026-12-gate-cutoffs.md)
has the numbers.

On fresh names the test found 54 to 62 of a million random pairs above
review. Of 1,000 look-alikes about 1.6 of places passed the cutoff for a
match, but about 3 of people. So the one for people was raised to what those
names ask for: 692 in `links.full` and 700 in `links.small`. Nothing has
tested these two. Other names can pass more often, so no cutoff is a promise.

## Checks

The digest is the CRC-32 of everything after it. The loader recomputes
it and refuses a file of another version, of the wrong size or with any
changed byte. It also checks the order of the codes and that the counts
agree, so an accepted file stays in bounds whoever made it. A file whose
cutoff for review is above the one for a match is refused too.

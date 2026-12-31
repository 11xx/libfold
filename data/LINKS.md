# Links File, Version 3 (MZFK)

A links file holds what `fold_match_prepare()` needs to compare names
between languages. Each language says how it spells 30 private classes
with nothing, one letter or two letters of a reading. Any two languages
meet through those classes, so the file has no tables for pairs of
languages. `fold_links_from_memory()` returns a view of the caller's buffer.

libfold does not include a links file. `make match-reference REFERENCE=<folder>`
makes two, `links.full` and `links.small`, from a folder of learned weights
and compares every cost and score with the ones stored beside them. Its
files charge 22 for each doubling. The stored scores know no charge, so
the check adds it back.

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

`tools/matchbench/learn_files.py` runs both on names from Wikidata. The
same spellings give the same files with any number of threads. Another
C library may round a logarithm otherwise and change a last digit.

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
for a match. On names left out of the fit, up to 1.3 in 10,000 and 1.8 in
1,000 passed. [The page on the fit](../tools/matchbench/trials/2026-12-cutoffs.md)
has the numbers. Other names can pass more often, so neither is a promise.

## Checks

The digest is the CRC-32 of everything after it. The loader recomputes
it and refuses a file of another version, of the wrong size or with any
changed byte. It also checks the order of the codes and that the counts
agree, so an accepted file stays in bounds whoever made it. A file whose
cutoff for review is above the one for a match is refused too.

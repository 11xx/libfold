# Sealed sample, from Wikidata

Written before the sample was scored. The scores are in the file beside this one with the ending `.json`,
which `run.py --blind` refuses to write twice.

## What it holds

Names, words and titles that `wikidata.py --draw` picked by a hash of the item number, from the 1,022,272 items with a
page in 10 or more of 36 Wikipedias on December 1, 2026. The list beside this page has the ending `.items` and names each
item and its revision. The draw stops at a fixed number of each kind:

| Kind | Drawn | What counts |
| --- | ---: | --- |
| `person` | 2,000 | Humans |
| `place` | 2,000 | Settlements and municipalities, with the English rule that places from the archives pass |
| `title` | 1,000 | Films, books, musical works, video games and television programs |
| `word` | 1,000 | Classes of things whose English label is one lower-case word |
| `Japanese person` | 800 | People with a name in kana, beside what someone would type for it. Some are among the 2,000 too |

6,685 of these have spellings in two languages or more after the clean-up. The rules below leave 1,817 people, 1,798 places, 913
titles, 895 words and 699 Japanese people for the score. All 630 pairs of the 36 languages have true pairs of people, places, titles and
words, 23,650 to 25,200 of each kind.

None of these names was scored, listed or sorted by score while the readings, links, costs or cutoffs were made, and none was
read before this page was written. 2,290 items were left out of the draw because people have worked with them on libfold's
readings and links. Items that share a whole spelling with the archives of `sources.json` are left out of the score, and so
are people whose family name is there, because the links are learned from those archives.

Only half of all items by hash were open to this draw. The other half is untouched and can give a later sealed sample.

## What gets scored

Every method in `run.py`, once, on the five kinds above. Links are learned from all five development folds, which hold nothing
from Wikidata. The share found is read at 100 wrong in 1,000,000 random pairs. Each method also keeps the cutoff that the
development test gave it for that kind, where it has one, and the wrong pairs above it are counted against the 100 allowed.

`libfold-flat-charge` is a method that the sample outside Wikidata did not have. It takes one bit off for each doubling of the reading
pairs and learns no charge.

This sample tests the readings and how several readings are weighed. It says nothing about the links files of the library's own
matcher, which are not scored here.

## What each result will change

| Result | What follows |
| --- | --- |
| `libfold-links` loses to `anyascii-links` on people or places, with the whole 95% range below zero | The claim that charging readings repairs the deficits is withdrawn, and the README says on which source it fails |
| One language loses on people or places with its whole range below zero | That language goes on a list of weak ones in the README, with no claim that its deficit is repaired |
| `libfold-links` does not beat `libfold-uncharged` on places | The README says that the gain from charging is seen outside Wikidata only |
| `libfold-flat-charge` is at most half a point behind `libfold-links` on people and on places | The README recommends the flat charge, because it needs no training |
| Thai does not beat `icu-links` on places | The README says that the lead of `thai-written` is seen outside Wikidata only |
| `sudachi-links` leads `libfold-links` on `Japanese person` by 10 points or more | Readings of Japanese names stay the first deficit to repair in the README. By less, that statement goes |
| `libfold-links` is behind `anyascii-links` on words or titles, with the whole range below zero | The README limits every lead to names |
| More than 200 wrong pairs above a cutoff fixed beforehand, where 100 are allowed | The README says that a cutoff has to be fitted on names like the ones it will serve |
| Any other result | Nothing. It is reported as it is |

Some 35 languages are compared on people and again on places, so one or two can fall outside their range by chance. The rule for one
language still holds.

Most languages translate titles and ordinary words, so a low share there is expected of every method and changes nothing.

No reading, link, cost or cutoff will be changed to improve a score on this sample. After it is scored it can serve for
development, never again as a blind test.

## What it showed

Added after the sample was scored. Everything above this heading is as it was committed before, except that the first paragraph
said 34 Wikipedias where the draw counts 36.

Share found at 100 wrong in 1,000,000 random pairs, in percent, and the gain of `libfold-links` in points with its 95% range:

| | People | Places | Words | Titles | Japanese people |
| --- | ---: | ---: | ---: | ---: | ---: |
| `ten-line-rule` | 44.6 | 39.2 | 23.4 | 15.2 | 0.6 |
| `libfold-letters` | 64.0 | 58.7 | 32.2 | 16.6 | 67.7 |
| `anyascii-links` | 85.0 | 81.2 | 40.4 | 28.9 | 8.7 |
| `icu-links` | 84.3 | 81.1 | 40.0 | 28.7 | 7.4 |
| `uroman-links` | 85.4 | 82.4 | 40.2 | 28.7 | 6.7 |
| `sudachi-links` | 85.4 | 81.8 | 40.3 | 28.9 | 83.3 |
| `libfold-uncharged` | 85.3 | 83.0 | 39.9 | 29.2 | 69.2 |
| `libfold-flat-charge` | 85.6 | 83.0 | 40.5 | 28.9 | 69.7 |
| `libfold-links` | 85.5 | 83.3 | 40.6 | 29.1 | 69.0 |
| Gain over `anyascii-links` | 0.6 (0.3 to 0.9) | 2.1 (1.5 to 2.7) | 0.2 (-0.1 to 0.4) | 0.2 (-0.1 to 0.5) | 60.2 (56.5 to 64.2) |
| Gain over `uroman-links` | 0.2 (-0.2 to 0.5) | 0.9 (0.4 to 1.4) | 0.3 (0.1 to 0.5) | 0.4 (0.1 to 0.7) | 62.2 (58.7 to 66.4) |

What follows from the table of rules, line by line:

- **People and places:** libfold leads AnyAscii on both, beyond chance. On people it ties with uroman.
- **Single languages:** no language falls behind AnyAscii on places. On people Swedish does, 84.9 to 86.0 percent, a gain of
  -1.1 points (-2.0 to -0.4). It goes on the list in the README.
- **Charging readings:** `libfold-links` does not beat `libfold-uncharged` on places: 0.26 points (-0.04 to 0.57).
  The README says so. On people the same gain is 0.3 (0.1 to 0.5).
- **The flat charge:** 0.1 points ahead of `libfold-links` on people and 0.3 behind on places, so the README recommends it.
- **Thai:** 80.0 percent of places against 77.0 for ICU, but the range of the lead goes from -0.9 to 7.1. The README says that the
  lead on places is seen outside Wikidata only.
- **Japanese people:** Sudachi leads by 14.3 points (10.6 to 18.5). Readings of Japanese names stay the first deficit to repair.
- **Words and titles:** libfold is behind on neither, and no lead is shown.
- **Cutoffs fixed beforehand:** between 0 and 125 wrong where 99 or 100 were allowed, so none is over 200. `libfold-links` let 118 pass
  on people, 94 on places, 69 on words and 92 on Japanese people.

### A look at Swedish

This was tried after the scores were known, on the same names, so it explains and proves nothing. AnyAscii finds 21 Swedish pairs of
people that libfold misses, and libfold finds 5 that AnyAscii misses, out of 1,400. In all 21 the Swedish spelling has one reading,
its plain letters, which is what AnyAscii gives too. So there is no Swedish reading to repair. The links have learned Swedish from
3,411 places and 58 words and from no name of a person, which may be the cause.

### Checked a second time

Added in review. The sample was fetched again from its revisions, gave the same hash and was scored again on another machine.
Every number of eight methods came out the same. Those of `icu-links` depend on the ICU of the system and moved a little.

**The ranges above are too narrow.** They keep each cutoff as it came out, although about 100 random pairs decide it. These
come from 5 million random pairs. In each of 1,000 draws every group of items is drawn again, at both ends of a random pair
too, and the cutoff is set again:

| Points gained by `libfold-links` | People | Places |
| --- | ---: | ---: |
| Over `anyascii-links` | 0.7 (0.2 to 1.4) | 1.8 (0.8 to 2.8) |
| Over `uroman-links` | 0.0 (-0.5 to 0.7) | 0.6 (-0.3 to 1.6) |
| Over the same readings without a charge | -0.2 (-0.5 to 0.1) | -0.1 (-0.6 to 0.4) |

- **AnyAscii:** the lead holds on people and on places.
- **uroman:** a tie on both.
- **Charging readings:** no gain is shown here. `libfold-uncharged` in the table above also reads other conventions, so it does not
  show what the charge does.
- **Swedish:** allowing for 36 languages, a gap like this one can be chance. The 3,411 places and 58 words were on offer. The links
  learned from 1,785 of the places and 50 of the words.
- **Family names:** the rule that leaves out a person whose family name is in the archives looks at the last word of the English
  name. The Japanese people here have no English name beside them, so theirs can be in the archives. Their share found may be
  too high for every method that learns.

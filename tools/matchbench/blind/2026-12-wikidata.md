# Sealed sample, from Wikidata

Written before the sample was scored. The scores are in the file beside this one with the ending `.json`,
which `run.py --blind` refuses to write twice.

## What it holds

Names, words and titles that `wikidata.py --draw` picked by a hash of the item number, from the 1,022,272 items with a
page in 10 or more of 34 Wikipedias on December 1, 2026. The list beside this page has the ending `.items` and names each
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

# The match test

How often does a reading of Шостакович meet a reading of 쇼스타코비치, and how often does it meet a stranger's?
This test scores libfold beside other systems on names, words and titles spelled in 36 languages. Nothing here ships with
the library.

```sh
make
python3 -m venv venv && venv/bin/pip install -r tools/matchbench/requirements.txt
make match-test PYTHON=venv/bin/python
```

PyICU also needs the ICU headers. The first run downloads about 430 MB of pinned archives into `build/matchbench`.
Everything after that is offline. A run takes some minutes, most of them spent by uroman.

## What is compared

A **reading system** turns a spelling into Latin letters, sometimes in several ways. A **comparison** says how alike two
readings are. Scoring them apart shows where a miss comes from.

| Reading systems | Comparisons |
| --- | --- |
| libfold with every default convention | `links`, learned from true pairs |
| libfold with the conventions of the language | `letters`, the number of letters to change |
| AnyAscii | `rule`, ten lines that merge similar letters and drop vowels |
| ICU `Any-Latin; Latin-ASCII` | `keys`, the 0.3.0 sound keys |
| uroman, told the language | |
| Sudachi for Japanese, AnyAscii for the rest | |

`links` has the design of the library's [matcher](../../docs/matching.md): spelling groups of 0 to 2 letters, one table for
each language onto 30 private classes, whole sixteenths, and words paired in any order. It is written separately and learns
its tables here, so its scores can't be compared digit by digit with the library's. Each reading system learns its own
tables from the same true pairs.

## Where the names come from

[sources.json](sources.json) pins eight public archives by SHA-512 and gives the terms of each. They have conditions, so they
serve for tests only. The repository carries neither their lists nor any table learned from them.

- **People:** craters on the Moon, Mars and Mercury, and the people they are named after. Japanese people with their romaji.
- **Places:** cities, districts and the example cities of time zones.
- **Words:** chemical elements, and Chinese and Japanese words beside what someone would type for them.
- **Titles:** Chinese entries whose meaning mentions a book, film or song, which is a loose test, and the books of the Bible.

[wikidata.py](wikidata.py) draws samples of the same kinds from Wikidata, whose labels are CC0. They serve for sealed tests
only, and nothing here learns from them.

Pairs with the same spelling on both sides are left out, since any method finds those. Names that a language translates
rather than writes by sound are partly filtered out by the English side. The rest stay in and lower every method alike.

## How a name is kept out of its own test

- **Split by item.** All spellings of one item go to the same part, together with every item that shares a spelling with it.
- **Five folds.** Links learned on four folds are scored on the fifth.
- **Junk replacement.** `run.py --leak-check` replaces every spelling of the tested fold with junk and learns again. The tables
  must not change. Junk in another fold must change them.
- **A sealed fifth.** `run.py --blind NAME` scores it once. It needs a page in [blind](blind) that says beforehand what each result
  will change, and it refuses to run again after that.

- **A sealed sample from Wikidata.** Its list beside the page names each item and its revision, and holds a hash of the
  spellings. `run.py --blind` fetches them, and leaves out every item that shares a whole spelling with the archives and
  every person whose English name ends in the same word as one there. A person without an English name and a Japanese name beside
  its typed spelling go through the first rule only, so their family names can be in the archives. Wikidata answers a few requests a minute, so the first fetch takes more than an hour.
  Half of all items by hash stay out of the draw, so a later sealed sample can come from there.

## Reading the numbers

**Found** is the share of true pairs above the score that 1 in 10,000 random pairs exceed. Each pair of languages counts alike.
[development.json](development.json) also has these for each method and language.

- `beats_close`: how often the true spelling outscores a wrong one that looks alike, such as Austria and Australia. The wrong
  one is the item with the most similar English spelling, so no reading system picks it.
- `close_accepted`: how many of those wrong ones pass the cutoff.
- `carried_wrong`: random pairs that pass a cutoff set on the other four folds, where `carried_allowed` were expected.
- `gain_over_anyascii`: points gained, with a 95% range from drawing whole items again, at both ends of a random pair too. About
  500 random pairs decide a cutoff, so each draw sets every cutoff again.
- `trailing`: languages where that whole range is below zero.

**`development.json` and `alternatives.json` have older ranges, which are too narrow.** They come from a million random pairs and keep
each cutoff as it came out. So do the `.json` files of the sealed samples. The ranges in the tables here and at the end
of the pages set the cutoff again and are about twice as wide.

## Results in development

Share of true pairs found, in percent, at 1 wrong in 10,000. libfold is the version with `thai-written`.

| Method | People | Places | Elements | Chinese words | Japanese words | Japanese people |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Ten-line rule | 28.6 | 36.3 | 23.8 | 19.6 | 1.2 | 0.3 |
| libfold 0.3.0 keys | 12.2 | 17.0 | 3.8 | 99.9 | 91.2 | 73.9 |
| AnyAscii, letters | 41.0 | 45.4 | 37.1 | 98.3 | 3.2 | 1.8 |
| libfold, letters | 51.1 | 51.8 | 44.2 | 99.8 | 91.6 | 78.6 |
| AnyAscii, links | 81.1 | 82.3 | 80.7 | 96.0 | 6.4 | 9.6 |
| ICU, links | 78.2 | 82.6 | 81.0 | 95.5 | 5.8 | 7.8 |
| uroman, links | 81.8 | 82.8 | 83.1 | 92.5 | 5.9 | 7.3 |
| Sudachi and AnyAscii, links | 81.2 | 82.9 | 80.9 | 96.6 | 89.0 | 84.3 |
| libfold, every convention, links | 82.4 | 83.0 | 83.3 | 95.9 | 82.4 | 80.0 |
| libfold, own conventions, each reading charged, links | 81.9 | 83.6 | 82.9 | 97.4 | 80.6 | 80.1 |
| libfold, own conventions, one bit for each doubling of the reading pairs, links | 82.5 | 83.7 | 82.6 | 96.3 | 81.5 | 80.0 |

- **The comparison does most of the work across languages.** Going from letters to links adds 30 to 40 points for either reading
  system. Going from AnyAscii to libfold under links adds about 1.
- **Within one language it is the other way round.** For Chinese and Japanese words typed in Latin letters, libfold's readings
  find more with plain letters or whole keys than with links. An exact match has to count before any learned link does.
- **Sudachi's dictionary is ahead on Japanese.** It finds 84.3 percent of the names of people and libfold 80.0, and 89.0 to 81.5
  percent of the words.

## Results on sealed samples

Each sample has a page that was committed before it was scored, with the outcome below the plan:
[the sealed fifth of the archives](blind/2026-12-outside-wikidata.md) and [names from Wikidata](blind/2026-12-wikidata.md).
Points that libfold, with its own conventions and each reading charged, gains with the same comparison, from 5 million random
pairs and with the cutoff set again in each of 1,000 draws of whole items:

| | People | Places |
| --- | ---: | ---: |
| Over AnyAscii, archives | 1.2 (-2.1 to 4.0) | 1.4 (0.7 to 2.8) |
| Over AnyAscii, Wikidata | 0.7 (0.2 to 1.4) | 1.8 (0.8 to 2.8) |
| Over uroman, archives | -0.4 (-2.8 to 3.1) | 1.0 (0.2 to 1.9) |
| Over uroman, Wikidata | 0.0 (-0.5 to 0.7) | 0.6 (-0.3 to 1.6) |

- **AnyAscii** is behind on places in both samples and on people in the one from Wikidata.
- **uroman** ties on people. On places it is behind beyond chance outside Wikidata only.
- **Weak languages:** Swedish may be one, on people from Wikidata, by 1.1 points. Among 36 languages chance can do that. Its
  readings are the plain letters that AnyAscii gives too, so no repair of a reading is known.
- **Japanese names of people:** Sudachi leads by 14 points on those from Wikidata, scored without the lists of rarer names. With them
  libfold finds 82.7 percent of the same names and Sudachi 83.3, as [this trial](trials/2026-12-japanese-names.md) shows.
- **Thai:** the lead of `thai-written` over ICU on places is beyond chance outside Wikidata only.
- **Words and titles:** no lead over AnyAscii is shown on those from Wikidata. Most languages translate them, so every method finds few.

## Links learned elsewhere

`trial.py` scores links files that were learned from other names, such as those of `make match-reference`, on development
names that share no spelling with them. [This page](trials/2026-12-links-outside-wikidata.md) has a run: outside Wikidata the
links from Wikidata lead AnyAscii's full table on places, and on people no lead is shown.
[Why the two readers miss different people](trials/2026-12-misses.md) is about half chance in the training names and seldom a missing
spelling. [A charge for several readings](trials/2026-12-reading-charge.md) is part of the links files, though no gain from it is
shown. `cutoffs.py` fits [the cutoffs](trials/2026-12-cutoffs.md) on names from two sources.

## Several readings of one spelling

The guess was that extra readings raise the scores of strangers. They do. One cutoff serves every language, so the ones that
offer a single reading pay for the ones that offer many. `run.py --alternatives` measures the ways to weigh them, on places:

| How libfold's readings are weighed | Cutoff | Found | Mean of 17 Latin-script languages | Languages behind AnyAscii |
| --- | ---: | ---: | ---: | ---: |
| AnyAscii, one reading | 137 | 82.3 | 82.4 | |
| Every reading, free | 150 | 83.0 | 81.7 | 12 |
| First reading only | 135 | 82.6 | 82.3 | 3 |
| First two readings | 146 | 83.2 | 82.0 | 3 |
| One bit for each doubling of the reading pairs | 136 | 83.2 | 82.6 | 0 |
| Less the best background of all readings | 135 | 83.1 | 82.6 | 2 |
| A learned charge | 142 | 82.9 | 82.1 | 3 |
| The language's own conventions, free | 152 | 83.6 | 81.9 | 8 |
| The language's own conventions, a learned charge | 141 | 83.8 | 82.6 | 0 |

A language is behind when its whole 95% range is. The learned charge is the number of bits that say how seldom the first, second
or later reading of a language is the one that matches. The last two rows include `thai-written`, which serves Thai alone and
adds about 9 points there.

Charging moves points between languages more than it adds any. With the same readings on both sides, neither charge gains
beyond chance on people or places in either sealed sample. The flat charge of one bit is the one to use: it needs no
training, and on sealed names it stays within 0.6 points of the learned one. On people there is nothing to gain: 82.4 free, 82.3 with one bit, 81.9 in the last row. That row loses half a point, and Russian
trails AnyAscii there by 0.7 points with a range that ends just below zero. One such range in 54 is what chance alone gives.

Two traps for whoever writes the comparison in C:

- Learn each language's background from every reading it offers. Learned from first readings alone, spellings such as `ee` and
  `oo` look so rare that any two names with them seem to match, and libfold finds only 24 percent of places.
- Take each reading against its own background. Taking the best background of all readings punishes a name for having a short
  spelling as well as a long one, and Korean falls behind AnyAscii on people and on places.

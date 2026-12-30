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

`links` follows the comparison planned for libfold: spelling groups of 0 to 2 letters, one table for each language onto 30 private
classes, whole sixteenths, and words paired in any order. It is written from that description. The original prototype was
not at hand, so its scores can't be compared digit by digit with these. Each reading system learns its own tables from
the same true pairs.

## Where the names come from

[sources.json](sources.json) pins eight public archives by SHA-512 and gives the terms of each. They have conditions, so they
serve for tests only. The repository holds none of their names and no table learned from them.

- **People:** craters on the Moon, Mars and Mercury, and the people they are named after. Japanese people with their romaji.
- **Places:** cities, districts and the example cities of time zones.
- **Words:** chemical elements, and Chinese and Japanese words beside what someone would type for them.
- **Titles:** books, films and songs in Chinese, and the books of the Bible.

Pairs with the same spelling on both sides are left out, since any method finds those. Names that a language translates
rather than writes by sound are partly filtered out by the English side. The rest stay in and lower every method alike.

## How a name is kept out of its own test

- **Split by item.** All spellings of one item go to the same part, together with every item that shares a spelling with it.
- **Five folds.** Links learned on four folds are scored on the fifth.
- **Junk replacement.** `run.py --leak-check` replaces every spelling of the tested fold with junk and learns again. The tables
  must not change. Junk in another fold must change them.
- **A sealed fifth.** `run.py --blind NAME` scores it once. It needs a page in [blind](blind) that says beforehand what each result
  will change, and it refuses to run again after that.

## Reading the numbers

**Found** is the share of true pairs above the score that 1 in 10,000 random pairs exceed. Each pair of languages counts alike.
[development.json](development.json) also has these for each method and language.

- `beats_close`: how often the true spelling outscores a wrong one that looks alike, such as Austria and Australia. The wrong
  one is the item with the most similar English spelling, so no reading system picks it.
- `close_accepted`: how many of those wrong ones pass the cutoff.
- `carried_wrong`: random pairs that pass a cutoff set on the other four folds, where `carried_allowed` were expected.
- `gain_over_anyascii`: points gained, with a 95% range from drawing whole items again.
- `trailing`: languages where that whole range is below zero.

# Development trial: links from Wikidata on names from elsewhere

Written before any of these names was scored. This is a development run. It is not a blind sample, it does not decide
the gate for the matcher, and a good result does not release the links files.

## What it asks

The links files `links.full` and `links.small` are learned from names on Wikidata. Do they also lead on names from other
sources, against the same comparison on AnyAscii's spellings and against simple rules?

## What it holds

People and places from the five development folds of [the match test](../README.md), in the 23 languages that both the
match test and the links have. Names of the blind parts are left out and stay unread.

An item is dropped when one of its spellings, or an English word of four letters or more in its name, is among the
Wikidata names that the links were learned or tested on. That leaves 1,904 people in 12 languages and 3,361 places in 23,
with 1,862 and 10,120 true pairs and just under a million random pairs for each kind.

These names helped to choose rules for the match test. They had no part in learning these links or cutoffs.

## What gets scored

| Name | Spellings | Comparison |
| --- | --- | --- |
| `links.full`, `links.small` | `fold_match_prepare_text` | `fold_match_compare` |
| `anyplain`, `anysmall` | AnyAscii 0.3.3 | the reference's scorer, with a full and a small table learned from AnyAscii |
| `ten-line-rule` | AnyAscii 0.3.3 | the ten lines of the match test |
| `libfold-0.3-keys` | libfold | sound keys |

The two AnyAscii tables are trained again with the reference's trainer and data. The spelling lists and the integer
backgrounds equal the reference's byte for byte. The learned weights do not, because their last digits depend on the
processor.

Found is the share of true pairs above the score that 1 in 10,000 random pairs exceed, and each pair of languages counts
alike. Ranges are 95%, from drawing whole groups of items again.

## What each result will change

| Result | What follows |
| --- | --- |
| `links.full` is behind either AnyAscii table on people or places, with the whole range below zero | The readings or tables are repaired in development before a blind sample is spent on the gate |
| `links.full` leads the stronger simple rule by less than 5 points on people or places | The gate is not attempted, and the maintainer hears that the design may not reach it |
| `links.full` is behind an AnyAscii table in one language, with the whole range below zero | That language goes on the list to look at in development |
| More than 200 random pairs pass a cutoff of the links file, where 100 are allowed | The cutoffs are fitted again on names from more than one source before they ship |
| Any other result | Nothing. It is reported as it is |

23 languages are compared with two tables each, so one or two can fall outside their range by chance.

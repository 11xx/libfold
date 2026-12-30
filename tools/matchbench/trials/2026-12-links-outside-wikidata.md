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

## What it showed

Added after scoring. Everything above this heading is as it was committed before. The full numbers are in the file beside
this one with the ending `.json`.

Share found at 1 wrong in 10,000, in percent, and what `links.full` gains in points with its 95% range:

| | People | Places | Gain on people | Gain on places |
| --- | ---: | ---: | ---: | ---: |
| `links.full` | 77.0 | 79.2 | | |
| `links.small` | 74.7 | 79.5 | 2.3 (1.0 to 4.0) | -0.3 (-0.6 to 0.0) |
| `anyplain` | 77.4 | 78.7 | -0.3 (-2.2 to 1.6) | 0.5 (-0.2 to 1.3) |
| `anysmall` | 72.5 | 76.0 | 4.5 (2.1 to 7.5) | 3.2 (2.5 to 4.0) |
| `ten-line-rule` | 23.9 | 32.5 | 53.1 (48.0 to 58.3) | 46.7 (45.0 to 48.3) |
| `libfold-0.3-keys` | 14.3 | 15.0 | 62.7 (57.4 to 67.9) | 64.2 (62.6 to 65.8) |

What follows from the table of rules, line by line:

- **AnyAscii as a whole:** no loss. `links.full` beats the small AnyAscii table on both kinds. Against the full one it is a
  tie on both, and a tie does not meet a gate that asks to beat both tables.
- **Simple rules:** the lead is far above 5 points.
- **Single languages:** seven fall behind the full AnyAscii table on places: German, English, French, Georgian, Lithuanian,
  Polish and Turkish, by 2.4 to 3.9 points. German is behind on people too. Chance explains one or two, not seven. Arabic,
  Persian, Hebrew, Japanese, Tamil and Thai lead by 2.8 to 10.1 points on places.
- **Cutoffs:** the cutoff for people in `links.full` lets 681 random pairs pass where 100 are allowed, and the one in
  `links.small` 515. They have to be fitted again before they ship. The cutoffs for places let 105 and 93 pass.

One statement in the plan is wrong. Builds for three instruction sets give the same AnyAscii weights, so the processor
does not explain why they differ from the reference's, and the cause is not known. Training the libfold tables again in
the same way moves no weight by more than 2 parts in a million, and 26 of 37.7 million costs by one sixteenth in the full
profile, 20 in the small one. The
reference's own AnyAscii tables give every number in the `.json` file again without a difference.

## Ranges that include the cutoff

The ranges above keep each cutoff as it came out, although about 100 random pairs decide it. So they are too narrow. These
come from 5 million random pairs, and in each of 1,000 draws every group of items is drawn again, at both ends of a random
pair too, and every cutoff is set again. The `.json` file has these numbers. The table above has those of the first run.

| Points gained by `links.full` | People | Places |
| --- | ---: | ---: |
| Over `anyplain` | 2.2 (-1.4 to 5.5) | 2.4 (0.5 to 3.9) |
| Over `anysmall` | 6.1 (1.7 to 9.9) | 4.5 (2.7 to 6.4) |
| Over `ten-line-rule` | 53.0 (46.4 to 61.9) | 47.9 (44.3 to 50.9) |

- **Places are no tie.** `links.full` leads the full AnyAscii table there beyond chance. On people nothing is shown.
- **One language is behind, not seven.** Turkish is, on places, by 2.6 points (0.6 to 4.8). Among 23 languages chance can
  do that. The other six are still behind on average, by 0.8 to 2.3 points, each within its range.
- **Cutoffs:** of 5 million random pairs, 3,587 pass the first cutoff for people in `links.full`, where 500 are allowed.

## A look at the cause

This was tried after the scores were known, on the same names, so it suggests a change and proves none. Six of the seven
languages have Latin letters and few readings, while one cutoff serves every language. Taking off a flat charge for each
doubling of the readings of either name gives, for `links.full`:

| Charge | People | Places | Behind the full AnyAscii table on places |
| --- | ---: | ---: | --- |
| None | 77.0 | 79.2 | German, English, French, Georgian, Lithuanian, Polish, Turkish |
| Half a bit | 77.6 | 79.4 | German, English, Lithuanian, Turkish |
| One bit | 77.6 | 79.4 | German, English, Turkish |
| Two bits | 77.8 | 79.0 | Greek, Ukrainian |

With one bit the gain over the full table is 0.3 on people (-1.4 to 2.0) and 0.8 on places (0.1 to 1.5). The charge helps the
languages that trail. It does not turn the tie on people into a lead.

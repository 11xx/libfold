# Development trial: a charge for several readings

Written before any score in it was seen. This is a development run, not a blind sample. It decides whether the links files
charge for several readings. It does not decide the gate for the matcher and releases no links file.

## The change

A name with many readings has many chances to look like a stranger, and one cutoff serves every language. The change takes
**22 parts of 32 of a natural-log unit, about one bit, off the score for each doubling of the readings of either name**.
A name with one reading pays nothing, one with four pays 44 parts, and one with 64 pays 132. Whole numbers only.

One bit is taken because [the match test](../README.md) found the same charge good enough on its own links, and because a
flat charge needs no training. A look at [the trial outside Wikidata](2026-12-links-outside-wikidata.md) suggested it too.
That look came after the scores of those names, so they say nothing here. No other charge is tried on the names below.

## The names

| Sample | People | Places | Where they stand |
| --- | --- | --- | --- |
| `spent` | 531 items, 1,467 true pairs, 11 languages | 3,355 items, 10,043 true pairs, 23 languages | The sealed fifth of the match test, outside Wikidata. It was scored blind once with links made by the match test, and never with these links |
| `wikidata` | 766 items, 10,120 true pairs, 23 languages | 610 items, 10,120 true pairs, 23 languages | Names the reference kept out of training. They set its cutoffs or were its sealed test, both without a charge |

Each kind has just under a million random pairs. Names outside Wikidata that share a spelling, or an English word of four
letters or more, with the reference are left out. So are Wikidata names that state a number.

## What gets scored

`links.full` and `links.small`, each with the charge and without, beside both AnyAscii tables and the two simple rules, by
`trial.py --names spent --charge 22` and `trial.py --names wikidata --charge 22`. Found, ranges and weights are those of the
first trial. A language is behind when its whole range against the full AnyAscii table is below zero.

## What decides

The charge is taken for both profiles only if all three hold for `links.full`:

1. In none of the four tests, people and places in both samples, does the charge lose with its whole range below zero.
2. The mean of its four gains over `links.full` without a charge is above zero.
3. On places, fewer languages are behind in the two samples together than without the charge.

If one fails, the charge stays at zero in the links files and this page records why. No second value is tried on these names.

| Other result | What follows |
| --- | --- |
| `links.small` loses with its whole range below zero in any test, while `links.full` passes | The charge goes to the full profile alone |
| With the charge, `links.full` leads both AnyAscii tables with the whole range above zero in all four tests | Development shows the lead that the gate waits for, and the cutoffs come next |
| It does not | The page says so plainly. The cutoffs are still fitted, but the gate stays closed and the design is open again |

## What it showed

Added after scoring. Everything above this heading is as it was committed before. The full numbers are in the two files
beside this one with the ending `.json`.

Share found at 1 wrong in 10,000, in percent, and gains in points with their 95% ranges:

| | `spent` people | `spent` places | `wikidata` people | `wikidata` places |
| --- | ---: | ---: | ---: | ---: |
| `links.full`, no charge | 79.2 | 83.1 | 89.2 | 83.2 |
| `links.full`, charged | 79.1 | 84.0 | 89.4 | 83.8 |
| `links.small`, no charge | 79.1 | 81.9 | 88.2 | 82.6 |
| `links.small`, charged | 78.6 | 82.8 | 88.5 | 82.9 |
| AnyAscii, full table | 74.6 | 82.4 | 89.1 | 82.0 |
| AnyAscii, small table | 71.1 | 79.9 | 87.6 | 80.1 |
| Better simple rule | 23.7 | 32.1 | 40.9 | 29.2 |
| Gain from the charge, full | -0.1 (-1.4 to 1.1) | 0.9 (0.6 to 1.3) | 0.2 (0.0 to 0.3) | 0.6 (0.3 to 0.9) |
| Gain from the charge, small | -0.5 (-1.3 to 0.3) | 0.9 (0.5 to 1.3) | 0.3 (0.1 to 0.5) | 0.3 (0.0 to 0.6) |
| Charged full over AnyAscii, full table | 4.5 (-0.2 to 9.2) | 1.6 (1.0 to 2.3) | 0.3 (-0.1 to 0.6) | 1.7 (1.0 to 2.4) |
| Charged full over AnyAscii, small table | 8.0 (1.9 to 14.9) | 4.1 (3.4 to 4.9) | 1.8 (1.3 to 2.2) | 3.7 (2.9 to 4.4) |

**The charge is taken for both profiles.** The three conditions hold:

1. No test loses with its whole range below zero. The one loss, 0.1 points on `spent` people, is within chance.
2. The mean of the four gains is 0.4 points.
3. On places, English, French, Turkish and Vietnamese are behind the full AnyAscii table in `spent` without the charge, and
   German, Polish and Turkish in `wikidata`. With it, no language is behind in either.

`links.small` loses in no test beyond chance either.

**The lead that the gate waits for is there on places and not on people.** With the charge, `links.full` leads both AnyAscii
tables on places in both samples. On people it leads the small table, but its lead over the full one could be chance in both
samples. The gate stays closed, and the design for people is open again.

The `spent` sample has only 531 people, so its range is wide. The `wikidata` range is narrow around 0.3 points, which says that
the two are close there and not only that the sample is small.

## Ranges that include the cutoff

The ranges above keep each cutoff as it came out, although about 100 random pairs decide it. So they are too narrow. These
come from 5 million random pairs, and in each of 1,000 draws every group of items is drawn again, at both ends of a random
pair too, and every cutoff is set again. The `.json` files have these numbers. The table above has those of the first run.

| | `spent` people | `spent` places | `wikidata` people | `wikidata` places |
| --- | ---: | ---: | ---: | ---: |
| Gain from the charge, full | 0.4 (-2.1 to 2.5) | 0.4 (-0.4 to 1.1) | 0.0 (-0.1 to 0.4) | 0.8 (-0.1 to 1.5) |
| Gain from the charge, small | 0.6 (-1.8 to 3.2) | 0.2 (-0.3 to 1.3) | 0.1 (-0.2 to 0.5) | 0.0 (-0.4 to 1.5) |
| Charged full over AnyAscii, full table | 4.5 (-4.8 to 9.7) | 2.0 (0.7 to 3.6) | 0.5 (-0.3 to 1.4) | 1.7 (-0.3 to 3.2) |
| Charged full over AnyAscii, small table | 8.3 (-2.3 to 15.4) | 3.7 (2.1 to 5.3) | 1.7 (0.6 to 3.7) | 4.0 (1.9 to 6.0) |

- **No gain from the charge is shown.** No range lies above zero. None lies below zero either, the mean of the four gains is
  0.4 points as before, and without the charge Polish and Vietnamese are behind on places in `wikidata`, with it no
  language. So the charge keeps the three conditions and stays, but it isn't known to help.
- **The lead on places holds outside Wikidata.** On names from Wikidata the range touches zero. Other random pairs move its
  low end between -0.3 and 0.4.
- **On people** nothing changes: no lead over the full table is shown.

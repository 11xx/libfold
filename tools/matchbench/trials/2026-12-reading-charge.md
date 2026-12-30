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

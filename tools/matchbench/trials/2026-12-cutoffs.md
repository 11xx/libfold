# Development trial: cutoffs fitted on two sources

Written before any score in it was seen. This is a development run, not a blind sample. It sets the cutoffs of the links
files. It does not decide the gate for the matcher and promises no error rate.

## Why

The cutoffs in the links files fit names from Wikidata alone, without the charge for several readings. Outside Wikidata the
one for people lets about 700 of a million random pairs pass where 100 are meant to.

## The fit

`cutoffs.py` scores `links.full` and `links.small` with the charge in their files.

- **Review** begins above the score that 1 in 10,000 random pairs exceed.
- **Match** begins above the score that 1 in 1,000 look-alikes exceed, and never below review. A look-alike is one of the five
  items with the most similar English spelling, in up to eight pairs of languages.

Two samples each ask for a cutoff, and the higher one is taken. Two others are left out of the fit:

| Sample | Use | People | Places | Where the names come from |
| --- | --- | ---: | ---: | --- |
| `development` | fit | 1,904 | 3,361 | Outside Wikidata, development folds |
| `held` | fit | 383 | 309 | Wikidata names the reference kept out of training |
| `spent` | left out | 531 | 3,355 | Outside Wikidata, the sealed fifth of the match test, scored before |
| `sealed` | left out | 383 | 301 | Wikidata, the reference's sealed names, scored before |

Each sample has about a million random pairs for each kind, and 12,000 to 133,000 look-alikes. Names shared between a left-out
sample and its fitting sample are removed from the left-out one.

## What decides

For each profile and kind, the new cutoffs are taken if, in both left-out samples, at most 200 of a million random pairs pass
review and at most 2 in 1,000 look-alikes pass match. That is twice what is meant, since the samples are small and the same
name comes back in many pairs.

| Other result | What follows |
| --- | --- |
| A new cutoff passes more than that in a left-out sample | It did not carry over. The higher of the old and the new one goes into the file, and this page and `data/LINKS.md` say how many passed |
| The new cutoffs find fewer true pairs than the old ones | Nothing. A cutoff that keeps strangers out costs some matches, and the page says how many |
| The new cutoffs hold in every test | Still no error rate is promised. That takes an upper bound on two fresh samples in a row |

No cutoff is changed after the left-out samples are scored, except by the rule in the table.

## What it showed

Added after scoring. Everything above this heading is as it was committed before. The full numbers are in the file beside
this one with the ending `.json`.

**The new cutoffs are taken for both profiles and both kinds.** On the names left out of the fit, none lets more than 128 of
a million random pairs pass review, where 200 is the limit, and none more than 1.77 in 1,000 look-alikes pass match, where 2
is. Scores and cutoffs count in 32nds of a natural-log unit:

| | Review, before | Review, new | Match, before | Match, new |
| --- | ---: | ---: | ---: | ---: |
| `links.full`, people | 144 | 256 | 214 | 488 |
| `links.full`, places | 286 | 258 | 330 | 510 |
| `links.small`, people | 181 | 264 | 262 | 516 |
| `links.small`, places | 298 | 266 | 328 | 517 |

What passes with `links.full` on the names left out, before and after:

| | Random pairs above review, of a million | Look-alikes above match, in 1,000 | True pairs above review, in percent | True pairs above match, in percent |
| --- | ---: | ---: | ---: | ---: |
| `spent` people | 544 to 128 | 11.6 to 1.0 | 93.7 to 81.1 | 87.2 to 37.5 |
| `sealed` people | 303 to 113 | 9.3 to 0.3 | 92.1 to 89.9 | 90.8 to 75.1 |
| `spent` places | 41 to 69 | 9.8 to 1.8 | 76.6 to 80.7 | 69.3 to 33.7 |
| `sealed` places | 57 to 81 | 1.6 to 0.1 | 79.3 to 82.5 | 72.6 to 37.8 |

- **The match cutoff costs a lot.** It keeps look-alikes out, and more than half of the true pairs that pass review on places
  no longer pass as a match. They go to a person instead.
- **Names outside Wikidata set all four pairs of cutoffs.** They ask for more than the ones from Wikidata every time.
- **What the look-alikes are.** Among the development names that still pass as a match with `links.full` are Janesville and
  Zanesville, Princeton and Provincetown, Sibelius and Simpelius. A few are one name listed twice, such as Cheongju and
  Ch'ongju, which makes the cutoff a little stricter than it has to be. This was looked at after scoring and changed nothing.
- **No error rate follows.** For people, the review cutoffs of both profiles let more than 100 random pairs pass in both
  samples left out, although at most 100 pass in the names they are fitted on.

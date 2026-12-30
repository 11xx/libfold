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

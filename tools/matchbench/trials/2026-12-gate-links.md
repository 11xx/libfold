# Development trial: the links for the gate and their cutoffs

Written before these tables were learned and before any score in it was seen. This is a development run. It fixes the files that the
[gate](../blind/2026-12-links-gate.md) scores. It does not decide the gate.

## The tables

`gate.py --learn` learns four tables from all the names that [the trial of more names](2026-12-more-names.md) leaves: 8,433 people
and 8,433 places. The settings are the ones of that trial. libfold's readings give `links.full` and `links.small`, AnyAscii's
spelling gives `anyplain` and `anysmall`. The readings are those of 5357596.

`match_reference` packs libfold's tables into links files and compares every cost with the trainer's. Then 500,000 random pairs and all
true pairs of people from the sample from Wikidata are scored by the library and by the reference's scorer. A single difference
stops the run.

## The cutoffs

`cutoffs.py --cache` fits them as [the page on the cutoffs in use](2026-12-cutoffs.md) says, with three changes:

- **Look-alikes** need an English name on both sides. Without that rule all items that lack one count as alike.
- **5 million random pairs** for each sample and kind in place of a million, so that 500 pairs and not 100 set a review cutoff.
- **The samples** are others, because these links have learned from other names:

| Sample | Use | People | Places | Where the names come from |
| --- | --- | ---: | ---: | --- |
| `development` | fit | 1,904 | 3,361 | Outside Wikidata, development folds |
| `2026-12-wikidata` | fit | 1,953 | 2,000 | Wikidata, the match test's second sealed sample, scored before |
| `spent` | left out | 499 | 3,295 | Outside Wikidata, the sealed fifth of the match test, scored before |
| `reference` | left out | 628 | 588 | Wikidata, names that the links in use were not learned from |

The names left out share no whole spelling with the names of the fit or with those learned from, and people no last word of the
English name either.

**Review** begins above the score that 1 in 10,000 random pairs exceed, **match** above the one that 1 in 1,000 look-alikes
exceed and never below review. Each is the higher of what the two fitting samples ask for.

## What decides

| Result | What follows |
| --- | --- |
| In both samples left out, at most 200 of a million random pairs pass review and at most 2 in 1,000 look-alikes pass match | The cutoffs go into the files |
| One lets more pass | It did not carry over. The highest that any of the four samples asks for goes into the file, and the page says that nothing has tested it |
| The leads of the largest tables on the sample from Wikidata differ by more than 0.3 points from those of the trial of more names | The page says why before the gate is fetched |
| Any result | No error rate is promised. That takes an upper bound on two fresh samples in a row |

After that `gate.py --fix` writes the cutoffs into the files, and the hashes of the four tables beside the plan of the gate.

## What it showed

Added after scoring. Everything above this heading is as it was committed before. The numbers of the cutoffs are in the file beside this one with
the ending `.json`, and those of the rehearsal in [another one](2026-12-gate-rehearsal.json).

**The tables.** All 28,192,961 costs and all 509,918 scores of each profile are those of the trainer. `links.full` has 715,680 bytes and
`links.small` 122,811.

**The cutoffs carry over, so they go into the files.** Scores count in 32nds of a natural-log unit:

| | Review | Match | Random pairs above review, of a million: `spent` | `reference` | Look-alikes above match, in 1,000: `spent` | `reference` |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `links.full`, people | 256 | 526 | 76 | 76 | 0.0 | 0.4 |
| `links.full`, places | 238 | 512 | 74 | 67 | 1.8 | 0.1 |
| `links.small`, people | 262 | 539 | 69 | 82 | 0.5 | 0.4 |
| `links.small`, places | 244 | 513 | 70 | 65 | 1.9 | 0.0 |

- **Names outside Wikidata set every review cutoff,** and on places the match cutoff too. On people the names from Wikidata ask for the higher match cutoff.
- **Matches stay rare.** With `links.full` 81 to 89 percent of the true pairs left out of the fit pass review. 33 percent of `spent` pass as a match, and 71
  percent of the people and 36 percent of the places of `reference`.
- **No error rate follows.** None of these four samples is fresh.

**The rehearsal** scores the sample from Wikidata the way the gate will be scored. Points that the tables gain there:

| | People | Places |
| --- | ---: | ---: |
| `full` over `anyplain`, every true pair | 0.9 (0.5 to 1.6) | 3.8 (2.8 to 5.0) |
| `full` over `anyplain`, 40 for each pair of languages | 0.6 (0.1 to 1.3) | 2.7 (1.5 to 4.1) |
| `full` over `anysmall`, every true pair | 1.9 (1.3 to 2.5) | 6.4 (5.1 to 8.2) |
| `small` over `anyplain`, every true pair | 0.4 (-0.1 to 1.1) | 1.8 (0.7 to 2.9) |
| `small` over `anysmall`, every true pair | 1.4 (0.8 to 1.9) | 4.4 (3.3 to 5.8) |

- **Why the leads differ from the trial of more names** by more than 0.3 points: the gate takes every true pair and that trial took 40 for each pair of
  languages. With 40 the leads are the ones of that trial.
- **Polish is behind on people** when every pair counts, by 0.5 points (-0.9 to 0.0), and no other language is on either kind. Among 46 comparisons that can be
  chance.

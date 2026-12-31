# Development trial: cutoffs of the links for the gate

Written before any of these scores was seen. This is a development run, not a blind sample. It fixes the cutoffs that the gate
then tests on names nobody has read or scored.

## The links

The largest tables of [the trial of more names](2026-12-more-names.md), learned from 16,866 items by the readings of 1964f08.
The library's sources have not changed since. `build/make_links` turned them into links files and compared all 28,192,961 costs
of each with the learned ones. None differs.

## The fit

As in [the trial before](2026-12-cutoffs.md), with three changes:

- **Look-alikes** need an English name on both sides. Without one, names were taken for alike because neither had any.
- **5 million random pairs** for each sample and kind in place of one million.
- **Other samples,** because these links were learned from other names:

| Sample | Use | People | Places | Where the names come from |
| --- | --- | ---: | ---: | --- |
| `development` | fit | 2,940 | 3,694 | Outside Wikidata, development folds |
| `wikidata` | fit | 1,953 | 2,000 | The development sample of the trial of more names |
| `spent` | left out | 829 | 3,634 | Outside Wikidata, the sealed fifth of the match test, scored before |
| `reference` | left out | 539 | 567 | Names of the reference that its own tables were not learned from |

The names that taught the links share no spelling with the first three, and no last English word of a person. The last sample
leaves out what meets those names or the ones of `wikidata`.

Each sample has 22,000 to 136,000 look-alikes. **Review** begins above the score that 1 in 10,000 random pairs exceed, **match**
above the one that 1 in 1,000 look-alikes exceed and never below review. Each is the higher of the ones that the two fitting samples ask for.

## What decides

| Result, for each profile and kind | What follows |
| --- | --- |
| In both left-out samples at most 2 in 10,000 random pairs pass review and at most 2 in 1,000 look-alikes pass match | The cutoffs go into the files that the gate scores |
| A cutoff passes more than that in a left-out sample | The highest one that any of the four samples asks for goes into the files, and this page says so |

The gate then counts what passes these cutoffs. They are not changed before that.

## What it showed

Added after scoring. Everything above this heading is as it was committed before. The full numbers are in the file beside
this one with the ending `.json`.

**The tables were learned twice more** before the gate:

- `learn_links` took the place of the private trainer. Both give the same bytes when they are built without fused operations. The
  first build had them, and a handful of the 28 million costs came out one step apart.
- A review found names that training should have left out: Łucja Smith has the last word of another Smith, but a name with a
  letter such as Ł counted as empty. It also found that a slash or a comma joined two words for AnyAscii and parted them for libfold. With both repaired,
  16,814 items are left to learn from.

The cutoffs below are for those last tables. Every pair of languages has the same number of random pairs in their fit, as in the gate. The
first fit asked for cutoffs at most 8 parts away from these.

**Every cutoff carries over,** so these go into the files that the gate scores, in 32nds of a natural-log unit:

| | Review | Match |
| --- | ---: | ---: |
| `links.full`, people | 240 | 564 |
| `links.full`, places | 237 | 510 |
| `links.small`, people | 246 | 568 |
| `links.small`, places | 248 | 511 |

What passes them on the names left out, with `links.full`:

| | Random pairs above review, of a million | Look-alikes above match, in 1,000 | True pairs above review, in percent | True pairs above match, in percent |
| --- | ---: | ---: | ---: | ---: |
| `spent` people | 80 | 0.7 | 82.9 | 25.4 |
| `reference` people | 86 | 0.1 | 88.8 | 67.9 |
| `spent` places | 69 | 1.8 | 82.0 | 33.4 |
| `reference` places | 66 | 0.1 | 83.3 | 36.7 |

- **`links.small` is close to that.** At most 101 of a million random pairs pass review. Of the look-alikes 1.997 in 1,000 pass match on the
  places of `spent`, just under the limit.
- **The names outside Wikidata set all eight cutoffs,** as before.
- **A match stays hard to reach.** `development` and `spent` hold many people with a family name only, and a short name seldom
  gathers enough evidence to rule out a look-alike.

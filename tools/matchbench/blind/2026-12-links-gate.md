# The gate: links files on fresh names

Written before any of these names was read or scored. The scores go into the file beside this one with the ending `.json`, which
`gate.py` refuses to write twice. Passing it is the condition for libfold to include links files. A tie is not a lead.

## What it holds

The list beside this page with the ending `.items`: 8,397 people and 3,200 places from Wikidata in 23 languages, drawn by a hash of the
item number from the half of all items that nothing else here has touched. [The trial of more names](../trials/2026-12-more-names.md) says
how the list was drawn and why it is this long.

Programs have compared these names with others to keep them out of training, and printed counts only. Nobody has read or scored
the list. Someone who worked on readings looked at other samples of people on Wikidata, and some of these may have been among them. That work
is not in the code that the gate scores.

## What is fixed

`gate.py` holds the SHA-256 of each of these and stops if one differs:

- **The names,** as they were at the revisions in the list.
- **`links.full` and `links.small`,** learned from 16,814 other items, with
  [the cutoffs fitted for them](../trials/2026-12-gate-cutoffs.md).
- **AnyAscii's full and small tables,** learned from the same items by the same program and made into files of the same kind.
- **The spellings that taught them,** as they were after every selection. The gate drops every item that shares a whole spelling in one language with them, and every
  person whose English name ends in the same word. Training was kept apart from the gate already, but by spellings from the query service, and a few of
  those differ by a letter that can't be seen.

`learn_files.py` makes all four files again from those spellings, with programs that are in this repository.

Names that state a number are dropped as well, and spellings that a reader turns into more than 40 letters. The floors of 500 people and
300 places in each language were counted before that. If a language keeps less than 90 percent of its floor, the program stops without a score.
**8,194 people and 3,200 places are left.** The rarest languages have 498 (Telugu) and 584 (Tamil) people, 300 (Telugu) and 333 (Thai) places.

## What gets scored

Every system once, on people and on places apart: both links files and both tables of AnyAscii, all with the library's own
comparison, the ten-line rule, and the keys of libfold 0.3.0.

- **Each pair of languages counts alike,** in the true pairs and in the random pairs that set the cutoff. There are 5 million random
  pairs of each kind, the same number for each pair of languages.
- **Share found.** Each system gets the cutoff that 1 in 10,000 random pairs exceed.
- **Every true pair** of two languages that spell the item differently. The trials took 40 for each pair of languages.
- **Ranges** come from drawing whole groups of names again, 1,000 times. Every cutoff is set again in each draw, and every share is worked
  out from the names drawn. They hold 95 percent of the draws.
- **At the cutoffs in the files:** how many random pairs, look-alikes and true pairs pass.

## What each result will change

The rules go by numbers that nobody has rounded. A **tie** is a range that holds zero. **Behind** means that the whole range is below zero.

| Result | What follows |
| --- | --- |
| `full` leads both AnyAscii tables on people and on places, each with its whole range above zero, and leads the ten-line rule and the old keys with the whole range at 5 points or above | It passes. `links.full` goes into the repository and is the default |
| `small` leads AnyAscii's small table and both rules in the same way | `links.small` goes in beside it. If not, it stays out |
| `full` ties with an AnyAscii table on people or on places | It does not pass, however large the other lead. No links file goes in, and the README says that the lead does not hold on fresh names |
| `full` falls behind one of them | The same, and the design of the matcher is open again before anything more is learned |
| More than 200 of a million random pairs pass a review cutoff, or more than 2 in 1,000 look-alikes a match cutoff | The lead still decides about the file. That cutoff is raised to the one these names ask for, and `data/LINKS.md` says that nothing has tested the new one |
| The upper end of the range of random pairs above a review cutoff is at most 100 of a million | It is the first fresh sample that holds the rate. A rate is promised only after a second one in a row |
| A language is behind AnyAscii's full table with its whole range below zero | `docs/matching.md` names it as weak. With 46 comparisons one or two can fall there by chance |
| Without the names in one of the languages, and with cutoffs set without them, the lead over AnyAscii's full table is a tie | `docs/matching.md` says that the lead rests on that language |
| Any other result | Nothing. It is reported as it is |

A gate that is not passed is not scored again with other settings. Its names become development names, and the next attempt needs
a new list from the same half, drawn further along the hashed order.

If the program fails before it shows a score, only the failure is repaired, and the outcome says so.

## What to expect

A rehearsal scored the development sample of the trial of more names with the same program, 1,953 people and 2,000 places. Points gained there:

| | People | Places |
| --- | ---: | ---: |
| `full` over AnyAscii's full table | 0.7 (0.2 to 1.3) | 2.7 (1.7 to 4.3) |
| `full` over AnyAscii's small table | 1.7 (1.1 to 2.3) | 5.1 (3.8 to 6.6) |
| `small` over AnyAscii's small table | 1.1 (0.4 to 1.7) | 3.2 (1.8 to 4.7) |

The trial found 0.6 and 2.7 in the first row. That is nearer to 0.6 than to 0.2, so the list stays as long as it is. Four times the people should leave a
range about half as wide. Polish and Turkish are behind on people there, by 0.7 points each. The better simple rule finds 37
points less on people and 43 less on places.

A review of the program before this page was finished found that random pairs were not shared out evenly among the languages, which
made the lead on people look larger, 1.0 points. The program has counted evenly since, and [a test](../../../tests/test_fold_match_bench.py) works out the same numbers in a second way.

## What it showed

Added after scoring. Everything above this heading is as it was committed before, and the full numbers are in the `.json` beside this
page. The names are scored now and can't serve as a gate again.

**Both links files pass and go into the repository.** Share of true pairs found, in percent, at 1 wrong in 10,000, on 486,618 true pairs
of people and 162,514 of places:

| | People | Places |
| --- | ---: | ---: |
| `links.full` | 91.8 | 86.2 |
| `links.small` | 91.3 | 84.8 |
| AnyAscii's full table | 91.1 | 82.9 |
| AnyAscii's small table | 90.2 | 81.2 |
| Ten-line rule | 56.3 | 32.9 |
| Keys of libfold 0.3.0 | 35.6 | 14.9 |

Points gained, with ranges that hold 95 percent of the draws:

| | People | Places |
| --- | ---: | ---: |
| `full` over AnyAscii's full table | 0.6 (0.3 to 1.0) | 3.3 (2.0 to 4.2) |
| `full` over AnyAscii's small table | 1.5 (1.2 to 1.9) | 5.0 (3.9 to 6.3) |
| `small` over AnyAscii's small table | 1.1 (0.7 to 1.5) | 3.6 (2.3 to 4.9) |
| `small` over AnyAscii's full table | 0.2 (-0.1 to 0.6) | 1.9 (0.3 to 2.9) |

By the rules above:

- **The lead of `full`** is there on people and on places over both tables. Over the ten-line rule and the old keys both files gain at least 35 points on
  people and 51 on places, and no range goes below 34.
- **The match cutoff for people is raised.** Of 1,000 look-alikes, 2.9 pass the one in `full` and 3.0 the one in `small`, where 2 are allowed. It goes from
  564 to 692 and from 568 to 700, which these names ask for. Nothing has tested the new ones. `learn_files.py` reads
  them from the `.json` and changes nothing else in the files. Counted afterwards on the same names, and so not in the `.json`, 55 percent of the true pairs of people are then a match with `full` instead of
  71, and 52 instead of 68 with `small`. The others go to review. On places 1.6 and 1.5 look-alikes pass, so those cutoffs stay.
- **The review cutoffs hold.** Of a million random pairs 54 (43 to 66) pass on people and 62 (48 to 78) on places with `full`, 60 (48 to 72) and 59 (44 to 75)
  with `small`. This is the first fresh sample below 100. A rate is promised after a second one.
- **No language is behind** AnyAscii's full table on people or on places. The lead is largest in Thai, Tamil and Telugu, and in Arabic and Persian on
  places. On people it is a tie in 12 of the 23 languages.
- **The lead rests on no single language.** Without any one of them it stays above zero.
- **People between Chinese and Japanese** are behind by 3.9 points (3.1 to 4.8). Both languages often write such a name with the same
  characters. AnyAscii reads them alike in both, and libfold reads each in its own language. The rules look at whole languages, so nothing follows for the files.
- **The lowest of the reported pairs of scripts** is Chinese with Thai: 70 percent of people and 51 of places. Some pairs of scripts hold
  several pairs of languages, and the `.json` has no share for each of those.
- **Pairs with a name of one word** show no lead on people, 0.5 points (-0.7 to 1.8). These are the pairs where AnyAscii gives at most one word for at
  least one of the two names. The other name can have more. Pairs with more words on both sides lead by 0.6 (0.4 to 0.9).

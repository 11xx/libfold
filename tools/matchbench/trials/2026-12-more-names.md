# Development trial: links learned from more names

Written before any of these names was read or scored, and before any table was learned from them. This is a development run.
It decides which links go on to the gate. It is not the gate and releases no links file.

## Why

The links in use were learned from 767 items. Taught on another half of the same names, libfold's lead over AnyAscii on people
swings between 1.4 and 3.5 points outside Wikidata ([the trial on misses](2026-12-misses.md)). A small lead can't be seen
with tables that swing so much, and more names may also make the links better.

## The lists, in this order

`wikidata.py` draws all of them by a hash of the item number, from the items with a page in 10 or more of 36 Wikipedias.

| List | Half | Holds | Use |
| --- | --- | --- | --- |
| `2026-12-links-gate` | the untouched one | 8,000 people, 3,000 places | The gate, once. It is drawn first and only its item numbers are published. Nobody reads or scores its names before the plan of the gate is on `main` |
| `2026-12-wikidata` | the other | 2,000 people, 2,000 places | Development. It was the match test's second sealed sample |
| `2026-12-links` | the other | 12,000 people, 12,000 places | Names to learn from |

Spellings that a reader turns into more than 40 letters are left out of the tests, because the reference's scorer takes no
more.

The query service of Wikidata gives the labels of the first and the third list, because the interface that gives exact
revisions takes only a few requests a minute. Of 8,900 spellings in 400 items, 6 differed between the two, by a letter that
can't be seen. The gate will be fetched from its revisions, and its plan will state the hash.

**How long the list of the gate has to be** is worked out before anything else is scored. The tables in use are scored on 450, 900
and all of the 1,166 development people that share no spelling or English word with the reference, which shows how the range of the lead shrinks with more names. If 8,000 people would leave
a range wider than the lead that the largest tables then show, the list is made longer by going on in the same order, and
training drops whatever meets the new names. That is allowed only while nobody has read or scored a name of the gate. The
gate also takes true pairs in step with its size. The 40 for each pair of languages in the trials so far would use a third
of 8,000 people.

The 2,290 items of the reference are in none of the lists.

**Kept out of training:** every item that shares a whole spelling in one language with the gate, with the development sample
or with the archives, and every person whose English name ends in the same word as that of a person there. For Kim Jong-un that word is the given
name, so Korean, Chinese and Vietnamese family names can be in both, and a person without an English name goes through the
first rule only. Both readers learn from the same names, so the comparison stays fair. Only a program compares them, and it
prints how many it drops and no names. 17,462 of the 24,000 items are left when half are people and half places, before the
development sample has its say.

**Measured before anything was learned.** The lead of the tables in use over AnyAscii's full table, with every true pair:

| People | True pairs | Lead in points |
| ---: | ---: | ---: |
| 450 | 23,205 | 1.1 (0.2 to 2.1) |
| 450 others | 23,301 | 1.3 (-0.1 to 2.7) |
| 900 | 46,548 | 1.5 (0.6 to 2.4) |
| 1,166 | 60,588 | 1.5 (0.6 to 2.4) |

The range goes from about 1.2 points either way to 0.9 with 2.6 times the people, which is slower than by the square root. Going on
like that, 8,000 people would leave about 0.5 points either way, and 0.3 at best. So 8,000 are enough for a lead of 0.6 or
more on people. If the largest tables show less, the list is made longer first.

## What is learned

Four systems, each with the settings of the reference and one thread, so that a table comes out the same every time:

- libfold's readings, full and small
- AnyAscii's spelling, full and small

Each learns from **1,500 items, 6,000 items and all that are left**, half people and half places, every size inside the next.
Labels are limited to the 26 languages of the links. Names that state a number are left out, as in the trials before, and so
are labels whose readings the reference would cut short.

**One setting has to change with the size.** The reference gives a pair of letters a row of its own once it occurs 4 times in
its 16,078 labels. That number grows with the labels, for all four systems alike. Otherwise the files would grow with the
names, and it would not be clear which of the two helped. (At first this rule counted items. The items here have about 11
labels in the languages of the links where those of the reference have 21, so the files would have shrunk. It was corrected
before anything was scored.)

Nothing else is tuned. The charge for several readings is 22 parts for each doubling, and the largest tables of libfold are
scored without it too.

## What gets scored

Every table once on the people and on the places of the development sample, beside the tables in use, which may have met some
of these names before and so look better than they are. Each table has a cutoff of its own
that 1 in 10,000 of 5 million random pairs exceed. The names outside Wikidata, `development` and `spent`, are scored as
well. The rules below go by the sample from Wikidata, because the others were looked at before. Each pair of languages counts
alike. For the ranges, whole groups of names are drawn again, and every draw sets its own cutoffs.

## What decides

| Result, with the largest tables unless it says otherwise | What follows |
| --- | --- |
| `full` leads both AnyAscii tables on people and on places, each with the whole range above zero | These links go on. Their cutoffs are fitted next, with look-alikes that have an English name on both sides, and then the plan of the gate is written |
| `full` does not lead both on people with the whole range above zero | They don't go on. The design for people is open again, and a second route is planned only if the trial on misses calls for it |
| `full` finds less on people or on places than the smaller sizes do, beyond the range | The best of the three sizes goes on in place of the largest, and the page says that more names hurt there |
| The lead on people does not grow from 1,500 items to the largest size | The page says that more names help both readers alike |
| A language is behind AnyAscii's full table on people or places, with its whole range below zero | It goes on the list of weak languages. With about 50 comparisons one or two can fall there by chance |
| `small` is ahead of AnyAscii's small table on both, with the whole range above zero | The small file goes on too. If not, only the full one does |
| The charge gains on people and places taken together, and on neither is its whole range below zero | It stays. Otherwise it goes to zero for the new links, and the rules above are read from the scores without it |
| Outside Wikidata, `full` is behind AnyAscii's full table with its whole range below zero | Nothing goes on until the page can say why |

The tables in use stay as they are, and `make match-reference` keeps testing the comparison itself against them. New links get
a new version.

## What it showed

Added after scoring. Everything above this heading is as it was committed before. The full numbers are in the file beside
this one with the ending `.json`.

18,855 of the 23,999 items were left after the rules, and the three sizes are 1,500, 6,000 and 16,974 items. 17 of 22,085
spellings of people were too long.

Share found at 1 wrong in 10,000 on the sample from Wikidata, in percent:

| Items learned from | People: `full` | AnyAscii full | `small` | AnyAscii small | Places: `full` | AnyAscii full | `small` | AnyAscii small |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1,500 | 89.1 | 88.2 | 88.9 | 87.6 | 85.7 | 83.3 | 84.8 | 80.8 |
| 6,000 | 89.5 | 88.7 | 88.9 | 88.2 | 86.7 | 84.1 | 85.4 | 81.6 |
| 16,974 | 89.6 | 89.0 | 89.0 | 88.1 | 87.1 | 84.4 | 85.2 | 82.1 |

What the largest tables gain, in points:

| | People | Places |
| --- | ---: | ---: |
| `full` over AnyAscii's full table | 0.6 (0.1 to 1.2) | 2.7 (1.5 to 4.2) |
| `full` over AnyAscii's small table | 1.5 (0.9 to 2.3) | 5.0 (3.7 to 6.4) |
| `small` over AnyAscii's small table | 0.8 (0.3 to 1.5) | 3.2 (1.6 to 4.5) |
| `full` over the links in use | 0.1 (-0.2 to 0.7) | 1.9 (0.7 to 2.8) |
| `full` over 1,500 items | 0.5 (0.2 to 1.0) | 1.3 (0.3 to 2.2) |
| `full` with the charge over without it | 0.1 (-0.2 to 0.3) | 0.4 (-0.4 to 1.0) |

People with a single word on one side: `full` leads AnyAscii's full table by 1.8 points (-0.8 to 4.5), and on the others by 0.5
(0.1 to 1.0).

What follows, line by line from the table of rules:

- **These links go on.** `full` leads both AnyAscii tables on people and on places, each with the whole range above zero. Their
  cutoffs come next, and then the plan of the gate.
- **The largest size is the one to take.** It finds no less than the smaller ones on either kind.
- **More names help both readers alike.** The lead on people does not grow with the names: from 1,500 items to all it changes by
  -0.3 points (-0.8 to 0.3).
- **No language is behind** AnyAscii's full table, on people or on places.
- **The small file goes on too.** It leads AnyAscii's small table on both.
- **The charge stays.** It gains 0.1 points on people and 0.4 on places, and no range is below zero. It is still not known to
  help.
- **Outside Wikidata** nothing is behind. On places `full` leads the full table by 2.8 points (1.4 to 4.2) in `development` and 2.6
  (1.3 to 3.9) in `spent`. On people it is 3.6 (-0.2 to 7.1) and 5.4 (-0.2 to 13.4).
- **The gate needs more people in rare languages,** see below.

### How much one language carries

Every pair of languages counts alike, and Telugu has only 54 of the 2,000 people. Without it `full` leads AnyAscii's full table on
people by 0.4 points (0.0 to 0.9) and the small one by 1.2 (0.7 to 1.8). Without Thai the first lead is 0.4 (0.0 to 1.0), with
its low end just below zero, and without any other language it stays above zero. On places the lead is 1.7 (0.5 to 3.1) or more
without any one language.

Telugu also widens the ranges that were measured for the size of the gate:

| People | Lead of the links in use | Without Telugu |
| ---: | ---: | ---: |
| 450 | 1.1 (0.2 to 2.1) | 0.9 (0.1 to 1.8) |
| 450 others | 1.3 (-0.1 to 2.7) | 0.8 (-0.2 to 1.9) |
| 900 | 1.5 (0.6 to 2.4) | 1.1 (0.3 to 1.8) |
| 1,166 | 1.5 (0.6 to 2.4) | 0.8 (0.3 to 1.5) |

Without it the range shrinks by the square root of the number of people, from about 1.0 points either way to 0.6. With enough
people in every language, 8,000 would leave a little over 0.2.

## The list of the gate grows

Written before the tables were learned again. The gate needs **500 people and 300 places in each of the 23 languages** that the links
and the match test share. `wikidata.py --extend` goes on in the hashed order where each kind stopped and keeps only names
with a spelling in a language that is still below its floor. It counts spellings and shows no name. Telugu had 224 people and
Tamil 311. Telugu, Thai, Tamil and Bengali had 172 to 214 places. 598 names came in, and every language now reaches the floor, so
none has to be left out of the mean.

Training has to drop whatever meets the new names. The readings of Japanese people have been repaired as well since the
tables above were learned, in d527068. So every table is learned and scored again by the same rules. Those numbers
replace the ones above for whatever follows. If a rule comes out otherwise than above, the new result counts.

**What the gate can tell.** With enough people in every language, 8,000 leave a little over 0.2 points either way. The gate asks for a
lead over both AnyAscii tables on people and on places. A tie on people does not meet it, however large the lead on places,
and then the links stay out of the repository. If the new lead on people comes out nearer 0.2 than 0.6, the list grows first.

## What the second round showed

Added after scoring. The `.json` file has these numbers in place of the first ones. 18,797 items were left to learn from, and the
largest size is 16,866 items. The new readings change 32 of the 1,506 Japanese spellings of people in the sample.

What the largest tables gain on the sample from Wikidata, in points:

| | People | Places |
| --- | ---: | ---: |
| `full` over AnyAscii's full table | 0.6 (0.1 to 1.3) | 2.7 (1.4 to 4.1) |
| `full` over AnyAscii's small table | 1.5 (0.9 to 2.2) | 5.0 (3.5 to 6.3) |
| `small` over AnyAscii's small table | 0.9 (0.3 to 1.5) | 3.2 (1.5 to 4.4) |
| `full` over the links in use | 0.1 (-0.2 to 0.7) | 1.9 (0.7 to 2.8) |
| `full` with the charge over without it | -0.1 (-0.2 to 0.3) | 0.5 (-0.4 to 1.1) |

- **Every rule comes out as in the first round.** These links go on, in both profiles and at the largest size. No language is behind,
  and outside Wikidata nothing is either.
- **The charge stays.** People and places taken together gain 0.4 points, and no range lies below zero. That it helps is still
  not shown.
- **The lead on people is small.** Without Telugu it is 0.4 (0.0 to 0.9), and without Thai 0.4 (0.0 to 1.0). In both the low end is at or
  just below zero. On places it is 1.8 points (0.6 to 3.1) or more without any one language.
- **The gate does not grow further.** 0.6 is nearer to 0.6 than to 0.2, and every language has its floor.

**Repeated with other labels and newer readings.** The review fetched every label again and learned on 1964f08, where two kinds of Thai spelling are
corrected. Every lead in the last table comes out within 0.02 points, and no rule comes out otherwise.

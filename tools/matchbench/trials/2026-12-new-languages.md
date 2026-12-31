# Development trial: languages that the links never learned

Written before any table of this trial was scored. This is a development run, not a blind sample. It decides what libfold does with a
language that its links file does not hold, and says how many names it takes to add one.

## Why

The links hold 23 languages. `fold_match_prepare_text` refuses a name in any other, even one whose letters libfold reads
well. Three questions follow: what a stand-in finds there, how many names teach a new language, and how far that falls short of links
that learned the language from thousands of names.

## What is withheld

Whole families, so that no relative is left to help. Every spelling in these languages goes out of the training names, and so do the
spelling groups that come from them:

| Group | Languages | Relative that is left |
| --- | --- | --- |
| East Asia | Japanese, Korean, Chinese | Vietnamese, which has many words from Chinese |
| India | Bengali, Hindi, Tamil, Telugu | Persian, for Bengali and Hindi |
| Greek | | none |
| Thai | | none |
| Ukrainian | | Russian |
| Vietnamese | | none |
| Outside | Belarusian, Bulgarian, Czech, Dutch, Finnish, Hungarian, Indonesian, Italian, Portuguese, Romanian, Serbian, Spanish, Swedish | Russian, Polish, German or French, except for Finnish, Hungarian and Indonesian |

The last group is not withheld: these are the languages of the match test that the links really never learned. The links that the gate
scores serve as they are, and a second table learns all 36 languages as the control.

libfold's readers stay as they are. The trial withholds what the links know about a language, not what the readers know.

## What is learned

All tables come from the 16,866 items behind `links.full`, with the settings of that file and `tools/learn_links.c`. **The control**
learned every language from all of them. It has to come out with the bytes of the links that the gate scores.

**0 names.** One more row is learned, `und`, for a language nobody knows. It has every spelling that any language has, and no names. So
it is what the trainer pulls every language toward: the table of all languages together, each counted by its names. A name in a withheld
language is scored with three rows in turn:

- **General:** `und`.
- **Relative:** the row of the language in the table above. Without one, `und`.
- **English:** the row of English, because the readings are in Latin letters.

The general row is scored with plain readings as well, those of the primary fold without the conventions of the language, because
that is what someone gets who passes `und` in place of the language.

**16, 64 and 256 names.** For each withheld language the first items that have a spelling in it, in a hashed order, half people and half
places. The other languages keep all their names. Each size is learned from three draws of items, and the mean of
the three counts. A language with so few names shows few pairs of letters, so it starts with every spelling of the general row. At 64
names one table, of the first draw, has only the spellings that the trainer's usual rule gives, to see whether that start helps.

## What gets scored

The development sample from Wikidata, `2026-12-wikidata`, 2,000 people and 2,000 places. The training names share no spelling with
it, and no last English word of a person. Every table meets the same pairs:

- People and places apart.
- **One side:** one name is in a withheld language and the other is not. **Both sides:** both are in withheld languages of
  one group.
- Up to 200 true pairs for each pair of languages, and one million random pairs for each test.

**Found** is the share of true pairs above the score that 1 in 10,000 random pairs of the same test exceed, and every table sets its own.
So a row that gives strangers high scores pays for it here. Each pair of languages counts alike. Ranges come from drawing whole groups of names
again, 1,000 times, with every cutoff set again. The luck of which items came back is not in them, so the three draws are shown apart.

The ten-line rule, which needs no links, is scored on the same pairs.

A links file has one cutoff for all languages. So the trial also counts how many random pairs of each test pass the cutoff for
review of `links.full`: 242 for people and 238 for places.

## What decides

A group is a line of the table above. "Shown" means that the whole range is on one side.

| Result | What follows |
| --- | --- |
| At 64 names a group is within 5 points of the control, with the whole range above -5, on people and on places and on one side and both | The gate holds for that group. `data/LINKS.md` says that 64 names are enough to add a language like these |
| At 64 names the mean is within 5 points but the range is not | The page says that the gate is not shown for that group |
| At 64 names a group is more than 5 points behind | The gate fails for that group, and the page says whether 256 are enough. If they aren't either, a new language needs more names than anyone writes by hand |
| With 0 names the general row is shown to beat the ten-line rule on one side, on people and on places, in at least 6 of the 7 groups and is shown to be behind in none | The links files get the row `und`. If not, libfold keeps refusing languages that it doesn't know |
| The general row is shown to be behind the relative on one side, on people and on places, in most groups that have one | `docs/matching.md` says to use a relative's row. If not, it says to use `und` |
| English is shown to beat the general row on one side in more tests than the other way round | There is no `und`. The documentation says to pass `en` |
| Plain readings are shown to be behind the language's own in any test on one side | `fold_match_prepare_text` has to take the general row and still read by the language's conventions. If not, passing `und` is enough and the library's code stays as it is |
| With the general row more than 200 of a million random pairs pass a cutoff for review, on one side of any group | `docs/matching.md` says that the cutoffs of the file don't hold for such a language, and by how much |
| At 64 names the start with every spelling is shown to be ahead of the usual rule in any test and behind in none | `learn_files.py` starts a language with few names that way. If not, it keeps the usual rule |

Whatever is added, the scores between the 23 languages stay as they are. That is checked pair by pair and not taken from the
design.

A share is called usable in the documentation only with its number beside it. Nothing here is a promise for a language outside this list.

## What it can't tell

- Wikidata is one source. The plan for new languages asks for a second one, and this trial does not have it.
- The readers of the withheld languages were written by people who looked at names in them. A language without a reader does worse.
- The gate of the links has not been scored yet, and the control has to pass it before the 5 points mean anything outside this trial.

## What it showed

Added after scoring. Everything above this heading is as it was committed before. The full numbers are in the file beside
this one with the ending `.json`.

**This is the repeat of the trial.** A development trial may be repeated, and a review found three faults in the first run:

- **The weights were uneven.** A pair of languages with 200 true names got 40 times as many random pairs as one with 5, so it counted for more in
  the cutoffs and in the rates. In a draw, a pair of languages counted for more when its names came up more often. Now every pair of
  languages counts alike in the true pairs, in the random pairs and in each draw, as in the gate.
- **Some last names were shared.** The 16,866 items of the plan shared nine last English words of people with the sample. The repeat learns from
  the 16,814 items behind the files that the gate scored. They share no last English word of a person with the sample, and no spelling.
- **The control was an older file.** The repeat has the `links.full` that the gate scored, byte for byte, and its cutoffs for review: 240
  for people and 237 for places, not the 242 and 238 of the plan.

`new_languages.py` stops if the names or the control have another hash. All tables were learned again, with the readings that taught
`links.full`, those of commit 32ead0d. The sample, the sizes, the groups and the rules are the same.

**One result differs from the first run:** at 64 names the gate now holds for Thai, which the first run could not show. For East Asia and India one test
misses instead of two. Every other rule has the same consequence as before, and the links files keep the row `und`.

With the row `und` added, the weights of the 23 languages come out bit for bit the same, and none of 2,079,185 pairs of names in them
changes its score. The table with `und` has the weights of the `links.full` that libfold includes.

Share found at 1 wrong in 10,000, in percent. The numbers above the columns are the names that taught each withheld language, and
0 is the general row:

| Group and test | Ten-line rule | 0 names | 16 | 64 | 256 | Control |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| East Asia, people, one side | 32.9 | 71.3 | 82.9 | 85.8 | 86.6 | 87.7 |
| East Asia, people, both sides | 27.5 | 59.5 | 83.1 | 85.1 | 85.4 | 86.2 |
| East Asia, places, one side | 17.7 | 58.6 | 74.7 | 80.5 | 81.8 | 82.6 |
| East Asia, places, both sides | 17.3 | 49.7 | 72.4 | 78.7 | 79.9 | 81.7 |
| India, people, one side | 53.4 | 87.9 | 88.5 | 89.0 | 89.4 | 89.4 |
| India, people, both sides | 55.6 | 88.8 | 89.5 | 90.4 | 92.3 | 93.0 |
| India, places, one side | 30.6 | 86.2 | 86.9 | 87.8 | 88.1 | 88.1 |
| India, places, both sides | 33.1 | 80.9 | 85.2 | 86.3 | 87.5 | 88.5 |
| Greek, people, one side | 52.8 | 90.3 | 91.3 | 91.3 | 91.6 | 91.8 |
| Greek, places, one side | 31.1 | 85.3 | 88.3 | 89.2 | 90.7 | 91.4 |
| Thai, people, one side | 48.4 | 82.6 | 82.9 | 82.8 | 83.0 | 83.4 |
| Thai, places, one side | 25.4 | 77.6 | 80.7 | 83.0 | 84.9 | 84.5 |
| Ukrainian, people, one side | 47.8 | 93.0 | 93.2 | 93.4 | 93.4 | 93.9 |
| Ukrainian, places, one side | 43.5 | 89.1 | 89.1 | 89.5 | 90.9 | 92.1 |
| Vietnamese, people, one side | 47.0 | 82.5 | 82.6 | 82.6 | 83.0 | 83.8 |
| Vietnamese, places, one side | 38.7 | 84.1 | 83.9 | 83.8 | 84.3 | 85.5 |
| Outside, people, one side | 47.6 | 89.0 | 89.0 | 89.0 | 89.0 | 89.1 |
| Outside, people, both sides | 52.9 | 84.3 | 84.6 | 85.1 | 85.5 | 86.4 |
| Outside, places, one side | 40.3 | 85.1 | 85.3 | 85.8 | 86.5 | 88.1 |
| Outside, places, both sides | 28.2 | 75.2 | 75.8 | 76.7 | 78.5 | 81.5 |

Against the control on the same pairs, in points:

| Group and test | 0 names | 16 | 64 | 256 |
| --- | ---: | ---: | ---: | ---: |
| East Asia, people, one side | -16.4 (-21.4 to -13.6) | -4.7 (-6.3 to -3.5) | -1.9 (-2.6 to -1.0) | -1.1 (-1.5 to -0.3) |
| East Asia, people, both sides | -26.7 (-30.7 to -21.9) | -3.1 (-5.4 to -1.2) | -1.1 (-3.2 to 0.5) | -0.7 (-2.1 to 1.0) |
| East Asia, places, one side | -23.9 (-27.7 to -20.3) | -7.9 (-10.7 to -5.5) | -2.1 (-4.5 to -0.2) | -0.8 (-2.6 to 0.8) |
| East Asia, places, both sides | -32.0 (-38.0 to -22.8) | -9.2 (-13.2 to -2.5) | -2.9 (-7.0 to 1.3) | -1.7 (-5.3 to 2.3) |
| India, people, one side | -1.5 (-3.2 to -0.1) | -1.0 (-2.0 to 0.1) | -0.5 (-1.4 to 0.5) | -0.1 (-0.7 to 0.6) |
| India, people, both sides | -4.2 (-8.5 to 4.0) | -3.5 (-7.8 to 3.8) | -2.6 (-5.7 to 2.6) | -0.7 (-3.2 to 4.7) |
| India, places, one side | -1.9 (-4.1 to 0.6) | -1.2 (-3.0 to 1.1) | -0.3 (-2.2 to 1.3) | 0.0 (-0.9 to 1.4) |
| India, places, both sides | -7.6 (-13.0 to -0.2) | -3.3 (-8.0 to 1.1) | -2.1 (-4.4 to 2.1) | -1.0 (-3.8 to 2.8) |
| Greek, people, one side | -1.5 (-2.7 to -0.0) | -0.5 (-1.2 to 0.4) | -0.5 (-1.2 to 0.3) | -0.2 (-0.8 to 0.2) |
| Greek, places, one side | -6.0 (-9.2 to -3.6) | -3.1 (-5.4 to -1.4) | -2.1 (-4.1 to -0.5) | -0.7 (-1.9 to 0.3) |
| Thai, people, one side | -0.8 (-2.5 to 0.7) | -0.5 (-1.5 to 0.5) | -0.6 (-1.8 to 0.5) | -0.4 (-1.0 to 0.5) |
| Thai, places, one side | -6.9 (-12.2 to -1.7) | -3.8 (-8.1 to -0.6) | -1.6 (-4.2 to 1.1) | 0.4 (-1.6 to 2.1) |
| Ukrainian, people, one side | -0.8 (-1.4 to -0.2) | -0.6 (-1.1 to -0.2) | -0.4 (-0.9 to -0.0) | -0.4 (-0.8 to 0.0) |
| Ukrainian, places, one side | -3.0 (-5.1 to -1.4) | -3.0 (-4.9 to -1.5) | -2.6 (-4.1 to -1.1) | -1.2 (-2.8 to -0.2) |
| Vietnamese, people, one side | -1.4 (-3.0 to -0.1) | -1.2 (-2.7 to -0.1) | -1.3 (-2.6 to -0.1) | -0.9 (-1.9 to 0.2) |
| Vietnamese, places, one side | -1.4 (-4.3 to 0.6) | -1.7 (-4.1 to 0.6) | -1.8 (-3.8 to 0.5) | -1.2 (-3.1 to 0.6) |
| Outside, people, one side | -0.1 (-0.9 to 0.5) | -0.1 (-0.8 to 0.5) | -0.1 (-0.7 to 0.4) | -0.1 (-0.6 to 0.4) |
| Outside, people, both sides | -2.1 (-3.7 to -0.8) | -1.8 (-3.1 to -0.8) | -1.3 (-2.5 to -0.4) | -0.9 (-1.7 to -0.1) |
| Outside, places, one side | -3.1 (-4.5 to -1.1) | -2.8 (-4.5 to -1.0) | -2.3 (-3.7 to -0.7) | -1.6 (-2.8 to -0.2) |
| Outside, places, both sides | -6.3 (-8.7 to -3.9) | -5.7 (-7.7 to -3.6) | -4.8 (-6.7 to -2.9) | -3.0 (-4.5 to -1.5) |

What follows, line by line from the table of rules:

- **The gate holds for Greek, Thai, Ukrainian and Vietnamese at 64 names.** The whole range is above -5 in each of their tests.
- **It is not shown for East Asia, India and the languages outside.** In every one of their tests the mean is within 5 points of the control, and the
  furthest is -4.8. But in one test of each group the range reaches past -5, always with both sides in the group: places in East Asia (-7.0), people
  in India (-5.7) and places in the languages outside (-6.7).
- **No group fails it.** At 256 names every range but one is above -5: places with both sides in East Asia reach -5.3.
- **The links files get the row `und`.** On one side it is 34 to 56 points ahead of the ten-line rule, and 31 to 56 over all 20 tests. Every range is
  above zero, in all 7 groups.
- **`und` and not a relative.** The relative is shown to be ahead in one test, by 2.2 points on Ukrainian places. On one side it is shown to be behind by 6 to 7
  points in East Asia and by 1 to 2 in India.
- **`und` and not English.** On one side, English is shown to be ahead in 1 test, by 2.0 points on Vietnamese places. It is shown to be behind in 4: by
  5.5 points on people and 4.6 on places in East Asia, and by 1.6 and 2.2 in India.
- **The library has to read by the language's own conventions.** On one side, plain readings lose 18 to 21 points in East Asia and 5 to 10 in Greek. For India
  and Thai they find nothing at all, because the primary fold leaves those scripts unread. For Ukrainian, Vietnamese and the languages outside no
  difference is shown: it is at most 0.3 points, and every range includes zero.
- **The cutoffs for review hold.** With the general row 17 to 104 of a million random pairs pass on one side, and the rule asked for more than 200. With
  the control it is 39 to 90. With both sides in the group it is up to 190 with the general row, on places in the languages outside (126 to 268), and up to
  126 with the control.
- **A language with few names starts with every spelling.** That is ahead of the usual rule in 13 of 20 tests and shown to be behind in none. On
  places in East Asia it gives 13.4 points (9.4 to 16.9).

### How to read it

- **The results are for groups on one source.** A mean over 13 languages says little about one of them. With 64 names Portuguese places are 5.1 points behind
  the control on one side, and Italian ones 8.2 with both sides. The rules look at groups, so nothing follows from that, but 64 names are no promise for
  any one language.
- **What a stand-in finds depends on the language.** For the groups in Latin or Cyrillic letters the general row is on average 0 to 3 points behind links
  that learned them, when the other name is in a language they know. Portuguese places are the furthest, by 5.4. For Chinese it finds 44 percent of the places where the control finds 76.
- **The first names help most where the general row is weak.** In East Asia 16 names make up two thirds of what is missing or more. For the
  languages outside, 64 names add at most 1.5 points.
- **Luck matters with few names.** Three draws of 16 names lie up to 6.3 points apart, of 64 names up to 2.6 and of 256 up to 3.4.
- **The control has met these names' neighbours.** All of this is Wikidata, on both ends. A second source is still missing, as the plan for new languages asks.

### The small file

The plan did not ask for this. The `links.small` that libfold includes was scored on the languages outside with one side in them. It
finds 88.8 percent of the people and 84.3 of the places, where `links.full` finds 89.0 and 85.1. It has no control of its own. With `und` the file is
4 percent larger, and none of the 2,079,185 pairs in the 23 languages changes its score there either.

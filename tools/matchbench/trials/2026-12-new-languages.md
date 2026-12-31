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

The control has the bytes of the links behind the gate as they were when this was written. With the row `und` added, the weights of the
23 languages come out bit for bit the same, and none of 2,079,318 pairs of names in them changes its score.

Share found at 1 wrong in 10,000, in percent. The numbers above the columns are the names that taught each withheld language, and
0 is the general row:

| Group and test | Ten-line rule | 0 names | 16 | 64 | 256 | Control |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| East Asia, people, one side | 32.9 | 71.2 | 82.8 | 85.8 | 86.5 | 87.6 |
| East Asia, people, both sides | 27.5 | 59.5 | 82.7 | 85.0 | 85.4 | 86.2 |
| East Asia, places, one side | 17.7 | 57.7 | 73.3 | 78.9 | 81.0 | 82.2 |
| East Asia, places, both sides | 17.3 | 49.7 | 72.7 | 78.6 | 79.8 | 82.0 |
| India, people, one side | 53.4 | 87.9 | 88.8 | 89.5 | 89.8 | 89.9 |
| India, people, both sides | 55.6 | 88.8 | 89.3 | 90.7 | 92.5 | 93.0 |
| India, places, one side | 30.6 | 86.6 | 87.4 | 88.2 | 89.0 | 88.9 |
| India, places, both sides | 33.1 | 80.9 | 84.3 | 86.5 | 86.9 | 88.3 |
| Greek, people, one side | 52.8 | 89.9 | 90.7 | 91.0 | 91.0 | 91.6 |
| Greek, places, one side | 31.1 | 84.9 | 87.8 | 89.0 | 90.6 | 91.4 |
| Thai, people, one side | 48.4 | 83.4 | 83.5 | 83.6 | 83.6 | 83.7 |
| Thai, places, one side | 25.4 | 76.4 | 79.2 | 82.3 | 83.4 | 83.7 |
| Ukrainian, people, one side | 58.5 | 93.2 | 93.3 | 93.4 | 93.6 | 93.9 |
| Ukrainian, places, one side | 43.5 | 89.1 | 89.5 | 89.8 | 90.9 | 91.8 |
| Vietnamese, people, one side | 35.4 | 82.3 | 82.5 | 82.5 | 82.9 | 83.6 |
| Vietnamese, places, one side | 38.7 | 84.5 | 84.4 | 84.3 | 85.1 | 86.0 |
| Outside, people, one side | 47.6 | 87.8 | 88.0 | 88.2 | 88.5 | 88.7 |
| Outside, people, both sides | 52.9 | 85.1 | 85.1 | 85.4 | 85.8 | 86.3 |
| Outside, places, one side | 40.3 | 85.5 | 85.5 | 86.0 | 86.8 | 88.0 |
| Outside, places, both sides | 28.2 | 76.8 | 77.4 | 78.3 | 79.6 | 82.2 |

Against the control on the same pairs, in points:

| Group and test | 0 names | 16 | 64 | 256 |
| --- | ---: | ---: | ---: | ---: |
| East Asia, people, one side | -16.4 (-18.8 to -13.3) | -4.8 (-6.2 to -3.5) | -1.8 (-2.9 to -1.0) | -1.1 (-1.8 to -0.5) |
| East Asia, people, both sides | -26.7 (-30.9 to -21.9) | -3.4 (-5.7 to -1.6) | -1.2 (-3.1 to 0.3) | -0.8 (-2.1 to 1.0) |
| East Asia, places, one side | -24.5 (-28.8 to -19.8) | -8.9 (-11.8 to -5.5) | -3.2 (-5.8 to -0.6) | -1.2 (-3.1 to 1.1) |
| East Asia, places, both sides | -32.3 (-38.5 to -22.9) | -9.3 (-13.5 to -2.7) | -3.4 (-7.1 to 1.0) | -2.2 (-5.1 to 2.0) |
| India, people, one side | -2.0 (-3.4 to -0.6) | -1.1 (-2.2 to -0.1) | -0.4 (-1.2 to 0.3) | -0.1 (-0.6 to 0.6) |
| India, people, both sides | -4.2 (-8.5 to 4.8) | -3.8 (-7.5 to 4.6) | -2.3 (-5.9 to 4.6) | -0.6 (-2.7 to 6.1) |
| India, places, one side | -2.3 (-4.8 to 0.0) | -1.5 (-3.3 to 0.5) | -0.7 (-2.1 to 1.1) | 0.1 (-1.2 to 1.4) |
| India, places, both sides | -7.4 (-12.6 to -0.2) | -4.1 (-8.2 to 0.6) | -1.9 (-5.1 to 1.6) | -1.4 (-3.9 to 2.7) |
| Greek, people, one side | -1.7 (-3.2 to -0.3) | -0.9 (-1.8 to 0.0) | -0.6 (-1.4 to 0.1) | -0.6 (-0.9 to 0.1) |
| Greek, places, one side | -6.5 (-9.0 to -3.6) | -3.6 (-5.6 to -1.6) | -2.3 (-3.8 to -0.5) | -0.8 (-1.7 to 0.3) |
| Thai, people, one side | -0.3 (-1.8 to 1.2) | -0.1 (-0.9 to 0.8) | -0.1 (-0.9 to 0.7) | 0.0 (-0.6 to 0.8) |
| Thai, places, one side | -7.3 (-12.5 to -2.2) | -4.5 (-8.2 to -1.1) | -1.4 (-5.8 to 0.7) | -0.3 (-2.1 to 1.8) |
| Ukrainian, people, one side | -0.6 (-1.4 to -0.2) | -0.5 (-1.3 to -0.1) | -0.5 (-1.1 to -0.1) | -0.2 (-0.8 to 0.0) |
| Ukrainian, places, one side | -2.7 (-4.7 to -1.0) | -2.3 (-4.6 to -0.9) | -1.9 (-3.6 to -0.7) | -0.8 (-2.4 to 0.0) |
| Vietnamese, people, one side | -1.2 (-3.0 to -0.1) | -1.1 (-2.8 to -0.1) | -1.1 (-2.5 to -0.1) | -0.7 (-1.9 to 0.4) |
| Vietnamese, places, one side | -1.5 (-3.7 to 0.3) | -1.6 (-3.6 to 0.1) | -1.7 (-3.5 to 0.1) | -0.9 (-2.6 to 0.5) |
| Outside, people, one side | -0.9 (-1.6 to 0.1) | -0.7 (-1.3 to 0.2) | -0.5 (-1.1 to 0.2) | -0.2 (-0.9 to 0.3) |
| Outside, people, both sides | -1.2 (-3.0 to -0.5) | -1.2 (-2.6 to -0.5) | -0.9 (-2.1 to -0.3) | -0.5 (-1.4 to 0.0) |
| Outside, places, one side | -2.5 (-4.5 to -1.3) | -2.5 (-4.2 to -1.3) | -2.0 (-3.4 to -1.0) | -1.2 (-2.3 to -0.4) |
| Outside, places, both sides | -5.4 (-7.9 to -3.2) | -4.8 (-7.1 to -3.0) | -3.8 (-5.9 to -2.4) | -2.6 (-4.1 to -1.3) |

What follows, line by line from the table of rules:

- **The gate holds for Greek, Ukrainian and Vietnamese at 64 names.** The whole range is above -5 in each of their tests.
- **It is not shown for East Asia, India, Thai and the languages outside.** In every one of their tests the mean is within 5 points of the
  control, and the furthest is -3.8. But in one or two tests of each group the range reaches past -5. East Asia misses on places, India on both
  sides, Thai on places and the languages outside on places with both sides.
- **No group fails it.** At 256 names every range but one is above -5: places with both sides in East Asia reach -5.1.
- **The links files get the row `und`.** It is 22 to 56 points ahead of the ten-line rule, with every range above zero, in all 7 groups.
- **`und` and not a relative.** The relative is shown to be ahead for Ukrainian alone, by 0.5 points on people and 1.9 on places. In
  East Asia it is 4 to 6 points behind.
- **`und` and not English.** On one side, English is shown to be ahead in 2 tests, both on places: 2.0 points for Vietnamese and 1.4 for
  the languages outside. It is shown to be behind in 2, by 5.2 points on people and 4.0 on places in East Asia. That is even, so English does not win.
- **The library has to read by the language's own conventions.** Plain readings lose 17 to 22 points in East Asia and 5 to 8 in Greek. For India
  and Thai they find nothing at all, because the primary fold leaves those scripts unread. For the languages outside there is no
  difference.
- **The cutoffs for review hold.** With the general row 20 to 108 of a million random pairs pass on one side and up to 137 on both, and the
  rule asked for more than 200. With the control it is 35 to 93 and up to 128.
- **A language with few names starts with every spelling.** That is ahead of the usual rule in 11 of 20 tests and behind in none. On
  places in East Asia it gives 13.3 points (8.4 to 16.7).

### How to read it

- **What a stand-in finds depends on the language.** For languages in Latin or Cyrillic letters the general row is on average within 3 points of links
  that learned them, when the other name is in a language they know. Portuguese places are the furthest, by 4.8. For Chinese it finds 44 percent of the places where the control finds 76.
- **The first names help most where the general row is weak.** In East Asia 16 names make up more than half of what is missing. For the
  languages outside, 64 names add half a point.
- **Luck matters with 16 names.** Three draws of names lie up to 6.7 points apart, and at 64 names up to 3.1.
- **The control has met these names' neighbours.** All of this is Wikidata, on both ends. A second source is still missing, as the plan for new languages asks.

### The small file

The plan did not ask for this. `links.small` with `und` was scored once, after everything above, for the languages outside with one side in them. It
finds 87.5 percent of the people and 83.8 of the places, where `links.full` finds 87.8 and 85.5. It has no control of its own. The file grows by 4
percent, and none of the 2,079,318 pairs in the 23 languages changes its score there either.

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

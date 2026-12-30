# Development trial: readings of Japanese names of people

Written before any changed reading was scored. This is a development run on names that may be looked at. It is not a blind
sample and decides no gate.

## What it asks

Sudachi's dictionary finds many more Japanese names of people than libfold does. How much of that comes from family and given names
that libfold does not list, and what does listing them cost?

## Where the misses come from

Before any change, on the 4,778 Japanese people in the five development folds of [the match test](../README.md), 52.8 percent have a
reading that equals what someone would type for the name, long vowels aside. The rest have 3.5 readings on average as well, but none is right. For the 4,529 names
in kanji alone:

| Family name | Given name | Names | A right reading |
| --- | --- | ---: | ---: |
| Listed | Listed | 2,098 | 78 percent |
| Listed | Not listed | 1,078 | 42 percent |
| Not listed | Listed | 896 | 27 percent |
| Not listed | Not listed | 457 | 8 percent |

Listed means that some division of the name has that part in `ja/names.tsv`. The reader puts a name together from two listed parts, or
from one listed part and the usual sounds of each kanji in the other. With no listed part it reads the kanji as ordinary words.

## The source

Wikidata, public domain (CC0): people with a Japanese label in the property for a name in kana. Family and given names are counted over these
people, and only the counted parts go into the tables, never a person. These people take no part:

- everyone in the half of the items that `wikidata.py` keeps out of every draw, for a later sealed sample
- everyone in the sealed sample drawn from Wikidata
- everyone whose whole spelling is among the Japanese people of the archives, in any fold

So a name that is scored never taught the tables its own reading. It can share a family name or a given name with people who did.

## What gets tried

1. **Listed parts.** A part goes in when at least N people have it, with its commonest reading, and with its second one when at
   least a fifth of them have that. N is the largest of 2, 3, 5 and 10 whose share of right readings is within one point of
   N = 2. The new parts only count inside a whole name, so they are no words of their own in other text.
2. **は in a name.** After a listed family name, は at the start of a listed given name in kana is `ha`, not the particle `wa`.
3. **Two unlisted parts.** Usual sounds for both parts, only if at least 5 percent of the names still have no listed part after step 1.

## What gets measured

- the share of the 4,778 names with a right reading, and how many readings a name has
- the share found at 1 wrong in 10,000 by `run.py` with links learned anew, on Japanese people, and on people and places with a
  Japanese or a Chinese side
- the same for the 4,755 Japanese words and the 5,000 Chinese words in development, which are other text in the same letters
- the size of the default tables

The Japanese people of the sample from Wikidata serve as a second set once that sample is on `main`. They are scored after everything
else is settled.

## What each result will change

| Result | What follows |
| --- | --- |
| Step 1 adds fewer than 10 points of right readings | The lists stay out, and the page says so |
| A row of `tests/fold_cases.tsv` changes | The change is taken back unless the old row is wrong by a source that the commit names |
| Right readings of Japanese or Chinese words fall by more than 0.1 points | The step that does it is narrowed or taken back |
| Japanese people, or people or places with a Japanese or Chinese side, are found less often than before with the whole 95% range below zero | The same |
| The default tables grow by more than 10 percent | The next larger N is taken |
| The second set gains less than half of what development gains | The page says that the repair carries over badly, and no number from development is quoted alone |
| Any other result | Nothing. It is reported as it is |

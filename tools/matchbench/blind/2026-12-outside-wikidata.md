# Sealed sample, outside Wikidata

Written before the sample was scored. The scores are in the file beside this one with the ending `.json`,
which `run.py --blind` refuses to write twice.

## What it holds

A fifth of the names, words and titles in the archives of `sources.json`, picked by a hash of the item name.
None was scored, listed or sorted by score while the links, the costs or the Thai reading were made. A few dozen spellings
from the raw archives were printed when the collector was written, to see their format, and some may belong here.
Two of the archives, `iso-codes` and `sword`, gave nothing to development, so most places and all book titles come from a
source this work has not learned from.

This is the half of the stage 1 sample from outside Wikidata. The half from Wikidata is still to be drawn, because the
machine that built the test could not reach it. It will be a sample of its own with its own page like this one.

## What gets scored

Every method in `run.py`, once, on the kinds `person`, `place`, `word`, `title`, `Chinese word`, `Chinese title`,
`Japanese word` and `Japanese person`. Links are learned from all five development folds. The share found is read at
100 wrong in 1,000,000 random pairs. Each method also keeps the cutoff that the development test gave it, and the wrong pairs
above that cutoff are counted against the 100 allowed.

## What each result will change

| Result | What follows |
| --- | --- |
| `libfold-links` loses to `anyascii-links` on people or places, with the whole 95% range below zero | The claim that charging readings repairs the deficits is withdrawn, and stage 1 stays open |
| One language loses on places with its whole range below zero | That language goes back on the list of weak ones, with no claim that its deficit is repaired |
| `libfold-links` does not beat `libfold-uncharged` on places | The charge is reported as unproven and is not recommended for stage 3 |
| Thai does not beat `icu-links` on places | `thai-written` stays opt-in and its gain is described as seen in development only |
| More than 200 wrong pairs above a cutoff fixed beforehand, where 100 are allowed | The page says that cutoffs do not carry over to new sources, and no rate is promised |
| Any other result | Nothing. It is reported as it is |

Some 35 languages are compared, so about one can fall outside its range by chance. The rule for one language still holds.

No reading, link, cost or cutoff will be changed to improve a score on this sample. After it is scored it can serve for
development, never again as a blind test.

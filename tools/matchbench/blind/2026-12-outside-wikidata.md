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

## What it showed

Added after the sample was scored. Everything above this heading is as it was committed before.

Share found at 100 wrong in 1,000,000 random pairs, in percent, and libfold's gain in points with its 95% range:

| | People | Places | Elements | Book titles |
| --- | ---: | ---: | ---: | ---: |
| `anyascii-links` | 81.1 | 84.1 | 75.9 | 22.8 |
| `icu-links` | 80.1 | 84.1 | 75.2 | 21.7 |
| `uroman-links` | 82.7 | 84.3 | 75.4 | 23.8 |
| `libfold-uncharged` | 83.5 | 84.6 | 76.9 | 24.0 |
| `libfold-links` | 82.9 | 85.7 | 77.1 | 23.5 |
| Gain over `anyascii-links` | 1.8 (-0.2 to 3.3) | 1.5 (1.2 to 1.9) | 1.2 (0.0 to 2.4) | 0.7 (-0.3 to 1.6) |
| Gain over `libfold-uncharged` | -0.6 (-2.2 to 0.6) | 1.1 (0.8 to 1.3) | 0.3 (-0.6 to 1.1) | -0.5 (-1.0 to 0.1) |

What follows from the table of rules, line by line:

- **People and places:** libfold does not lose to AnyAscii on either. The lead on people could still be chance.
- **Single languages:** none of 36 on places or 17 on people falls behind AnyAscii.
- **Charging readings:** `libfold-links` beats `libfold-uncharged` on places. That row also has the languages' own conventions
  and the Thai reading, so the charge alone earns only part of the gain. On people it earns nothing.
- **Thai:** 89.5 percent of places, against 86.9 for ICU and 76.3 for AnyAscii. The lead over ICU is 2.6 points (1.0 to 4.0).
- **Cutoffs fixed beforehand:** 91 wrong on people and 76 on places, where 99 were allowed. Every kind stays under 200 but one.
  Chinese titles gave 549. So cutoffs do not carry over to every source, and no rate is promised.

Chinese titles also have libfold behind AnyAscii, 95.8 to 99.2 percent. With 118 titles there are only 13,806 different random
pairs, each drawn some 70 times. Two pairs decide the result: 砌长城 and 码长城, two ways to say "play mahjong" that differ in
one syllable. libfold reads 长城 rightly as `changcheng` and sees the likeness. AnyAscii reads `zhangcheng` and misses it. They
also show that this kind is loose: it takes any entry whose meaning mentions a play, a novel or a film. A kind this small can't
be read at 1 wrong in 10,000. The next sample needs more titles, and real ones.

Book titles are found by no method, because most languages translate them.

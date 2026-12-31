# The gate for links learned from more names

Written before a name of the gate was fetched at its revision, read or scored. The names are scored once, by `gate.py --score`, which
writes the file beside this one with the ending `.json` and refuses to write it twice.

## What it decides

Whether libfold's matcher, with links that have never met these names, finds more true pairs than the same comparison with AnyAscii's
spelling and than a simple rule, when 1 in 10,000 random pairs may pass by mistake. The links files stay out of the repository until this gate is
passed. The goal does not move: a tie is not a lead.

## What is fixed beforehand

- **The tables.** [A development trial](../trials/2026-12-gate-links.md) learned them and fitted their cutoffs. The file beside this
  page with the ending `.fixed.json` has the SHA-256 of both links files and of both AnyAscii tables, and the cutoffs. `gate.py` refuses any other
  table. All four were learned from the same 8,433 people and 8,433 places.
- **The names.** [The list](2026-12-links-gate.items) has 8,397 people and 3,200 places from Wikidata, each with its revision. They come from the
  half of all items that no other work has touched. `gate.py --fetch` gets the spellings from exactly these revisions and adds
  their hash to the `.fixed.json`. That is committed before anything is scored. If a revision is gone by then, the item is left out, and the outcome says how many.
- **The code.** `gate.py --rehearse` runs every step on the sample from Wikidata that was scored before. Nothing in the
  scoring changes after this page is on `main`. If the program fails before it shows a score, only the failure is repaired, and the outcome
  says so.

## What is left out of the score

A program does this and prints only how many:

- Items that share a whole spelling in one language with a name that the links learned from, and people whose English name ends in the same word as
  that of a person there. Training was kept apart from the gate already, but by the spellings of the query service, and a few of those
  differ from the ones at the revisions by a letter that can't be seen.
- Names that state a number, languages that the links or the match test lack, and spellings that a reader turns into more than 40 letters, as in every
  trial before.

By the spellings of the query service this leaves **8,195 people and 3,200 places** in these numbers of spellings, before the ones that are too long go:

| Language | People | Places |
| --- | ---: | ---: |
| Telugu | 498 | 300 |
| Tamil | 584 | 344 |
| Georgian | 1,163 | 507 |
| Thai | 1,179 | 333 |
| Hindi | 1,285 | 603 |
| Lithuanian | 1,289 | 1,195 |
| Bengali | 1,320 | 354 |
| Vietnamese | 2,115 | 2,338 |
| Armenian | 2,467 | 778 |
| Greek | 2,516 | 966 |
| Hebrew | 3,852 | 579 |
| Korean | 4,604 | 674 |
| Turkish | 4,736 | 2,285 |
| Ukrainian | 5,429 | 2,516 |
| Arabic | 5,609 | 1,267 |
| Persian | 5,925 | 1,889 |
| Chinese | 6,178 | 2,752 |
| Japanese | 6,259 | 1,407 |
| Polish | 6,471 | 2,875 |
| Russian | 7,165 | 2,096 |
| German | 7,925 | 2,966 |
| English | 7,986 | 3,196 |
| French | 8,025 | 3,158 |

The floors of 500 people and 300 places were counted before names with a number went out, so Telugu has 2 people too few. That
changes nothing. If a language has less than 90 percent of its floor once the names have been fetched, nothing is scored until this page says what
happens to it.

865 of the people and 52 of the places share a spelling or a last word with the sample that the cutoffs were fitted on. No table learned from that
sample, so they stay.

## What gets scored

- **Pairs.** Every true pair of two languages that spell the item differently, about 490,000 of people and 160,000 of places, and 5 million
  random pairs of each kind.
- **Methods.** `links.full` and `links.small` with the library, `anyplain` and `anysmall` with the reference's scorer, and two simple rules:
  the ten lines of the match test and the keys of libfold 0.3.0.
- **Share found.** Each method gets the cutoff that 1 in 10,000 of the random pairs exceed. Each pair of languages counts alike.
- **Ranges.** Whole groups of names are drawn again 1,000 times, and every draw sets every cutoff again. The range holds 95 percent
  of the draws.
- **At the fixed cutoffs** of the links files: how many random pairs and look-alikes pass, and how many true pairs.

## What each result will change

`links.full` **passes the gate if all four lines hold, on people and on places alike:**

1. It leads `anyplain`, with the whole range above zero.
2. It leads `anysmall`, with the whole range above zero.
3. It leads the simple rule that finds more by 5 points or more, with the whole range at 5 or above.
4. No name of the gate was seen or scored before, and every hash is the fixed one.

| Result | What follows |
| --- | --- |
| `links.full` passes | A pull request proposes the links file for the repository, with the numbers of this gate in `data/LINKS.md` |
| It ties with an AnyAscii table on people or on places | The gate is not passed, however large the other lead. The file stays out, and the page on more names and the README say that the lead does not hold on fresh names |
| It falls behind one of them, with the whole range below zero | The same, and the design of the matcher is open again before anything more is learned |
| `links.small` meets the same four lines | The pull request proposes it too. If it doesn't, it stays out, even if it leads the AnyAscii table of its own size. The outcome shows that lead as well |
| `links.full` passes, but a language is behind `anyplain` with its whole range below zero | It passes, and `docs/matching.md` names the language as a weak one. With 46 comparisons one or two can fall there by chance |
| `links.full` passes, but the lead over `anyplain` is no longer above zero without one of the languages | It passes, and `docs/matching.md` says that the lead rests on that language |
| More than 200 of a million random pairs pass a review cutoff, or more than 2 in 1,000 look-alikes a match cutoff | The cutoff did not carry over. The file is not proposed until a new one is fitted and tested on other names |
| The upper end of the range of random pairs above a review cutoff is at most 100 of a million | It is the first fresh sample that holds the rate. A rate is promised only after a second one in a row |

A gate that is not passed is not scored again with other settings. Its names become development names, and the next attempt
needs a new list from the same half, drawn further along the hashed order.

## What to expect

A guess from the rehearsal, whose 1,953 people and 2,000 places are development names. With every true pair `links.full` leads `anyplain` by 0.9 points (0.5 to
1.6) on people and 3.8 (2.8 to 5.0) on places, and the better simple rule by 37 and 43. Four times the people should leave a range about half as
wide. `links.small` ties with `anyplain` on people there, 0.4 (-0.1 to 1.1), so it may well fail.

# A search box for names and titles

A recipe to copy into your program. It uses `fold_tokens` as it is and
adds only simple rules. With a [links file](../../data/LINKS.md) it also finds names
that only sound alike. [search.py](search.py) keeps the index in SQLite FTS5.
[search.js](search.js) keeps it in the memory of a page. Both return the same
results in the same order. Letters newer than the Unicode data of Python or the browser are the exception: the two can
disagree on which small letter belongs to a capital, in a title as written and in what sounds alike.

```sh
make search-example
examples/search/search.py 'dark side' sakamoto Шостакович
python3 -m http.server   # Then open http://localhost:8000/examples/search/
```

`search.py` needs Python 3.10 or later with FTS5. The page needs Clang and
`llvm-ar` to build its WebAssembly module. To search your own list, pass
`--file` with a title on each line and any other spellings after tabs, as in
[names.tsv](names.tsv).

## What it does

1. **Index every reading.** Each title is stored with all the words
   `fold_tokens` gives it, the primary fold apart from the other readings.
2. **Join words on both sides.** `dark side` also looks for `darkside`, and
   The Dark Side is also stored as `darkside`. The breaks between typed words are
   dropped in every combination up to five words. Past that, one break
   or all of them are dropped.
3. **Spell typed text one usual way for each language.** 東京 also looks for
   `tokyo` and `dongjing`, so it finds a title written Tokyo. The list is `USUAL`.
4. **Keep supplied spellings in a field of their own.** Köln can carry
   Cologne, which no rule would reach.
5. **Put whole titles first.** The order is a title as written, a title by one of its
   spellings, whole words, then an unfinished last word. Typed text in its primary fold
   comes before its other spellings. Shorter titles come first among equals.

Each hit says how it matched. `title` and `spelling` are whole titles. `words` and
`unfinished` are parts, and say nothing about the rest of the title.

## Names that sound alike

A title spelled for another language often shares no word with what was typed. With a
[links file](../../data/LINKS.md) the search has a second step, which finds Дмитрий Шостакович
for Chostakovitch and for ショスタコーヴィチ:

```sh
examples/search/search.py Chostakovitch ショスタコーヴィチ
```

Both programs use `data/links/links.small`, which has 127 KB. Without a links file they do the first
step only.

These hits come after all others and never move one. They say `sounds like` and carry the score
of [the matcher](../../docs/matching.md). Show them as a guess. The score orders them and is not a percentage.

1. **Compare whole titles, supplied spellings and single words.** Chostakovitch sounds like one word
   of Дмитрий Шостакович.
2. **Choose the language by the script.** Neither the typed text nor the title says which language it is
   in. Latin letters are taken for English and Cyrillic ones for Russian. Han letters are tried in
   Chinese and Japanese, Arabic ones in Arabic and Persian. The list is `SPOKEN`.
3. **Compare only the nearest 1,000 names.** They share the most pairs of neighbouring consonants
   with the typed text, after similar ones such as b and v are taken for one.
4. **Ask for more in a longer list.** Among more names, more of them sound like the typed one by chance. The
   cutoff for review in the links file serves up to 1,000 names, and each doubling adds 32 to it.

Trying Latin letters in all seven languages of the links instead of English alone found one city in a hundred more
and offered more wrong ones, for seven times the comparisons. Knowing the true languages found no more than the
script did. Of the right names that score above 300, the nearest 1,000 hold about 98 percent in a list of 8,000 and
90 percent in one of 100,000. These numbers come from the development part described below.

Preparing and comparing a name takes about 28 microseconds, so a program can compare all of 3,000 names in 100 ms.
If it keeps the names prepared, a comparison takes about 8 microseconds and the limit is nearer to 12,000, but each
name then takes about 4 KB of memory.

## What to decide yourself

Popularity, permissions and storage belong to your program. Sort by
your own measure in place of `size` if you have one. The index
remembers the signature of the library and the Unicode version of Python, and refuses to open with another, or with
links when it was made without them. Build it again from the titles then.

`unchecked` counts records outside the hits with more spellings than libfold lists. A
search can miss one of them, so look at their titles in some other way.
Typed words can also match in any order, apart from each other and in different spellings
of a record, so New Apple finds New York with the supplied spelling Big Apple. One word
of a title can answer two typed ones. Check a phrase in the [token graph](../../docs/search.md#words-and-their-places).

## How well it works

Percent of searches with the right title first, on names from Unicode
CLDR 49.1.0 in 30 languages. An index holds about 4,000 titles of one language.
**SQLite alone** is `unicode61` without accents. **Flat list** is the
[plain FTS5 index](../../docs/search.md#sqlite-fts5) of `fold_tokens`. **With links** adds the names
that sound alike, from `links.small`. It was measured on the cities only.

| Search | Searches | SQLite alone | Flat list | Recipe | With links |
| --- | ---: | ---: | ---: | ---: | ---: |
| Whole title, as written | 1,800 | 98.9 | 99.3 | 100.0 | |
| Whole title without accents | 660 | 99.4 | 99.4 | 100.0 | |
| Whole title, one space left out | 1,668 | 13.4 | 5.0 | 100.0 | |
| Whole title, one space too many | 1,490 | 0.0 | 8.7 | 100.0 | |
| Whole title, last word unfinished | 1,769 | 82.1 | 83.9 | 84.1 | |
| Two words from inside a title | 1,623 | 88.2 | 92.2 | 92.4 | |
| The same in the other order | 1,623 | 87.7 | 92.2 | 92.2 | |
| The same, the space left out | 1,623 | 8.2 | 2.3 | 97.6 | |
| The same, one space too many | 1,213 | 0.0 | 0.0 | 93.6 | |
| City typed in English, title in another language | 1,673 | 23.3 | 28.2 | 28.2 | 59.9 |
| City typed in another language, title in English | 600 | 22.2 | 26.2 | 29.3 | 72.5 |
| City in two languages, neither English | 1,740 | 7.0 | 14.0 | 19.0 | 71.9 |
| The same, with the English name supplied | 1,740 | 11.2 | 18.6 | 23.9 | 76.4 |

For an unfinished word or two words from inside a title, the right title was among the first ten in
at least 99.4 percent of all searches. For cities, a different
title came first in 0.5 percent of searches or fewer, and in 1.5 percent or fewer with links. Nearly all of the
rest found nothing.

Three more counts show what links do in longer titles and when the city is not there:

| Search with links | Searches | Result |
| --- | ---: | --- |
| City in two languages, followed by an emoji name in the title | 1,740 | 64.0 percent right first, 18.7 without links |
| City that is not in the list of 4,000 titles | 3,473 | 2.2 percent get a wrong offer by sound |
| City taken out of a list of 7,981 city names in 30 languages | 500 | 5.4 percent get a wrong offer by sound |

Leaving out one rule at a time shows what each is for. Without joined
title words, two words with the space left out fall from 97.6 to 11.0. Without joined typed
words, a space too many falls from 93.6 to 8.7. Without the usual
spelling, cities fall from 29.3 to 26.3 and from 19.0 to 14.1. Without
whole titles first, a title as written falls from 100.0 to 99.3.

An index of 100,000 titles in SQLite takes 42 MB for 2.3 MB of text, and 72 MB with links. In two runs on a
shared four-core machine it took 11 and 16 seconds to build. Half of the searches
took less than 2 ms and the slowest 23 ms. Links add the most time where the first step
finds fewer titles than were asked for. These are milliseconds of processor time for a typed city, on another
machine that was busy with other work:

| | 4,000 titles, half within | 95 percent within | 100,000 titles, half within | 95 percent within |
| --- | ---: | ---: | ---: | ---: |
| SQLite | 0.5 | 1.8 | 0.8 | 3.3 |
| SQLite, with links | 43 | 59 | 110 | 158 |
| Browser code in Node, with links | 22 | 42 | 98 | 132 |

The WebAssembly module is 3.2 MB, or 1.2 MB compressed. `links.small` is 0.1 MB.

To repeat this, get the two packages from npm. They are under the
Unicode license and stay out of this repository.

```sh
npm pack cldr-dates-full@49.1.0 cldr-annotations-full@49.1.0
examples/search/measure.py . --part reserved --sample 60
examples/search/measure.py . --part reserved --sample 60 --cities --links data/links/links.small
examples/search/measure.py . --speed --links data/links/links.small
```

The numbers come from items left out while the recipe was adjusted, scored
once. They can't serve as a blind test again. The column with links is no blind test at all: the same items had been
scored for the other columns, and the links were learned from names on Wikidata that can include these cities.
Rules made the typing mistakes, not people, and the titles are emoji names. City names include translations and
old names, such as 사이공 (Saigon) for Ho Chi Minh City, which no spelling rule can match.

## What it misses

This is the list without links. In a short list, links find some of the later ones too: among the names
in `names.tsv`, Copenhagen finds København and New York City finds New York.

- **Another language's spelling of a sound.** With links, many short names are still missed,
  because a few letters are little evidence. Among 4,000 titles Kijev does not find Kiev.
- **One word of a title written without spaces**, by its sound, with links too. Sakamotto does not find 坂本龍一.
- **Sounds of other scripts.** Those outside `SPOKEN` are read as if they were English.
- **Names that are translated or replaced**, unless you supply them: Copenhagen for København.
- **Typing mistakes.** `sakamto` finds nothing.
- **A word of more than 32 KB.** SQLite keeps only its beginning, and the browser version all of it.
- **A word too many.** Every typed word has to match, so New York City does not find New York.
- **Three or more words run together inside a title**, as in `sideofthemoon`.
  A whole title or its beginning works.
- **Letters written as signs.** P!nk needs Pink as a supplied spelling. A title made of signs, such as !!!, is
  found as written, but a supplied spelling made of signs is not.
- **Which language Han letters are in.** 東京 is spelled the Japanese and the Chinese way, and
  a wrong one can find another title.

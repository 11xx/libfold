# A search box for names and titles

A recipe to copy into your program. It uses `fold_tokens` as it is and
adds only simple rules, so it shows what libfold can do before it has a
matcher of its own. [search.py](search.py) keeps the index in SQLite FTS5.
[search.js](search.js) keeps it in the memory of a page. Both return the same
results in the same order.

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

## What to decide yourself

Popularity, permissions and storage belong to your program. Sort by
your own measure in place of `size` if you have one. The index
remembers the signature of the library and refuses to open with another.
Build it again from the titles then.

`unchecked` counts records outside the hits with more spellings than libfold lists. A
search can miss one of them, so look at their titles in some other way.
Typed words can also match in any order and apart from each other. Check a phrase in the
[token graph](../../docs/search.md#words-and-their-places).

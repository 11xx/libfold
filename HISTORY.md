# How libfold grew out of music search

## From slugs to names

In April 2026, `org-stable-ids` made slugs in Emacs Lisp. Stripping combining
marks took care of accents. A lookup table handled Latin ligatures and
special letters, along with Greek and Cyrillic.

In June, `muzaiten` used those mappings to search a music library. Its C++
engine added Japanese kana and a small kanji dictionary. A search result
also had to show where the match fell in the artist's name. A single letter
such as ß can become `ss`, so the engine kept a map from each output character
back to its source.

`picard-foldinitial` ported those rules to Python so that sorting music into
directories by initial would agree with searching for it.

## Why readings stay separate

A listener might type either `toukyou` or `tokyo` for 東京. Choosing a single
romanization loses a match. Joining the spellings end to end invents others,
such as `outo` across the join in `toukyoutokyo`.

By September, `muzaiten` kept a primary fold for substring search and emitted
alternate readings separately for indexing. That let search consider word
context without requiring the person typing a query to pick a language.
For example, splitting 音樂觀 after 音 or after 音樂 gives different readings
of 樂. libfold keeps both `yinleguan` and `yinyueguan`.

The rules grew into [editable tables](docs/editing.md) and a shared set of
[examples](tests/fold_cases.tsv). Keeping the readings in plain text made
it possible to correct a name without changing the engine.

## One engine for native code and WebAssembly

In October, a second application needed the same results on native systems
and WebAssembly. The [binary table format](data/FORMAT.md) let both targets
read the same data directly from memory. Including Unicode normalization
in those tables also kept it in step with the folding rules on each platform.

By December, fixes to Korean pronunciation and Chinese word boundaries
had reached some implementations but missed others. libfold brought the
rules into a freestanding C11 library so applications could share the code
as well as the tables.

Tests on a retrieval corpus exposed a gap in full-text search for scripts
written without spaces. A substring search can find `fei` inside `wangfei`,
but a word index containing only `wangfei` misses that query. For SQLite
FTS5, libfold can turn 王菲 into separate tokens for the characters, the
syllables and the full name.
